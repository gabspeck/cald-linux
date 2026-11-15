"""Native supplemental-content and picture browsing windows."""

from urllib.parse import parse_qs, unquote, urlsplit

from collections import OrderedDict
from PySide6.QtCore import QAbstractListModel, QModelIndex, QSortFilterProxyModel, QSize, Qt
from PySide6.QtGui import QIcon, QPixmap
from PySide6.QtWidgets import QDialog, QHBoxLayout, QLineEdit, QListView, QPushButton, QSplitter, QVBoxLayout

from .corpus import Table
from .html_content import HtmlAdapter
from .printing import print_view
from .webview import ContentView


class ResourceDialog(QDialog):
    def __init__(self, window, collection, path, title, *, picture=False):
        super().__init__(window)
        self.window = window
        self.collection = collection
        self.picture = picture
        self.setWindowTitle(title)
        self.resize(820, 700)
        self.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose)
        self.history = []
        self.position = -1
        self.layout = QVBoxLayout(self)
        controls = QHBoxLayout()
        self.back = QPushButton("Back")
        self.back.clicked.connect(self.go_back)
        controls.addWidget(self.back)
        self.forward = QPushButton("Forward")
        self.forward.clicked.connect(self.go_forward)
        controls.addWidget(self.forward)
        controls.addStretch()
        self.print_button = QPushButton("Print")
        self.print_button.setAccessibleName("Print this page")
        self.print_button.clicked.connect(lambda: print_view(self, self.view, self.windowTitle()))
        controls.addWidget(self.print_button)
        self.help_topic = "understanding_dictionary_entries.htm"
        help_button = QPushButton("Help")
        help_button.clicked.connect(lambda: window.help(self.help_topic))
        controls.addWidget(help_button)
        self.layout.addLayout(controls)
        self.view = ContentView(window.corpus)
        self.view.content_page.action.connect(window.action)
        self.view.content_page.navigate.connect(self.navigate)
        self.layout.addWidget(self.view)
        self.view.loadFinished.connect(self.apply_preferences)
        from .output import attributed_copy
        self.view.loadFinished.connect(lambda ok: ok and attributed_copy(self.view))
        self.load(collection, path, title)

    def apply_preferences(self, *args):
        if getattr(self.window, "store", None):
            from .preferences import apply_view_preferences
            apply_view_preferences(self.window.store, self.view)

    def load(self, collection, path, title, *, record=True):
        adapter = HtmlAdapter(self.window.corpus, collection, path)
        self.view.show_html(adapter.render(title=title, picture=self.picture, focus=getattr(self, "focus_area", None)))
        self.setWindowTitle(adapter.title)
        if record:
            self.history = self.history[:self.position + 1] + [(collection, path, title, getattr(self, "focus_area", None))]
            self.position = len(self.history) - 1
        self.back.setEnabled(self.position > 0)
        self.forward.setEnabled(self.position + 1 < len(self.history))

    def navigate(self, url):
        parsed = urlsplit(url)
        if parsed.netloc == "content":
            from .webview import resource_request
            try:
                collection, path = resource_request(url.replace("cald://content/", "cald://resource/", 1))
                self.load(collection, path, self.windowTitle())
            except ValueError as error:
                self.window.statusBar().showMessage(str(error))
        else:
            self.window.navigate(url)

    def go_back(self):
        if self.position > 0:
            self.position -= 1
            collection, path, title, self.focus_area = self.history[self.position]
            self.load(collection, path, title, record=False)

    def go_forward(self):
        if self.position + 1 < len(self.history):
            self.position += 1
            collection, path, title, self.focus_area = self.history[self.position]
            self.load(collection, path, title, record=False)

    def done(self, result):
        self.view.stop()
        super().done(result)


class PicturesDialog(ResourceDialog):
    def __init__(self, window, row=None, area=None):
        self.focus_area = area
        table = Table(window.root, window.root / "cald3.data/pict.skn/toc.skn")
        try:
            topics = [(table.text(i, "TITLE"), table.text(i, "REF")) for i in range(len(table)) if table.text(i, "REF")]
            # Source openPictureDictionary IDs refer to the table of contents,
            # not to rows in the separately ordered virtual filesystem.
            path = table.text(row, "REF") if row is not None and 0 <= row < len(table) else ""
        finally:
            table.close()
        path = path or topics[0][1]
        title = next((title for title, reference in topics if reference == path), "Pictures")
        super().__init__(window, "pict", path, title, picture=True)
        self.resize(1040, 740)
        self.setWindowTitle("Picture dictionary")
        self.help_topic = "finding_and_working_with_pictures.htm"
        self.search = QLineEdit()
        self.search.setPlaceholderText("Filter pictures…")
        self.search.setAccessibleName("Find an illustration")
        self.layout.insertWidget(1, self.search)
        self.topics = QListView()
        self.topics.setAccessibleName("Picture categories")
        self.topic_model = PictureRows(window.corpus, topics, self.topics)
        self.proxy = QSortFilterProxyModel(self.topics)
        self.proxy.setSourceModel(self.topic_model)
        self.proxy.setFilterCaseSensitivity(Qt.CaseSensitivity.CaseInsensitive)
        self.topics.setModel(self.proxy)
        self.topics.setIconSize(QSize(48, 48))
        self.topics.setUniformItemSizes(True)
        splitter = QSplitter()
        self.layout.removeWidget(self.view)
        splitter.addWidget(self.topics)
        splitter.addWidget(self.view)
        splitter.setSizes([240, 800])
        self.layout.addWidget(splitter)
        # Show which category is open without reloading it (which would drop
        # the highlighted area).
        opened = next((i for i, (_, reference) in enumerate(topics) if reference == path), None)
        if opened is not None:
            current = self.proxy.mapFromSource(self.topic_model.index(opened, 0))
            self.topics.selectionModel().setCurrentIndex(current, self.topics.selectionModel().SelectionFlag.ClearAndSelect)
            self.topics.scrollTo(current)
        self.topics.selectionModel().currentChanged.connect(self.topic_changed)
        self.search.textChanged.connect(self.proxy.setFilterFixedString)

    def topic_changed(self, index, previous=None):
        if index.isValid():
            self.focus_area = None
            self.load("pict", index.data(Qt.ItemDataRole.UserRole), index.data(Qt.ItemDataRole.DisplayRole))

    def navigate(self, url):
        """Hotspots, the picture and its word list open the Picture Look Up
        window beside the picture (picture.js areaClick), not the main window."""
        parsed = urlsplit(url)
        if parsed.scheme == "cald" and parsed.netloc == "entry" and parsed.fragment:
            from .validation import id_path
            entry_id, sense_id = unquote(parsed.path.lstrip("/")), unquote(parsed.fragment)
            try:
                id_path(entry_id)
                id_path(sense_id)
            except Exception as error:
                self.window.statusBar().showMessage(str(error))
                return
            if self.lookup is None:
                self.lookup = PictureLookupDialog(self.window, self)
            if self.lookup.show_sense(entry_id, sense_id):
                return
        super().navigate(url)

    lookup = None

    def done(self, result):
        if self.lookup is not None:
            self.lookup.close()
        super().done(result)


class PictureLookupDialog(QDialog):
    """The original Picture Look Up popup: the clicked meaning, from its
    as.skn record, with a button to show it in the main dictionary."""

    def __init__(self, window, parent):
        super().__init__(parent)
        self.window = window
        self.entry_id = self.sense_id = None
        self.setWindowTitle("Picture Look Up")
        self.resize(440, 320)
        layout = QVBoxLayout(self)
        self.view = ContentView(window.corpus)
        self.view.setAccessibleName("Picture look up")
        self.view.content_page.action.connect(window.action)
        self.view.content_page.navigate.connect(window.navigate)
        from .output import attributed_copy
        self.view.loadFinished.connect(self.apply_preferences)
        self.view.loadFinished.connect(lambda ok: ok and attributed_copy(self.view))
        layout.addWidget(self.view, 1)
        controls = QHBoxLayout()
        controls.addStretch()
        self.show_button = QPushButton("Show in main dictionary")
        self.show_button.clicked.connect(self.show_in_main)
        controls.addWidget(self.show_button)
        layout.addLayout(controls)

    def apply_preferences(self, *args):
        if getattr(self.window, "store", None):
            from .preferences import apply_view_preferences
            apply_view_preferences(self.window.store, self.view)

    def show_sense(self, entry_id, sense_id):
        """Show one meaning; False when it has no record (the caller then opens the entry)."""
        from .content import Renderer, document, parse_xml
        from .validation import id_path
        try:
            source = self.window.corpus.read("as", id_path(sense_id))
        except Exception:
            return False
        renderer = Renderer(self.window.corpus)
        renderer.entry_id = entry_id
        body = renderer.node(parse_xml(source))
        self.entry_id, self.sense_id = entry_id, sense_id
        self.view.show_html(document(body, title="Picture Look Up"))
        self.show()
        self.raise_()
        return True

    def show_in_main(self):
        if self.entry_id:
            self.window.open_entry(self.entry_id, self.sense_id)
            self.window.showNormal()
            self.window.raise_()
            self.window.activateWindow()

    def done(self, result):
        self.view.stop()
        super().done(result)


class PictureRows(QAbstractListModel):
    def __init__(self, corpus, topics, parent=None):
        super().__init__(parent)
        self.corpus, self.topics = corpus, topics
        self.icons = OrderedDict()

    def rowCount(self, parent=QModelIndex()):
        return 0 if parent.isValid() else len(self.topics)

    def icon_source(self, path):
        """476 pictures have a thumbnail; the rest use their full image, scaled."""
        name = path.rsplit(".", 1)[0] + ".jpg"
        for collection in ("thumb", "pict"):
            if name in self.corpus.collection(collection).paths:
                return collection, name
        return None

    def data(self, index, role=Qt.ItemDataRole.DisplayRole):
        if not index.isValid():
            return None
        title, path = self.topics[index.row()]
        if role in {Qt.ItemDataRole.DisplayRole, Qt.ItemDataRole.AccessibleTextRole}:
            return title
        if role == Qt.ItemDataRole.UserRole:
            return path
        if role == Qt.ItemDataRole.DecorationRole:
            thumbnail = self.icon_source(path)
            if thumbnail is None:
                return None
            if thumbnail not in self.icons:
                pixmap = QPixmap()
                pixmap.loadFromData(self.corpus.read(*thumbnail))
                self.icons[thumbnail] = QIcon(pixmap.scaled(48, 48, Qt.AspectRatioMode.KeepAspectRatio, Qt.TransformationMode.SmoothTransformation))
                while len(self.icons) > 128:
                    self.icons.popitem(last=False)
            self.icons.move_to_end(thumbnail)
            return self.icons[thumbnail]


class HtmlDialog(QDialog):
    """A small window for application-made pages (the colour key), with Print."""

    def __init__(self, window, title, source):
        super().__init__(window)
        self.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose)
        self.setWindowTitle(title)
        self.resize(460, 340)
        layout = QVBoxLayout(self)
        self.view = ContentView(window.corpus)
        layout.addWidget(self.view)
        controls = QHBoxLayout()
        self.print_button = QPushButton("Print")
        self.print_button.clicked.connect(lambda: print_view(self, self.view, title))
        controls.addStretch()
        controls.addWidget(self.print_button)
        help_button = QPushButton("Help")
        help_button.clicked.connect(lambda: window.help("the_dictionary_window_explained.htm"))
        controls.addWidget(help_button)
        layout.addLayout(controls)
        self.view.show_html(source)

    def done(self, result):
        self.view.stop()
        super().done(result)
