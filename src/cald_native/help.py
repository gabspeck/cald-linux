"""Help: the original help centre's contents plus native Linux pages.

The original popup loaded RoboHelp WebHelp from help.skn, whose script-built
frames are replaced here by a native contents tree (from whxdata/whtdata0.xml)
and topics rendered without scripts. Native pages cover what the Windows help
could not: installation, keyboard, desktop integration and recovery.
"""

from importlib.resources import files
import re

from PySide6.QtCore import Qt
from PySide6.QtWidgets import (QDialog, QDialogButtonBox, QHBoxLayout, QLineEdit, QPushButton, QSplitter,
    QTreeWidget, QTreeWidgetItem, QVBoxLayout, QWidget)

from .content import document
from .paths import CorpusError
from .webview import ContentView


TOPICS = {
    "linux": "CALD3 on Linux",
    "keyboard": "Keyboard shortcuts",
    "desktop": "Looking up words from other applications",
    "pronunciation": "Pronunciation practice",
    "recovery": "Solving problems",
}

# Help routes from the application's windows (original topics unless native).
ROUTES = {
    "main": "the_dictionary_window_explained.htm",
    "quick": "the_quickfind_window_explained.htm",
    "super": "the_superwrite_window_explained.htm",
    "smart": "using_smart_thesaurus.htm",
    "advanced": "to_do_an_advanced_search.htm",
    "pictures": "finding_and_working_with_pictures.htm",
    "study": "to_view_study_pages.htm",
    "exercises": "to_do_an_exercise.htm",
    "lists": "working_with_your_lists.htm",
    "notes": "to_view_your_notes.htm",
    "preferences": "to_customise_the_dictionary.htm",
    "pronunciation": "native:pronunciation",
}


def page(topic):
    if topic not in TOPICS:
        raise CorpusError(f"Unknown help topic: {topic}")
    return files("cald_native").joinpath("assets", "help", topic + ".html").read_text(encoding="utf-8")


def contents(corpus):
    """The original contents: [(name, url or None, children)]."""
    source = corpus.read("help", "whxdata/whtdata0.xml").decode("cp1252")
    root = []
    stack = [root]
    for match in re.finditer(r'<(/?)(book|item)\b([^>]*?)(/?)>', source):
        closing, tag, attributes, empty = match.groups()
        if closing:
            stack.pop()
            continue
        values = dict(re.findall(r'(\w+)="([^"]*)"', attributes))
        node = (values.get("name", ""), values.get("url"), [])
        stack[-1].append(node)
        if tag == "book" and not empty:
            stack.append(node[2])
    return root


class HelpWindow(QDialog):
    def __init__(self, window, topic=None):
        super().__init__(window)
        self.window = window
        self.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose)
        self.setWindowTitle("Help")
        self.resize(1000, 720)
        self.history, self.position = [], -1
        self.texts = {}
        layout = QVBoxLayout(self)
        controls = QHBoxLayout()
        self.back = QPushButton("Back")
        self.forward = QPushButton("Forward")
        self.back.clicked.connect(lambda: self.step(-1))
        self.forward.clicked.connect(lambda: self.step(1))
        controls.addWidget(self.back)
        controls.addWidget(self.forward)
        self.filter = QLineEdit()
        self.filter.setPlaceholderText("Find a help topic…")
        self.filter.setAccessibleName("Find a help topic")
        self.filter.textChanged.connect(self.filter_topics)
        controls.addWidget(self.filter)
        layout.addLayout(controls)
        self.tree = QTreeWidget()
        self.tree.setHeaderHidden(True)
        self.tree.setAccessibleName("Help contents")
        self.items = {}
        native = QTreeWidgetItem(["CALD3 on Linux"])
        self.tree.addTopLevelItem(native)
        for key, title in TOPICS.items():
            self.add_item(native, title, "native:" + key)
        native.setExpanded(True)
        def build(parent, nodes):
            for name, url, children in nodes:
                if url:
                    self.add_item(parent, name, url)
                else:
                    book = QTreeWidgetItem([name])
                    parent.addChild(book) if isinstance(parent, QTreeWidgetItem) else parent.addTopLevelItem(book)
                    build(book, children)
        build(self.tree, contents(window.corpus))
        self.tree.currentItemChanged.connect(self.item_changed)
        self.view = ContentView(window.corpus)
        self.view.setAccessibleName("Help topic")
        self.view.content_page.action.connect(self.action)
        self.view.content_page.navigate.connect(self.navigate)
        splitter = QSplitter()
        splitter.addWidget(self.tree)
        splitter.addWidget(self.view)
        splitter.setSizes([320, 680])
        layout.addWidget(splitter)
        buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Close)
        buttons.rejected.connect(self.reject)
        layout.addWidget(buttons)
        self.show_topic(topic or "welcome.htm")

    def add_item(self, parent, title, key):
        item = QTreeWidgetItem([title])
        item.setData(0, Qt.ItemDataRole.UserRole, key)
        parent.addChild(item) if isinstance(parent, QTreeWidgetItem) else parent.addTopLevelItem(item)
        self.items.setdefault(key, item)

    def show_topic(self, key, *, record=True):
        """Show an original topic (help.skn path) or a native one ("native:name")."""
        path, _, anchor = key.partition("#")
        if path.startswith("native:"):
            name = path.split(":", 1)[1]
            self.view.show_html(document(page(name), title=TOPICS[name]))
            title = TOPICS[name]
        else:
            from .html_content import HtmlAdapter
            adapter = HtmlAdapter(self.window.corpus, "help", path)
            self.view.show_html(adapter.render(title="Help"), anchor)
            title = adapter.title
        self.setWindowTitle(f"Help · {title}")
        if record:
            self.history = self.history[:self.position + 1] + [key]
            self.position = len(self.history) - 1
        self.back.setEnabled(self.position > 0)
        self.forward.setEnabled(self.position + 1 < len(self.history))
        item = self.items.get(path)
        if item is not None and self.tree.currentItem() is not item:
            self.tree.blockSignals(True)
            self.tree.setCurrentItem(item)
            self.tree.blockSignals(False)

    def step(self, direction):
        target = self.position + direction
        if 0 <= target < len(self.history):
            self.position = target
            self.show_topic(self.history[target], record=False)

    def item_changed(self, item, previous=None):
        key = item.data(0, Qt.ItemDataRole.UserRole) if item else None
        if key:
            self.show_topic(key)

    def action(self, name, arguments):
        if name == "help":
            if arguments["topic"] in TOPICS:
                self.show_topic("native:" + arguments["topic"])
        else:
            self.window.action(name, arguments)

    def navigate(self, url):
        from urllib.parse import urlsplit
        if urlsplit(url).netloc == "content":
            from .webview import resource_request
            collection, path = resource_request(url.replace("cald://content/", "cald://resource/", 1))
            if collection == "help":
                self.show_topic(path)
                return
        self.window.navigate(url)

    def topic_text(self, key):
        if key not in self.texts:
            if key.startswith("native:"):
                source = page(key.split(":", 1)[1])
            else:
                source = self.window.corpus.read("help", key).decode("cp1252", errors="replace")
                source = re.sub(r"<script.*?</script>", " ", source, flags=re.S | re.I)
            self.texts[key] = re.sub(r"\s+", " ", re.sub(r"<[^>]+>", " ", source)).casefold()
        return self.texts[key]

    def filter_topics(self, text):
        """Show topics whose title or text contains the words (the original Search tab)."""
        words = text.casefold().split()
        def visit(item):
            key = item.data(0, Qt.ItemDataRole.UserRole)
            visible = False
            for index in range(item.childCount()):
                visible |= visit(item.child(index))
            if key:
                haystack = item.text(0).casefold() + " " + self.topic_text(key)
                visible |= all(word in haystack for word in words)
            item.setHidden(bool(words) and not visible)
            if words and visible:
                item.setExpanded(True)
            return visible
        for index in range(self.tree.topLevelItemCount()):
            visit(self.tree.topLevelItem(index))

    def done(self, result):
        self.view.stop()
        super().done(result)
