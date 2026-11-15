"""Native SMART and advanced-search catalogs with virtualized result views."""

from collections import OrderedDict
from dataclasses import dataclass
from urllib.parse import unquote, urlsplit

from PySide6.QtCore import QAbstractListModel, QEvent, QModelIndex, QObject, QPointF, QSize, Qt, Signal
from PySide6.QtGui import QAbstractTextDocumentLayout, QPainter, QTextDocument
from PySide6.QtWidgets import (QApplication, QCheckBox, QComboBox, QDialog, QFormLayout,
    QHBoxLayout, QLabel, QLineEdit, QListView, QListWidget, QListWidgetItem, QPushButton, QSplitter, QStyledItemDelegate,
    QStyle, QStyleOptionViewItem, QTreeWidget, QTreeWidgetItem, QVBoxLayout, QWidget)

from .catalogs import advanced_filters
from .content import Renderer, document, escape, parse_action, parse_xml
from .corpus import Corpus
from .jobs import Jobs
from .lookup import Lookup
from .thesaurus import RECOVERABLE_CODES, category_path
from .validation import id_path


@dataclass(frozen=True)
class Category:
    code: str
    title: str
    parent: str
    relations: tuple
    notice: str


def category(corpus, code):
    root = parse_xml(corpus.read("st", category_path(code)))
    relations = tuple((node.tag, node.findtext("id", ""), node.findtext("description", ""))
                      for node in root if node.tag in {"ancestor", "parent", "sibling", "child"})
    return Category(code, root.findtext("me/description", code), root.findtext("parent/id", ""),
                    relations, root.findtext("reconstruction", ""))


def categories(corpus):
    codes = [path.rsplit("/", 1)[-1][:-4] for path in corpus.collection("st").paths]
    codes.extend(code for code in sorted(RECOVERABLE_CODES) if code not in codes)
    return {code: category(corpus, code) for code in codes}


class ExpandedRows(QAbstractListModel):
    HtmlRole = Qt.ItemDataRole.UserRole + 1

    def __init__(self, corpus, parent=None):
        super().__init__(parent)
        self.corpus = corpus
        self.values = []
        self.cache = OrderedDict()

    def rowCount(self, parent=QModelIndex()):
        return 0 if parent.isValid() else len(self.values)

    def data(self, index, role=Qt.ItemDataRole.DisplayRole):
        if not index.isValid():
            return None
        result = self.values[index.row()]
        if role in {Qt.ItemDataRole.DisplayRole, Qt.ItemDataRole.AccessibleTextRole}:
            return result.text
        if role == self.HtmlRole:
            key = (result.collection, result.source_row)
            if key not in self.cache:
                renderer = Renderer(self.corpus)
                renderer.entry_id = result.entry_id
                source = parse_xml(self.corpus.read("as", id_path(result.sense_id)))
                self.cache[key] = f"<b>{escape(result.text)}</b>" + renderer.node(source)
                while len(self.cache) > 80:
                    self.cache.popitem(last=False)
            self.cache.move_to_end(key)
            return self.cache[key]

    def replace(self, values):
        self.beginResetModel()
        self.values = list(values)
        self.cache.clear()
        self.endResetModel()


class RichDelegate(QStyledItemDelegate):
    link = Signal(str)

    def text_document(self, option, index):
        text = QTextDocument()
        text.setDefaultFont(option.font)
        text.setDefaultStyleSheet("div {margin:4px 0} a {color:#007565} summary {font-weight:bold} .source-eg {color:#59685e}")
        text.setHtml(index.data(ExpandedRows.HtmlRole))
        text.setTextWidth(max(180, option.rect.width() - 24))
        return text

    def sizeHint(self, option, index):
        text = self.text_document(option, index)
        return QSize(int(text.idealWidth()) + 24, int(text.size().height()) + 24)

    def paint(self, painter, option, index):
        opt = QStyleOptionViewItem(option)
        self.initStyleOption(opt, index)
        opt.text = ""
        style = opt.widget.style() if opt.widget else QApplication.style()
        style.drawControl(QStyle.ControlElement.CE_ItemViewItem, opt, painter, opt.widget)
        text = self.text_document(option, index)
        painter.save()
        painter.translate(option.rect.x() + 12, option.rect.y() + 12)
        context = QAbstractTextDocumentLayout.PaintContext()
        context.palette = option.palette
        text.documentLayout().draw(painter, context)
        painter.restore()

    def editorEvent(self, event, model, option, index):
        if event.type() == QEvent.Type.MouseButtonRelease:
            text = self.text_document(option, index)
            anchor = text.documentLayout().anchorAt(event.position() - QPointF(option.rect.topLeft()) - QPointF(12, 12))
            if anchor:
                self.link.emit(anchor)
                return True
        return super().editorEvent(event, model, option, index)


class SearchSignals(QObject):
    done = Signal(str, int, object, object)


class DiscoveryDialog(QDialog):
    def __init__(self, window, *, advanced=False, code=None, also=()):
        super().__init__(window)
        self.window = window
        self.corpus = Corpus(window.root)
        self.jobs = Jobs(workers=1)
        self.signals = SearchSignals(self)
        self.signals.done.connect(self.completed)
        self.advanced = advanced
        self.setWindowTitle("Advanced search" if advanced else "SMART thesaurus")
        self.resize(1000, 700)
        self.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose)
        layout = QVBoxLayout(self)
        self.query = QLineEdit()
        self.query.setAccessibleName("Optional advanced-search words" if advanced else "Find a thesaurus category")
        self.query.setPlaceholderText("Optional: type a word" if advanced else "Filter categories…")
        self.query.returnPressed.connect(self.search)
        layout.addWidget(self.query)
        splitter = QSplitter()
        self.filters = []
        if advanced:
            form_widget = QWidget()
            form = QFormLayout(form_widget)
            for group in advanced_filters(self.corpus):
                control = QComboBox()
                control.setAccessibleName(group[0])
                control.addItem("any", "")
                for name, token in group[1:]:
                    control.addItem(name, token)
                self.filters.append(control)
                form.addRow(group[0], control)
            splitter.addWidget(form_widget)
        else:
            self.tree = QTreeWidget()
            self.tree.setHeaderHidden(True)
            self.tree.setAccessibleName("SMART category hierarchy")
            self.catalog = categories(self.corpus)
            self.items = {key: QTreeWidgetItem([value.title]) for key, value in self.catalog.items()}
            for key, item in self.items.items():
                item.setData(0, Qt.ItemDataRole.UserRole, key)
                parent = self.catalog[key].parent
                if parent and parent in self.items and parent != key:
                    self.items[parent].addChild(item)
                else:
                    self.tree.addTopLevelItem(item)
            self.tree.sortItems(0, Qt.SortOrder.AscendingOrder)
            self.tree.currentItemChanged.connect(self.category_selected)
            self.query.textChanged.connect(self.filter_categories)
            # Original "browse" view of a category page: its ancestors, parent,
            # children and siblings, plus the opening sense's other categories.
            self.also = tuple(other for other in also if other in self.catalog)
            self.related = QListWidget()
            self.related.setAccessibleName("Related SMART categories")
            self.related.itemActivated.connect(self.related_activated)
            side = QSplitter(Qt.Orientation.Vertical)
            side.addWidget(self.tree)
            related_box = QWidget()
            related_layout = QVBoxLayout(related_box)
            related_layout.setContentsMargins(0, 0, 0, 0)
            related_layout.addWidget(QLabel("Related categories"))
            related_layout.addWidget(self.related)
            side.addWidget(related_box)
            side.setSizes([420, 260])
            splitter.addWidget(side)
        self.results = QListView()
        self.results.setAccessibleName("Discovery results")
        self.model = ExpandedRows(self.corpus, self.results)
        self.results.setModel(self.model)
        self.compact_delegate = QStyledItemDelegate(self.results)
        self.rich_delegate = RichDelegate(self.results)
        self.rich_delegate.link.connect(self.follow_link)
        self.results.setLayoutMode(QListView.LayoutMode.Batched)
        self.results.setBatchSize(20)
        self.results.activated.connect(self.open_result)
        splitter.addWidget(self.results)
        splitter.setSizes([300, 700])
        layout.addWidget(splitter, 1)
        self.message = QLabel("Choose filters and Find." if advanced else "Choose a category to explore related vocabulary.")
        self.message.setWordWrap(True)
        layout.addWidget(self.message)
        controls = QHBoxLayout()
        find = QPushButton("Find")
        find.clicked.connect(self.search)
        controls.addWidget(find)
        clear = QPushButton("Clear")
        clear.clicked.connect(self.clear)
        controls.addWidget(clear)
        self.expanded = QCheckBox("Expanded results")
        self.expanded.toggled.connect(self.change_view)
        controls.addWidget(self.expanded)
        # The original opens both SMART and advanced search in the full view.
        self.expanded.setChecked(True)
        from .output import scope_buttons
        self.output_buttons = scope_buttons(self, controls, {"selection": "current selection", "results": "search results"}, self.output)
        controls.addStretch()
        help_button = QPushButton("Help")
        help_button.clicked.connect(lambda: self.window.help("to_do_an_advanced_search.htm" if advanced else "using_smart_thesaurus.htm"))
        controls.addWidget(help_button)
        close = QPushButton("Close")
        close.clicked.connect(self.close)
        controls.addWidget(close)
        layout.addLayout(controls)
        if code and not advanced and code in self.items:
            self.tree.setCurrentItem(self.items[code])
            self.tree.scrollToItem(self.items[code])

    def filter_categories(self, text):
        text = text.casefold()
        matches = {key for key, value in self.catalog.items() if text in value.title.casefold()}
        for key in list(matches):
            seen = set()
            parent = self.catalog[key].parent
            while parent in self.catalog and parent not in seen:
                matches.add(parent)
                seen.add(parent)
                parent = self.catalog[parent].parent
        for key, item in self.items.items():
            item.setHidden(bool(text) and key not in matches)
        if text:
            self.tree.expandAll()

    def category_selected(self, item, previous=None):
        if item is not None:
            self.show_related(item.data(0, Qt.ItemDataRole.UserRole))
        self.search()

    def show_related(self, code):
        self.related.clear()
        def add(label, target):
            entry = QListWidgetItem(label)
            entry.setData(Qt.ItemDataRole.UserRole, target)
            if target not in self.items:
                entry.setFlags(entry.flags() & ~Qt.ItemFlag.ItemIsEnabled)
            self.related.addItem(entry)
        current = self.catalog[code]
        groups = {"ancestor": [], "parent": [], "child": [], "sibling": []}
        for kind, target, title in current.relations:
            groups[kind].append((target, title))
        for target, title in groups["ancestor"]:
            if target:
                add(f"Broader: {title}", target)
        for target, title in groups["parent"]:
            add(f"Parent: {title}", target)
        add(f"This category: {current.title}", code)
        for target, title in sorted(groups["child"], key=lambda pair: pair[1].casefold()):
            add(f"Narrower: {title}", target)
        for target, title in sorted(groups["sibling"], key=lambda pair: pair[1].casefold()):
            add(f"Related: {title}", target)
        for target in self.also:
            if target != code:
                add(f"See also: {self.catalog[target].title}", target)
        if current.notice:
            add("Hierarchy details are unavailable for this reconstructed category.", "")

    def related_activated(self, item):
        target = item.data(Qt.ItemDataRole.UserRole)
        if target in self.items:
            self.tree.setCurrentItem(self.items[target])
            self.tree.scrollToItem(self.items[target])

    def search(self):
        if self.advanced:
            query = " ".join([self.query.text(), *(control.currentData() for control in self.filters)]).strip()
            collection = "as"
            notice = ""
        else:
            item = self.tree.currentItem()
            if not item:
                return
            code = item.data(0, Qt.ItemDataRole.UserRole)
            query, collection = f'"{code}*"', "st"
            notice = self.catalog[code].notice
        if not query:
            self.model.replace([])
            self.message.setText("Choose at least one filter or enter a word.")
            return
        self.message.setText("Searching…")
        def find(cancel):
            lookup = Lookup(self.window.index_path)
            lookup.db.set_progress_handler(lambda: int(cancel.is_set()), 1000)
            try:
                return lookup.search(query, collection), notice
            finally:
                lookup.close()
        self.jobs.submit("discovery", find, self.signals.done.emit)

    def completed(self, channel, request, value, error):
        if not self.jobs.current(channel, request):
            return
        if error:
            self.message.setText(str(error))
            return
        results, notice = value
        self.model.replace(results)
        count = f"{len(results):,} match" + ("" if len(results) == 1 else "es")
        self.message.setText(count + (" · " + notice if notice else ""))

    def change_view(self, expanded):
        self.results.setItemDelegate(self.rich_delegate if expanded else self.compact_delegate)
        self.results.setUniformItemSizes(not expanded)
        self.results.doItemsLayout()

    def output_data(self, scope):
        """The selected result or the results, as the view shows them."""
        from . import output
        if scope == "selection":
            index = self.results.currentIndex()
            rows = [index.row()] if index.isValid() else []
        else:
            # getSearchString(1000) for the list, getSearchEntry(200) in full view.
            rows = range(min(self.model.rowCount(), output.ENTRY_LIMIT if self.expanded.isChecked() else output.RESULT_LIMIT))
        if not rows:
            return None
        if self.expanded.isChecked():
            return output.html_fragment([self.model.data(self.model.index(row, 0), ExpandedRows.HtmlRole) for row in rows])
        return output.results_fragment([self.model.values[row] for row in rows])

    def output(self, verb, scope):
        from . import output
        data = self.output_data(scope)
        if not data:
            self.message.setText("Select a result or search first.")
        elif verb == "copy":
            output.copy(data)
            self.message.setText("Copied.")
        else:
            output.print_document(self, self.corpus, data, self.windowTitle(),
                                  lambda accepted: self.message.setText("Printed." if accepted else "Printing cancelled."))

    def clear(self):
        self.jobs.cancel("discovery")
        self.query.clear()
        for control in self.filters:
            control.setCurrentIndex(0)
        self.model.replace([])
        self.message.setText("0 matches")

    def open_result(self, index):
        if index.isValid():
            result = self.model.values[index.row()]
            self.window.open_entry(result.entry_id, result.sense_id, context=result.context, highlight=result.highlight)
            self.window.raise_()

    def follow_link(self, url):
        if urlsplit(url).netloc == "action":
            action, args = parse_action(url)
            self.window.action(action, args)
        else:
            self.window.navigate(url)

    def done(self, result):
        self.jobs.close()
        self.corpus.close()
        super().done(result)
