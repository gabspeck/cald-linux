"""Isolated Qt WebEngine view for validated corpus resources."""

from importlib.resources import files
import mimetypes
import re
import uuid
from urllib.parse import parse_qs, unquote, urlsplit

from PySide6.QtCore import QByteArray, QBuffer, QIODevice, QTimer, Signal, QUrl
from PySide6.QtWebEngineCore import (QWebEnginePage, QWebEngineProfile, QWebEngineSettings,
    QWebEngineUrlRequestInterceptor, QWebEngineUrlRequestJob, QWebEngineUrlScheme, QWebEngineUrlSchemeHandler)
from PySide6.QtWebEngineWidgets import QWebEngineView

from .content import COLLECTIONS, document, escape, parse_action
from .corpus import clean_path
from .paths import CorpusError


ASSETS = frozenset({"entry.css", "selection.js", "exercise-shim.js"})


def register_scheme():
    if not QWebEngineUrlScheme.schemeByName(b"cald").name():
        scheme = QWebEngineUrlScheme(b"cald")
        scheme.setSyntax(QWebEngineUrlScheme.Syntax.Host)
        scheme.setFlags(QWebEngineUrlScheme.Flag.SecureScheme)
        QWebEngineUrlScheme.registerScheme(scheme)


def resource_request(url):
    parsed = urlsplit(url)
    if parsed.scheme != "cald" or parsed.username or parsed.password or parsed.port:
        raise CorpusError("Invalid local resource URL")
    if parsed.netloc == "asset":
        name = unquote(parsed.path.lstrip("/"))
        if name not in ASSETS or parsed.query:
            raise CorpusError("Unknown application asset")
        return "asset", name
    if parsed.netloc == "chrome":
        # Original chrome resources used by exercise pages: chrome://cald3/...
        package, _, member = unquote(parsed.path.lstrip("/")).partition("/")
        if parsed.query or package not in {"cald3", "plugs"}:
            raise CorpusError("Invalid chrome resource request")
        return "chrome", package + "/" + clean_path(member)
    if parsed.netloc == "exercise":
        if parsed.query:
            raise CorpusError("Invalid exercise resource request")
        return "exercise", clean_path(unquote(parsed.path.lstrip("/")))
    if parsed.netloc == "resource":
        collection = unquote(parsed.path.lstrip("/"))
        args = parse_qs(parsed.query, strict_parsing=True)
        if collection not in COLLECTIONS or set(args) != {"path"} or len(args["path"]) != 1:
            raise CorpusError("Invalid corpus resource request")
        return collection, clean_path(args["path"][0])
    raise CorpusError("Unknown resource host")


class Interceptor(QWebEngineUrlRequestInterceptor):
    def interceptRequest(self, info):
        url = info.requestUrl()
        # Both generated documents and subresources use the registered scheme.
        # File, data, HTTP and WebSocket requests are never content transports.
        permitted = url.scheme() == "cald"
        info.block(not permitted)


class Handler(QWebEngineUrlSchemeHandler):
    def __init__(self, corpus, parent=None):
        super().__init__(parent)
        self.corpus = corpus
        self.documents = {}

    def requestStarted(self, job):
        try:
            url = job.requestUrl()
            if url.host() == "document":
                token = url.path().lstrip("/")
                payload = self.documents[token]
                mime = "text/html"
            else:
                collection, path = resource_request(url.toString())
                if collection == "asset":
                    payload = files("cald_native").joinpath("assets", path).read_bytes()
                elif collection == "chrome":
                    package, _, member = path.partition("/")
                    payload = self.corpus.chrome_member(package, member)
                    if member.lower().endswith((".js", ".css")):
                        # Scripts and styles build chrome:// URLs (marker images,
                        # backgrounds); point them at the same resources here.
                        payload = payload.replace(b"chrome://cald3/", b"cald://chrome/cald3/").replace(b"chrome://plugs/", b"cald://chrome/plugs/")
                    if path == "cald3/content/js/exercise.js":
                        from .exercises import adapt_engine
                        payload = adapt_engine(payload)
                elif collection == "exercise":
                    payload = self.corpus.read("exercises", path)
                    if path.lower().endswith((".htm", ".html")):
                        from .exercises import adapt_page
                        payload = adapt_page(payload)
                else:
                    payload = self.corpus.read(collection, path)
                mime = mimetypes.guess_type(path)[0] or "application/octet-stream"
                if path.lower().endswith(".js"):
                    mime = "text/javascript"
            buffer = QBuffer(job)
            buffer.setData(QByteArray(payload))
            buffer.open(QIODevice.OpenModeFlag.ReadOnly)
            job.reply(mime.encode(), buffer)
        except (OSError, ValueError, KeyError) as error:
            job.fail(QWebEngineUrlRequestJob.Error.UrlNotFound)


class Page(QWebEnginePage):
    action = Signal(str, object)
    navigate = Signal(str)
    rejected = Signal(str)

    def __init__(self, *args):
        super().__init__(*args)
        self.allowed_documents = set()
        # Exercise views may load original exercise pages as top documents.
        self.allow_exercises = False
        self.console = []

    def javaScriptConsoleMessage(self, level, message, line, source):
        # Kept for diagnostics and the exercise script report; bounded.
        self.console.append((int(level.value) if hasattr(level, "value") else int(level), message, line, source))
        del self.console[:-200]

    def later(self, emit):
        # Handlers may load a new page into this view; doing that inside
        # Chromium's navigation callback trips an internal check.
        QTimer.singleShot(0, self, emit)

    def acceptNavigationRequest(self, url, navigation_type, is_main_frame):
        value = url.toString()
        if url.scheme() == "about" and value == "about:blank":
            return True
        if url.scheme() != "cald":
            self.rejected.emit("External navigation is unavailable in dictionary content.")
            return False
        if url.host() == "action":
            try:
                action, arguments = parse_action(value)
                self.later(lambda: self.action.emit(action, arguments))
            except ValueError as error:
                self.rejected.emit(str(error))
            return False
        if url.host() == "document":
            return url.path().lstrip("/") in self.allowed_documents and not url.query()
        if url.host() == "exercise":
            return self.allow_exercises or not is_main_frame
        if url.host() in {"entry", "sense", "category", "source", "content"}:
            self.later(lambda: self.navigate.emit(value))
            return False
        # Assets and resource payloads are subresources, not navigation targets.
        if is_main_frame:
            self.rejected.emit("This resource cannot be opened as an application page.")
            return False
        return True


class ContentView(QWebEngineView):
    def __init__(self, corpus, parent=None):
        super().__init__(parent)
        self.setAccessibleName("Dictionary entry content")
        self.profile = QWebEngineProfile(self)
        self.interceptor = Interceptor(self.profile)
        self.profile.setUrlRequestInterceptor(self.interceptor)
        self.handler = Handler(corpus, self.profile)
        self.profile.installUrlSchemeHandler(b"cald", self.handler)
        self.content_page = Page(self.profile, self)
        self.setPage(self.content_page)
        self.profile.setParent(self.content_page)
        self.loadFinished.connect(self.document_loaded)
        self.pending_anchor = ""
        self.pending_scroll = None
        self.pending_focus = ("", "", "")
        settings = self.settings()
        settings.setAttribute(QWebEngineSettings.WebAttribute.LocalContentCanAccessFileUrls, False)
        settings.setAttribute(QWebEngineSettings.WebAttribute.LocalContentCanAccessRemoteUrls, False)
        settings.setAttribute(QWebEngineSettings.WebAttribute.JavascriptCanOpenWindows, False)
        settings.setAttribute(QWebEngineSettings.WebAttribute.PluginsEnabled, False)
        self.setContextMenuPolicy(self.contextMenuPolicy())

    def show_html(self, source, anchor="", *, scroll=None, context="", highlight=""):
        token = uuid.uuid4().hex
        self.handler.documents = {token: source.encode("utf-8")}
        self.content_page.allowed_documents = {token}
        self.pending_anchor = anchor
        self.pending_scroll = scroll
        self.pending_focus = (anchor, context or anchor, highlight or anchor)
        self.load(QUrl("cald://document/" + token))

    def document_loaded(self, ok):
        if not ok or self.url().path().lstrip("/") not in self.content_page.allowed_documents:
            return
        import json
        focus, context, highlight = (json.dumps(value) for value in self.pending_focus)
        # Mirrors selectDictItemResult: the focus element gets the "context"
        # outline and the context block (or the focus itself) the "focus" box.
        script = (f"(function(f,c,h){{const F=f&&document.getElementById(f);const C=c&&document.getElementById(c);"
                  "if(F)F.classList.add('cald-context');if(C)C.classList.add('cald-focus');"
                  "return !!(h&&document.getElementById(h));})"
                  f"({focus},{context},{highlight})")
        self.page().runJavaScript(script)
        if self.pending_scroll is not None:
            self.page().runJavaScript(f"window.scrollTo(0,{float(self.pending_scroll)})")
        elif self.pending_anchor:
            self.page().runJavaScript(f"(document.getElementById({highlight})||document.getElementById({focus}))?.scrollIntoView()")
        # Marks that initial focus and scrolling are applied; tests wait on it.
        self.page().runJavaScript("document.documentElement.dataset.caldPlaced='1'")

