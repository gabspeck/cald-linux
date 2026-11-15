"""Native dictionary window with background lookup and embedded entry content."""

from dataclasses import dataclass
import html
from pathlib import Path
from urllib.parse import unquote, urlsplit

from PySide6.QtCore import QAbstractListModel, QModelIndex, QObject, Qt, QTimer, Signal
from PySide6.QtGui import QAction, QKeySequence
from PySide6.QtWidgets import (QApplication, QFileDialog, QHBoxLayout, QLabel, QLineEdit, QListView, QMenu, QMessageBox, QToolButton,
    QMainWindow, QPushButton, QSplitter, QTabWidget, QToolBar, QVBoxLayout, QWidget)

from .cache import ensure_index
from .content import Renderer, document, escape
from .corpus import Corpus
from .jobs import Cancelled, Jobs
from .lookup import Lookup, plain
from .paths import CorpusError, UserPaths
from .webview import ContentView


def lookup_text(text):
    """Text to look up from a selection or the clipboard: whitespace collapsed,
    surrounding punctuation removed (a copied word often brings some along)."""
    import re
    text = re.sub(r"\s+", " ", text or "").strip()
    return text.strip(" .,;:!?\"'()[]{}«»“”‘’")


class Signals(QObject):
    done = Signal(str, int, object, object)
    progress = Signal(str)


class Rows(QAbstractListModel):
    def __init__(self, values=(), parent=None):
        super().__init__(parent)
        self.values = list(values)

    def rowCount(self, parent=QModelIndex()):
        return 0 if parent.isValid() else len(self.values)

    def data(self, index, role=Qt.ItemDataRole.DisplayRole):
        if not index.isValid():
            return None
        value = self.values[index.row()]
        if role in (Qt.ItemDataRole.DisplayRole, Qt.ItemDataRole.AccessibleTextRole):
            return value.text if hasattr(value, "text") else value[1]
        if role == Qt.ItemDataRole.ForegroundRole and hasattr(value, "display"):
            # The original result colours (see the colour key).
            from .output import ARL_COLOURS, result_class
            colour = ARL_COLOURS.get(result_class(value.display))
            if colour:
                from PySide6.QtGui import QColor
                colour = QColor(colour)
                if QApplication.palette().base().color().lightness() < 128:
                    colour = QColor.fromHsl(colour.hslHue(), colour.hslSaturation(), max(colour.lightness(), 175))
                return colour

    def replace(self, values):
        self.beginResetModel()
        self.values = list(values)
        self.endResetModel()


@dataclass
class Location:
    entry_id: str
    sense_id: str
    query: str
    scroll: float = 0
    # Search-result focus details; history keeps the scroll offset instead.
    context: str = ""
    highlight: str = ""


class MainWindow(QMainWindow):
    def __init__(self, corpus_root, *, index_path=None, parent=None):
        super().__init__(parent)
        self.root = Path(corpus_root)
        self.paths = UserPaths.discover()
        self.paths.prepare(self.root)
        self.index_path = Path(index_path) if index_path else self.paths.cache / "search.sqlite"
        self.corpus = Corpus(self.root)
        from .media import Audio
        self.audio = Audio(self.corpus, self.paths.cache, self)
        self.audio.error.connect(self.statusBar().showMessage)
        self.audio.playing.connect(self.mark_playing)
        from .shortcuts import GlobalShortcut
        self.global_shortcut = GlobalShortcut(self)
        # The portal key does what `cald-native --clipboard --quickfind` does.
        self.global_shortcut.activated.connect(
            lambda: self.receive_activation({"text": None, "clipboard": True, "quick": True}))
        self.global_shortcut.state.connect(self.shortcut_state)
        self.references = []
        self.reference_ancestors = []
        self.entry_ids = frozenset()
        self.jobs = Jobs()
        self.signals = Signals(self)
        self.signals.done.connect(self.finished)
        self.signals.progress.connect(self.statusBar().showMessage)
        self.ready = False
        self.store = None
        self.history = []
        self.history_position = -1
        self.current_location = None
        self.mode = "main"
        self.geometries = {}
        self.pending_lookup = None
        self.results_query = None
        self.closing = False
        self.reported_scroll = None
        self.setWindowTitle("CALD3 · Cambridge Advanced Learner’s Dictionary")
        available = QApplication.primaryScreen().availableGeometry()
        self.resize(min(1180, available.width() - 20), min(820, available.height() - 40))
        self.setMinimumSize(720, 480)
        self.setStyleSheet("""
            QToolBar { padding: 9px; spacing: 8px; border-bottom: 1px solid #82958a66; }
            QLineEdit { padding: 8px 12px; border: 1px solid #82958a88; border-radius: 8px; min-width: 240px; }
            QToolButton { padding: 7px 9px; border-radius: 6px; }
            QToolButton:hover { background: #82958a33; }
            QTabBar::tab { padding: 9px 18px; }
            QListView { border: none; }
            QListView::item { padding: 9px 12px; }
            QStatusBar { padding: 5px 10px; }
        """)
        toolbar = QToolBar("Dictionary navigation", self)
        toolbar.setMovable(False)
        self.addToolBar(toolbar)
        self.back_action = toolbar.addAction("&Back", self.go_back)
        self.back_action.setShortcut(QKeySequence.StandardKey.Back)
        self.forward_action = toolbar.addAction("F&orward", self.go_forward)
        self.forward_action.setShortcut(QKeySequence.StandardKey.Forward)
        toolbar.addSeparator()
        title = QLabel("  CALD  <b>3</b>  ")
        title.setAccessibleName("Cambridge Advanced Learner’s Dictionary, third edition")
        toolbar.addWidget(title)
        self.search_box = QLineEdit()
        self.search_box.setPlaceholderText("Find a word, phrase or expression…")
        self.search_box.setAccessibleName("Search the dictionary")
        self.search_box.setClearButtonEnabled(True)
        toolbar.addWidget(self.search_box)
        self.find_action = toolbar.addAction("&Find", lambda: self.search())
        focus_search = QAction("&Focus search", self)
        focus_search.setShortcut(QKeySequence.StandardKey.Find)
        focus_search.triggered.connect(self.search_box.setFocus)
        self.addAction(focus_search)
        self.search_box.returnPressed.connect(self.search)
        self.search_box.textEdited.connect(self.incremental)
        self.browse_timer = QTimer(self)
        self.browse_timer.setSingleShot(True)
        self.browse_timer.setInterval(160)
        self.browse_timer.timeout.connect(self.position_headword)
        self.tabs = QTabWidget()
        self.tabs.setAccessibleName("Words and search results")
        self.word_view = QListView()
        self.word_view.setAccessibleName("Alphabetical word list")
        self.words = Rows(parent=self.word_view)
        self.word_view.setModel(self.words)
        self.word_view.setUniformItemSizes(True)
        self.word_view.activated.connect(self.choose_word)
        self.word_view.clicked.connect(self.choose_word)
        self.tabs.addTab(self.word_view, "Words")
        self.result_view = QListView()
        self.result_view.setAccessibleName("Matching dictionary entries")
        self.results = Rows(parent=self.result_view)
        self.result_view.setModel(self.results)
        self.result_view.setUniformItemSizes(True)
        self.result_view.activated.connect(self.choose_result)
        self.result_view.clicked.connect(self.choose_result)
        self.tabs.addTab(self.result_view, "Results")
        self.tabs.tabBar().setAccessibleName("Choose words or results")
        self.view = ContentView(self.corpus)
        self.view.content_page.navigate.connect(self.navigate)
        self.view.content_page.action.connect(self.action)
        self.view.content_page.rejected.connect(self.statusBar().showMessage)
        splitter = QSplitter()
        splitter.addWidget(self.tabs)
        splitter.addWidget(self.view)
        splitter.setSizes([300, 880])
        self.splitter = splitter
        self.setCentralWidget(splitter)
        self.cancel_action = toolbar.addAction("&Cancel", self.cancel_work)
        toolbar.addSeparator()

        def action(text, slot, shortcut=None):
            # Window-level actions keep shortcuts working in compact modes,
            # where the menu bar is hidden.
            item = QAction(text, self)
            item.triggered.connect(lambda checked=False: slot())
            if shortcut:
                item.setShortcut(QKeySequence(shortcut))
            self.addAction(item)
            return item

        self.lists_action = action("My &lists", self.show_lists, "Ctrl+Shift+M")
        self.note_action = action("&Note", self.show_note, "Ctrl+Shift+N")
        toolbar.addAction(self.lists_action)
        toolbar.addAction(self.note_action)
        self.main_only = [self.lists_action, self.note_action, self.cancel_action]
        self.preferences_action = action("&Preferences…", self.preferences, QKeySequence.StandardKey.Preferences)
        self.study_action = action("&Study pages", self.study)
        self.exercises_action = action("&Exercises", self.exercises)
        self.import_action = action("&Import original profile…", self.import_legacy)
        self.thesaurus_action = action("SMART &thesaurus", self.thesaurus)
        self.advanced_action = action("&Advanced search", self.advanced_search)
        self.pictures_action = action("&Picture dictionary", self.pictures)
        self.quick_action = action("&QUICKfind", lambda: self.switch_mode("quick"))
        self.super_action = action("&SUPERwrite", lambda: self.switch_mode("super"))
        self.main_mode_action = toolbar.addAction("Main dictionary", lambda: self.switch_mode("main"))
        self.main_mode_action.setShortcut(QKeySequence("Escape"))
        self.main_mode_action.setVisible(False)
        self.clipboard_action = action("Look up &clipboard", self.clipboard_lookup, "Ctrl+Shift+V")
        self.selection_action = action("Look up &selection", self.selection_lookup, "Ctrl+L")
        self.copy_selection_action = action("Copy current &selection", lambda: self.copy_scope("selection"), "Ctrl+Shift+C")
        self.copy_entry_action = action("Copy &entry", lambda: self.copy_scope("entry"))
        self.copy_results_action = action("Copy search &results", lambda: self.copy_scope("results"))
        self.print_selection_action = action("Print current s&election", lambda: self.print_scope("selection"))
        self.print_entry_action = action("&Print current entry", lambda: self.print_scope("entry"), QKeySequence.StandardKey.Print)
        self.print_results_action = action("Print search res&ults", lambda: self.print_scope("results"))
        self.colour_key_action = action("Colour &key", self.colour_key)
        self.larger_action = action("&Larger text", lambda: self.step_text_size(1), QKeySequence.StandardKey.ZoomIn)
        self.larger_action.setShortcuts([QKeySequence.StandardKey.ZoomIn, QKeySequence("Ctrl+=")])
        self.smaller_action = action("&Smaller text", lambda: self.step_text_size(-1), QKeySequence.StandardKey.ZoomOut)
        self.normal_action = action("&Normal text size", lambda: self.step_text_size(0), "Ctrl+0")
        self.next_pane_action = action("Next pane", lambda: self.cycle_focus(1), "F6")
        self.previous_pane_action = action("Previous pane", lambda: self.cycle_focus(-1), "Shift+F6")
        self.quit_action = action("&Quit", self.close, QKeySequence.StandardKey.Quit)
        self.help_action = action("&Help contents", lambda: self.help(), QKeySequence.StandardKey.HelpContents)
        self.tools_menu = QMenu("&Tools", self)
        for item in (self.preferences_action, self.study_action, self.exercises_action, self.import_action, self.thesaurus_action,
                     self.advanced_action, self.pictures_action, None, self.quick_action, self.super_action,
                     None, self.clipboard_action, self.selection_action):
            self.tools_menu.addSeparator() if item is None else self.tools_menu.addAction(item)
        # Copy and Print menus, as on the original toolbar (also in compact modes,
        # without the whole-entry items).
        for text, items in (("Copy", (self.copy_selection_action, self.copy_entry_action, self.copy_results_action)),
                            ("Print", (self.print_selection_action, self.print_entry_action, self.print_results_action))):
            button = QToolButton()
            button.setText(text)
            button.setAccessibleName(text + " menu")
            button.setPopupMode(QToolButton.ToolButtonPopupMode.InstantPopup)
            menu = QMenu(text, button)
            for item in items:
                menu.addAction(item)
            button.setMenu(menu)
            toolbar.addWidget(button)
        self.main_only += [self.copy_entry_action, self.print_entry_action]
        tools = QToolButton()
        tools.setText("Tools")
        tools.setAccessibleName("Tools menu")
        tools.setPopupMode(QToolButton.ToolButtonPopupMode.InstantPopup)
        tools.setMenu(self.tools_menu)
        self.main_only.append(toolbar.addWidget(tools))
        history_button = QToolButton()
        history_button.setText("History")
        history_button.setAccessibleName("History menu")
        history_button.setPopupMode(QToolButton.ToolButtonPopupMode.InstantPopup)
        self.history_menu = QMenu("&History", history_button)
        history_button.setMenu(self.history_menu)
        self.history_menu.aboutToShow.connect(self.populate_history)
        self.main_only.append(toolbar.addWidget(history_button))
        # The menu bar gives keyboard access (Alt+letter) to every toolbar action.
        menus = self.menuBar()
        dictionary = menus.addMenu("&Dictionary")
        dictionary.addAction(focus_search)
        dictionary.addAction(self.find_action)
        dictionary.addAction(self.cancel_action)
        dictionary.addSeparator()
        dictionary.addAction(self.clipboard_action)
        dictionary.addAction(self.selection_action)
        dictionary.addSeparator()
        copy_menu = dictionary.addMenu("&Copy")
        for item in (self.copy_selection_action, self.copy_entry_action, self.copy_results_action):
            copy_menu.addAction(item)
        print_menu = dictionary.addMenu("&Print")
        for item in (self.print_selection_action, self.print_entry_action, self.print_results_action):
            print_menu.addAction(item)
        dictionary.addSeparator()
        dictionary.addAction(self.import_action)
        dictionary.addAction(self.quit_action)
        go = menus.addMenu("&Go")
        for item in (self.back_action, self.forward_action):
            go.addAction(item)
        go.addMenu(self.history_menu)
        go.addSeparator()
        for item in (self.next_pane_action, self.previous_pane_action):
            go.addAction(item)
        view = menus.addMenu("&View")
        for item in (self.larger_action, self.smaller_action, self.normal_action, self.colour_key_action, None,
                     self.quick_action, self.super_action, self.main_mode_action):
            view.addSeparator() if item is None else view.addAction(item)
        personal = menus.addMenu("&Personal")
        personal.addAction(self.lists_action)
        personal.addAction(self.note_action)
        menus.addMenu(self.tools_menu)
        help_menu = menus.addMenu("&Help")
        help_menu.addAction(self.help_action)
        for key, title in (("native:linux", "CALD3 on &Linux"), ("native:keyboard", "&Keyboard shortcuts"),
                           ("native:desktop", "Looking up words from &other applications"), ("native:recovery", "&Solving problems"),
                           ("legal.htm", "Le&gal notices"), ("editorial_acknowledgements.htm", "&Editorial acknowledgements"),
                           ("software_acknowledgements.htm", "So&ftware acknowledgements")):
            help_menu.addAction(title, lambda key=key: self.help(key))
        self.view.loadFinished.connect(self.apply_preferences)
        self.update_navigation()
        self.statusBar().showMessage("Preparing the dictionary…")
        self.view.show_html(document('<h1>Your offline dictionary</h1><p>Preparing the dictionary index. You can cancel preparation and resume it later.</p>'))
        QTimer.singleShot(0, self.prepare)

    def submit(self, channel, function):
        return self.jobs.submit(channel, function, self.signals.done.emit)

    def prepare(self):
        def initialize(cancel):
            ensure_index(self.root, self.index_path, cancel=cancel,
                         progress=lambda name, done, total: self.signals.progress.emit(f"Preparing {name}: {done:,} / {total:,}"))
            lookup = Lookup(self.index_path)
            try:
                identity = lookup.db.execute("SELECT value FROM metadata WHERE key='corpus'").fetchone()[0]
                return lookup.headwords(), identity
            finally:
                lookup.close()
        self.submit("prepare", initialize)

    def incremental(self):
        self.browse_timer.start()

    def position_headword(self, *, show=True):
        if not self.ready:
            return
        text = self.search_box.text()
        def find(cancel):
            lookup = Lookup(self.index_path)
            try:
                return lookup.alphabetical(text), show
            finally:
                lookup.close()
        self.submit("browse", find)

    def choose_word(self, index):
        if index.isValid():
            self.search_box.setText(self.words.values[index.row()][1])
            self.search(headword=True)

    def search(self, *, open_first=True, headword=False):
        if not self.ready or not self.search_box.text().strip():
            return
        query = self.search_box.text()
        if open_first:
            # A pending alphabetical positioning would otherwise switch back to
            # the word list after the results arrive.
            self.browse_timer.stop()
            self.jobs.cancel("browse")
        self.statusBar().showMessage(f"Searching for {query}…")
        def find(cancel):
            lookup = Lookup(self.index_path)
            lookup.db.set_progress_handler(lambda: int(cancel.is_set()), 1000)
            try:
                results = lookup.search(query)
                if not results and headword:
                    # A chosen headword always opens, even when its spelling
                    # cannot be typed as a query.
                    results = lookup.headword(query)
                return query, results, [] if results else lookup.suggestions(query), open_first
            finally:
                lookup.close()
        self.submit("search", find)

    def finished(self, channel, request, value, error):
        if not self.jobs.current(channel, request):
            return
        if error is not None:
            self.statusBar().showMessage(str(error))
            return
        if channel == "prepare":
            words, identity = value
            self.words.replace(words)
            from .storage import Store
            try:
                self.store = Store(self.paths.data / "user.sqlite", identity)
                self.history = [Location(**row) for row in self.store.history()]
                self.history_position = min(self.store.get("history_position", -1), len(self.history) - 1)
                self.search_box.setText(self.store.get("last_query", ""))
            except (ValueError, OSError) as error:
                self.statusBar().showMessage(str(error))
            self.ready = True
            self.update_navigation()
            self.statusBar().showMessage(f"{len(words):,} headwords · Offline dictionary ready")
            self.view.show_html(document('<h1>Words open worlds.</h1><p>Search the complete Cambridge Advanced Learner’s Dictionary, or choose a word from the alphabetical list.</p>'))
            self.search_box.setFocus()
            if self.search_box.text().strip():
                # Like skpref.lastIdSelected: the word list opens at the last query.
                self.position_headword(show=self.history_position < 0)
            if self.history_position >= 0:
                self.restore(self.history_position)
            if self.pending_lookup is not None:
                self.search_box.setText(self.pending_lookup)
                self.pending_lookup = None
                self.search()
        elif channel == "browse":
            row, show = value
            index = self.words.index(row, 0)
            self.word_view.setCurrentIndex(index)
            self.word_view.scrollTo(index, QListView.ScrollHint.PositionAtCenter)
            if show:
                self.tabs.setCurrentWidget(self.word_view)
        elif channel == "search":
            query, results, suggestions, open_first = value
            self.results.replace(results)
            self.results_query = query
            self.tabs.setCurrentWidget(self.result_view)
            self.statusBar().showMessage(f"{len(results):,} matches for {query}")
            if not open_first:
                # Restoring history: show the earlier result list around the
                # restored entry without opening another one.
                current = self.history[self.history_position] if 0 <= self.history_position < len(self.history) else None
                row = next((i for i, result in enumerate(results) if current and result.entry_id == current.entry_id
                            and result.sense_id == current.sense_id), None)
                if row is not None:
                    self.result_view.setCurrentIndex(self.results.index(row, 0))
            elif results:
                self.result_view.setCurrentIndex(self.results.index(0, 0))
                self.choose_result(self.results.index(0, 0))
            else:
                from .content import action_url
                links = "".join(f'<li><a href="{escape(action_url("lookup", text=word))}">{escape(word)}</a></li>' for word in suggestions)
                self.view.show_html(document(f'<h1>No matches for “{escape(query)}”</h1>' + (f'<h2>Try these spellings</h2><ul>{links}</ul>' if links else '<p>Try another spelling or use a wildcard.</p>')))
        elif channel == "entry":
            location, source, (references, ancestors, ids), restoring = value
            self.current_location = location
            self.references = references
            self.reference_ancestors = ancestors
            self.entry_ids = ids
            self.view.show_html(source, location.sense_id, scroll=location.scroll if restoring else None,
                                context=location.context, highlight=location.highlight)
            self.statusBar().showMessage("Dictionary entry · Double-click a word to look it up")
            self.save_personal_state()
            from .content import autoplay_reference
            autoplay = self.store.get("autoplay", "off") if self.store else "off"
            path = autoplay_reference(references, ancestors, autoplay, location.sense_id)
            if path:
                self.audio.reference(path)

    def choose_result(self, index):
        if index.isValid():
            result = self.results.values[index.row()]
            self.open_entry(result.entry_id, result.sense_id, context=result.context, highlight=result.highlight)

    def remember_scroll(self):
        location = self.current_location
        if location is None:
            return
        document = self.view.url().path()
        reported = self.reported_scroll
        # Prefer the offset the page sent with its own action; the
        # compositor-reported position can lag (or stay 0 off screen).
        location.scroll = reported[1] if reported and reported[0] == document else self.view.page().scrollPosition().y()
        # Also ask the page. Ignore an answer from a later document: a script
        # queued behind a cancelled action navigation can run there instead.
        def update(value):
            if not isinstance(value, str) or self.closing:
                return
            path, _, offset = value.rpartition("|")
            if path == document:
                location.scroll = float(offset)
                self.save_personal_state()
        self.view.page().runJavaScript("location.pathname + '|' + window.scrollY", update)

    def open_entry(self, entry_id, sense_id="", *, record=True, location=None, context="", highlight=""):
        self.remember_scroll()
        location = location or Location(entry_id, sense_id, self.search_box.text(), context=context, highlight=highlight)
        if record:
            self.history = self.history[:self.history_position + 1]
            self.history.append(location)
            self.history = self.history[-20:]
            self.history_position = len(self.history) - 1
        self.update_navigation()
        def render(cancel):
            corpus = Corpus(self.root)
            try:
                renderer = Renderer(corpus)
                source = renderer.render_entry(entry_id)
                return location, source, (renderer.audio, renderer.audio_ancestors, frozenset(renderer.ids)), not record
            finally:
                corpus.close()
        self.submit("entry", render)

    def update_navigation(self):
        self.back_action.setEnabled(self.history_position > 0)
        self.forward_action.setEnabled(self.history_position + 1 < len(self.history))

    def restore(self, position):
        self.history_position = position
        location = self.history[position]
        self.search_box.setText(location.query)
        self.open_entry(location.entry_id, location.sense_id, record=False, location=location)
        if location.query.strip() and location.query != self.results_query:
            self.search(open_first=False)

    def go_back(self):
        if self.history_position > 0:
            self.restore(self.history_position - 1)

    def go_forward(self):
        if self.history_position + 1 < len(self.history):
            self.restore(self.history_position + 1)

    def navigate(self, value):
        url = urlsplit(value)
        try:
            if url.scheme != "cald":
                raise CorpusError("Unsupported navigation target")
            if url.netloc == "entry":
                from .validation import id_path
                identifier = unquote(url.path.lstrip("/"))
                id_path(identifier)
                self.open_entry(identifier, unquote(url.fragment))
            elif url.netloc == "category":
                from urllib.parse import parse_qs
                from .thesaurus import category_path
                code = unquote(url.path.lstrip("/"))
                category_path(code)
                arguments = parse_qs(url.query, strict_parsing=True) if url.query else {}
                if set(arguments) - {"also"} or len(arguments.get("also", [""])) != 1:
                    raise CorpusError("Invalid thesaurus link")
                also = tuple(value for value in arguments.get("also", [""])[0].split(",") if value)
                for other in also:
                    category_path(other)
                self.thesaurus(code, also)
            elif url.netloc == "sense":
                from .validation import id_path
                sense = unquote(url.path.lstrip("/"))
                id_path(sense)
                lookup = Lookup(self.index_path)
                try:
                    row = lookup.db.execute("SELECT entry_id FROM anchors WHERE source_id=?", (sense,)).fetchone()
                finally:
                    lookup.close()
                if row is None:
                    raise CorpusError("The referenced sense is unavailable")
                self.open_entry(row[0], sense)
            elif url.netloc == "source":
                identifier = url.path.lstrip("/")
                if not identifier.isdigit():
                    raise CorpusError("Invalid source reference")
                lookup = Lookup(self.index_path)
                try:
                    row = lookup.db.execute("SELECT entry_id,source_id FROM source_urls WHERE url=? ORDER BY entry_id,source_id LIMIT 1", (identifier,)).fetchone()
                finally:
                    lookup.close()
                if row is None:
                    raise CorpusError("The referenced source entry is unavailable")
                self.open_entry(row[0], row[1])
            elif url.netloc == "content":
                from .webview import resource_request
                collection, path = resource_request(value.replace("cald://content/", "cald://resource/", 1))
                self.open_resource(collection, path, "Dictionary content")
        except ValueError as error:
            self.statusBar().showMessage(str(error))

    def action(self, action, arguments):
        if action == "lookup":
            if "scroll" in arguments and self.current_location:
                # Sent by the page itself, so it is exact even when the
                # compositor position is stale.
                self.reported_scroll = (self.view.url().path(), float(arguments["scroll"]))
            self.search_box.setText(arguments["text"])
            self.search()
        elif action == "help":
            from .help import TOPICS
            if arguments["topic"] in TOPICS:
                self.help("native:" + arguments["topic"])
        elif action == "select":
            self.select_block(arguments["id"])
        elif action == "note":
            self.show_note(arguments["id"], arguments["sense"])
        elif action == "play":
            self.audio.reference(arguments["path"])
        elif action == "record":
            from .media import PronunciationDialog
            PronunciationDialog(self.audio, arguments["word"], arguments["uk"] or None, arguments["us"] or None, self).exec()
        elif action == "study":
            self.study(int(arguments["group"]), int(arguments["row"]))
        elif action == "picture":
            self.pictures(int(arguments["row"]), arguments["area"])
        elif action == "supplement":
            self.open_resource(arguments["collection"], arguments["path"], "Word building" if arguments["collection"].endswith("wordbuild") else "Verb endings")
        elif action == "external":
            from PySide6.QtGui import QDesktopServices
            from PySide6.QtCore import QUrl
            QDesktopServices.openUrl(QUrl(arguments["url"]))
        else:
            self.statusBar().showMessage(f"{action.title()} action is not implemented yet")

    def mark_playing(self, path):
        import json
        self.view.page().runJavaScript(
            "document.querySelectorAll('.cald-playing').forEach(e=>e.classList.remove('cald-playing'));"
            f"const p={json.dumps(path)};if(p)document.querySelectorAll('a[data-path]').forEach(e=>{{if(e.dataset.path===p)e.classList.add('cald-playing');}});")

    def select_block(self, source_id):
        """A clicked entry block becomes the focus: lists, notes, history and
        autoplay then refer to it, as with the original SelectInEntry."""
        location = self.current_location
        if location is None or source_id == location.sense_id:
            return
        if source_id not in self.entry_ids:
            return
        location.sense_id = location.context = location.highlight = source_id
        self.save_personal_state()
        from .content import autoplay_reference
        autoplay = self.store.get("autoplay", "off") if self.store else "off"
        path = autoplay_reference(self.references, self.reference_ancestors, autoplay, source_id)
        if path:
            self.audio.reference(path)

    def show_lists(self):
        if self.store:
            from .library import ListsDialog
            ListsDialog(self).exec()

    def show_note(self, entry_id=None, sense_id=None):
        if isinstance(entry_id, bool):
            entry_id = None
        entry_id = entry_id or (self.current_location.entry_id if self.current_location else None)
        sense_id = sense_id or (self.current_location.sense_id if self.current_location and self.current_location.entry_id == entry_id else entry_id)
        if self.store and entry_id:
            from .library import NotesDialog
            NotesDialog(self, entry_id, sense_id).exec()

    def save_personal_state(self):
        if self.store:
            self.store.set("last_query", self.search_box.text())
            self.store.save_history(self.history, self.history_position)

    def preferences(self):
        if self.store:
            from .preferences import PreferencesDialog
            PreferencesDialog(self).exec()

    def study(self, group=None, row=None):
        if self.ready:
            from .study import StudyDialog
            StudyDialog(self, group, row).show()

    def help(self, topic=None):
        """Open help at a topic; F1 opens the topic for the current mode."""
        from .help import ROUTES, HelpWindow
        topic = topic or ROUTES.get(self.mode)
        existing = next((child for child in self.findChildren(HelpWindow) if child.isVisible()), None)
        if existing is None:
            existing = HelpWindow(self, topic)
            existing.show()
        else:
            existing.show_topic(topic or "welcome.htm")
        existing.raise_()
        existing.activateWindow()
        return existing

    def exercises(self):
        if self.ready:
            from .exercises import ExercisesDialog
            ExercisesDialog(self).show()

    def thesaurus(self, code=None, also=()):
        if self.ready:
            from .discovery import DiscoveryDialog
            if isinstance(code, bool):
                code = None
            dialog = DiscoveryDialog(self, code=code, also=also)
            dialog.show()

    def advanced_search(self):
        if self.ready:
            from .discovery import DiscoveryDialog
            dialog = DiscoveryDialog(self, advanced=True)
            dialog.show()

    def open_resource(self, collection, path, title):
        from .resources_dialog import ResourceDialog
        try:
            dialog = ResourceDialog(self, collection, path, title)
            dialog.show()
        except (ValueError, OSError) as error:
            self.statusBar().showMessage(str(error))

    def pictures(self, row=None, area=None):
        if self.ready:
            from .resources_dialog import PicturesDialog
            if isinstance(row, bool):
                row = None
            dialog = PicturesDialog(self, row, area)
            dialog.show()

    def switch_mode(self, mode):
        """Main dictionary, QUICKfind or SUPERwrite (the original swapAll).

        Compact modes keep the search box, Words/Results and the entry, stack
        them vertically, stay on top of other windows and keep their own
        geometry. Each mode shows the entry like the original qf.css/sw.css."""
        if mode not in {"main", "quick", "super"} or mode == self.mode:
            return
        from PySide6.QtCore import QByteArray
        self.geometries[self.mode] = bytes(self.saveGeometry().toBase64()).decode()
        if self.store:
            self.store.set("geometry_" + self.mode, self.geometries[self.mode])
        self.mode = mode
        compact = mode != "main"
        self.setMinimumSize(300, 250) if compact else self.setMinimumSize(720, 480)
        self.menuBar().setVisible(not compact)
        for item in self.main_only:
            item.setVisible(not compact)
        self.main_mode_action.setVisible(compact)
        self.splitter.setOrientation(Qt.Orientation.Vertical if compact else Qt.Orientation.Horizontal)
        self.splitter.setSizes([180, 420] if compact else [300, 880])
        self.setWindowTitle({"main": "CALD3 · Dictionary", "quick": "QUICKfind · CALD3", "super": "SUPERwrite · CALD3"}[mode])
        # The original compact modes stay on top (startAlwaysOnTop). Changing
        # the flag hides the window, so show it again.
        visible = self.isVisible()
        self.setWindowFlag(Qt.WindowType.WindowStaysOnTopHint, compact)
        geometry = self.geometries.get(mode) or (self.store.get("geometry_" + mode) if self.store else None)
        if geometry:
            self.restoreGeometry(QByteArray.fromBase64(geometry.encode()))
        else:
            # The original g_aSize; the main window keeps its usual size.
            self.resize(*{"main": (1180, 820), "quick": (328, 419), "super": (488, 374)}[mode])
        if visible:
            self.show()
        self.apply_preferences()
        self.search_box.setFocus()

    def receive_activation(self, message):
        """A lookup from the launcher or a desktop shortcut."""
        if message.get("quick"):
            self.switch_mode("quick")
        self.showNormal()
        self.raise_()
        self.activateWindow()
        if message["clipboard"]:
            QTimer.singleShot(150, self.clipboard_lookup)
        elif message["text"] is not None:
            text = lookup_text(message["text"])
            if not text:
                self.statusBar().showMessage("Enter or copy a word to look up.")
            elif self.ready:
                self.search_box.setText(text)
                self.search()
            else:
                self.pending_lookup = text

    def copy_scope(self, scope):
        """Copy current selection, entry or search results (copyType)."""
        from . import output
        def done(data):
            if output.copy(data):
                self.statusBar().showMessage({"selection": "Copied the selection.", "entry": "Copied the entry.",
                                              "results": "Copied the search results."}[scope])
            else:
                self.statusBar().showMessage("Nothing to copy. Select text or open an entry first.")
        if scope == "results":
            done(output.results_fragment(self.results.values) if self.results.values else None)
        else:
            output.fragment(self.view, scope, done)

    def print_scope(self, scope):
        """Preview and print the selection, entry or search results (printType)."""
        from . import output
        title = {"selection": "Selection", "entry": self.view.title() or "Entry", "results": f"Results for {self.results_query or ''}"}[scope]
        def done(data):
            if not data:
                self.statusBar().showMessage("Nothing to print. Select text or open an entry first.")
            else:
                output.print_document(self, self.corpus, data, title,
                                      lambda accepted: self.statusBar().showMessage("Printed." if accepted else "Printing cancelled."))
        if scope == "results":
            done(output.results_fragment(self.results.values) if self.results.values else None)
        else:
            output.fragment(self.view, scope, done)

    def colour_key(self):
        """The original Colour key popup for the result list colours."""
        from .output import ARL_COLOURS
        rows = [("dark blue", ARL_COLOURS["arl1"], "main entries and variants"), ("green", ARL_COLOURS["arl5"], "phrasal verbs"),
                ("light blue", ARL_COLOURS["arl6"], "phrases"), ("red", ARL_COLOURS["arl7"], "idioms")]
        body = "<h1>Colour key</h1><table class=\"colour-key\">" + "".join(
            f'<tr><td><b style="color:{colour}">{name}</b></td><td>=</td><td>{meaning}</td></tr>' for name, colour, meaning in rows) + "</table>"
        from .resources_dialog import HtmlDialog
        HtmlDialog(self, "Colour key", document(body, title="Colour key")).show()

    def selection_lookup(self):
        text = self.view.selectedText().strip()
        if not text:
            self.statusBar().showMessage("Select a word in the entry, then choose Look up selection.")
            return
        if len(text) > 256:
            self.statusBar().showMessage("Select a word or short expression of at most 256 characters.")
            return
        self.search_box.setText(text)
        self.search()

    def clipboard_lookup(self):
        raw = QApplication.clipboard().text()
        text = lookup_text(raw)
        if not text:
            self.statusBar().showMessage("The clipboard has no text. Copy a word, activate CALD3, and try again.")
            return
        if len(text) > 256:
            self.statusBar().showMessage("Copy a word or short expression of at most 256 characters.")
            return
        self.receive_activation({"text": text, "clipboard": False})

    def step_text_size(self, direction):
        """Ctrl+=/Ctrl+-/Ctrl+0 move through the original three font sizes."""
        if not self.store:
            return
        sizes = ["Small", "Medium", "Large"]
        current = self.store.get("text_size", "Medium")
        index = sizes.index(current) if current in sizes else 1
        index = 1 if direction == 0 else max(0, min(2, index + direction))
        self.store.set("text_size", sizes[index])
        self.apply_preferences()
        self.statusBar().showMessage(f"Text size: {sizes[index]}")

    def cycle_focus(self, direction):
        """F6/Shift+F6 move between search, the visible list and the entry."""
        panes = [self.search_box]
        if self.tabs.isVisible():
            panes.append(self.tabs.currentWidget())
        panes.append(self.view)
        focused = QApplication.focusWidget()
        current = next((i for i, pane in enumerate(panes) if focused is pane or (focused and pane.isAncestorOf(focused))), -1)
        target = panes[(current + direction) % len(panes)] if current >= 0 else panes[0]
        target.setFocus(Qt.FocusReason.OtherFocusReason)

    def apply_preferences(self, *args):
        from .preferences import apply_preferences
        apply_preferences(self)

    def populate_history(self):
        self.history_menu.clear()
        for position, location in reversed(list(enumerate(self.history))):
            action = self.history_menu.addAction(location.query or location.entry_id)
            action.setCheckable(True)
            action.setChecked(position == self.history_position)
            action.triggered.connect(lambda checked=False, position=position: self.restore(position))

    def reload_personal_state(self):
        if self.store:
            self.history = [Location(**row) for row in self.store.history()]
            self.history_position = min(self.history_position, len(self.history) - 1)
            self.search_box.setText(self.store.get("last_query", self.search_box.text()))
            self.update_navigation()
            self.apply_preferences()

    def import_legacy(self):
        if not self.store:
            return
        profile = QFileDialog.getExistingDirectory(self, "Select an original CALD3 profile (the folder with MyTopic, annotation, panier or prefs.js)")
        if profile:
            try:
                from .import_dialog import ImportDialog
                ImportDialog(self, profile).exec()
            except (ValueError, OSError) as error:
                QMessageBox.warning(self, "Could not read profile", str(error))

    def cancel_work(self):
        for channel in ("prepare", "search", "entry", "browse"):
            self.jobs.cancel(channel)
        self.statusBar().showMessage("Operation cancelled")

    def shortcut_state(self, kind, text):
        if kind in self.global_shortcut.FAILED:
            self.statusBar().showMessage(text, 15000)

    def closeEvent(self, event):
        self.closing = True
        self.global_shortcut.stop()
        self.remember_scroll()
        self.save_personal_state()
        # Close child content dialogs so their pages stop with the main view.
        from PySide6.QtWidgets import QDialog
        for dialog in self.findChildren(QDialog):
            dialog.close()
        if self.store:
            self.store.set("geometry_" + self.mode, bytes(self.saveGeometry().toBase64()).decode())
        if self.store:
            self.store.close()
        self.jobs.close()
        self.audio.close()
        # Destroy WebEngine pages before their off-the-record profile and corpus.
        self.view.stop()
        self.corpus.close()
        super().closeEvent(event)
