"""Integrated native study catalog and PDF reader."""

from PySide6.QtCore import QSize, Qt, QTemporaryFile
from PySide6.QtGui import QPainter, QPixmap
from PySide6.QtPdf import QPdfDocument
from PySide6.QtPrintSupport import QPrintDialog, QPrinter
from PySide6.QtWidgets import (QDialog, QHBoxLayout, QLabel, QPushButton, QSpinBox,
    QScrollArea, QSizePolicy, QSplitter, QTreeWidget, QTreeWidgetItem, QVBoxLayout, QWidget)

from .catalogs import study_topics


class PdfCanvas(QScrollArea):
    """Render one page with Qt PDF; keep native scrolling and focus controls."""

    def __init__(self, document):
        super().__init__()
        self.document = document
        self.page_number = 0
        self.factor = 1.0
        self.fit_width = True
        self.image = QLabel()
        self.image.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.setWidget(self.image)

    def render_page(self):
        if self.document.status() != QPdfDocument.Status.Ready:
            return
        points = self.document.pagePointSize(self.page_number)
        factor = max(.1, (self.viewport().width() - 24) / points.width()) if self.fit_width else self.factor
        # Bound rendered memory, even at 400% on unusually large source pages.
        factor = min(factor, (16_000_000 / (points.width() * points.height())) ** .5)
        size = QSize(max(1, int(points.width() * factor)), max(1, int(points.height() * factor)))
        self.image.setPixmap(QPixmap.fromImage(self.document.render(self.page_number, size)))
        self.image.resize(size)

    def resizeEvent(self, event):
        super().resizeEvent(event)
        if self.fit_width:
            self.render_page()

    def set_page(self, number):
        self.page_number = number
        self.render_page()
        self.verticalScrollBar().setValue(0)

    def set_zoom(self, factor=None):
        self.fit_width = factor is None
        if factor is not None:
            self.factor = factor
        self.render_page()


class StudyDialog(QDialog):
    def __init__(self, window, group=None, row=None):
        super().__init__(window)
        self.window = window
        self.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose)
        self.closed = False
        self.setWindowTitle("Study pages")
        self.resize(1000, 750)
        layout = QVBoxLayout(self)
        self.tree = QTreeWidget()
        self.tree.setHeaderHidden(True)
        self.tree.setAccessibleName("Study topics")
        self.items = {}
        topics = study_topics(window.root)
        for group_index, (heading, entries) in enumerate(zip(["Vocabulary, grammar and pronunciation", "General information"], topics)):
            branch = QTreeWidgetItem([heading])
            self.tree.addTopLevelItem(branch)
            for index, (title, path) in enumerate(entries):
                item = QTreeWidgetItem([title])
                item.setData(0, Qt.ItemDataRole.UserRole, path)
                branch.addChild(item)
                self.items[(group_index, index)] = item
            branch.setExpanded(True)
        self.document = QPdfDocument(self)
        self.source_file = None
        self.viewer = PdfCanvas(self.document)
        self.viewer.setAccessibleName("Study document")
        controls = QHBoxLayout()
        self.page = QSpinBox()
        self.page.setAccessibleName("Study document page")
        self.page.setRange(1, 1)
        self.page.valueChanged.connect(lambda value: self.viewer.set_page(value - 1))
        previous_button = QPushButton("Previous page")
        previous_button.clicked.connect(lambda: self.page.setValue(self.page.value() - 1))
        next_button = QPushButton("Next page")
        next_button.clicked.connect(lambda: self.page.setValue(self.page.value() + 1))
        controls.addWidget(previous_button)
        controls.addWidget(next_button)
        self.zoom = QSpinBox()
        self.zoom.setRange(25, 400)
        self.zoom.setValue(100)
        self.zoom.setSuffix("%")
        self.zoom.setAccessibleName("Study document zoom")
        self.zoom.valueChanged.connect(self.zoom_changed)
        controls.addWidget(QLabel("Page"))
        controls.addWidget(self.page)
        controls.addWidget(QLabel("Zoom"))
        controls.addWidget(self.zoom)
        fit = QPushButton("Fit width")
        fit.clicked.connect(lambda: self.viewer.set_zoom())
        controls.addWidget(fit)
        print_button = QPushButton("Print")
        print_button.clicked.connect(self.print_document)
        controls.addWidget(print_button)
        help_button = QPushButton("Help")
        help_button.clicked.connect(lambda: hasattr(window, "help") and window.help("to_view_study_pages.htm"))
        controls.addWidget(help_button)
        controls.addStretch()
        right = QWidget()
        right_layout = QVBoxLayout(right)
        right_layout.addLayout(controls)
        right_layout.addWidget(self.viewer)
        splitter = QSplitter()
        splitter.addWidget(self.tree)
        splitter.addWidget(right)
        splitter.setSizes([240, 760])
        # The document takes all spare height; the status line keeps one line.
        layout.addWidget(splitter, 1)
        self.message = QLabel()
        self.message.setSizePolicy(QSizePolicy.Policy.Preferred, QSizePolicy.Policy.Fixed)
        layout.addWidget(self.message)
        self.document.statusChanged.connect(self.document_status)
        self.tree.currentItemChanged.connect(self.load_topic)
        self.tree.setCurrentItem(self.items.get((group, row), self.items[(0, 0)]))

    def current_page(self, page):
        self.page.blockSignals(True)
        self.page.setValue(page + 1)
        self.page.blockSignals(False)

    def zoom_changed(self, value):
        self.viewer.set_zoom(value / 100)

    def load_topic(self, item, previous=None):
        path = item.data(0, Qt.ItemDataRole.UserRole) if item else None
        if not path:
            return
        try:
            data = self.window.corpus.read("study_pages", path)
            # The document owns its file handle. A temporary copy outside the
            # corpus avoids a Python QIODevice lifetime crossing Qt render jobs.
            self.document.close()
            if self.source_file:
                self.source_file.remove()
                self.source_file.deleteLater()
            self.source_file = QTemporaryFile(self)
            if not self.source_file.open() or self.source_file.write(data) != len(data):
                raise OSError("Could not prepare the study document in the temporary directory")
            self.source_file.flush()
            self.source_file.close()
            self.document.load(self.source_file.fileName())
            self.message.setText(item.text(0))
        except (OSError, ValueError) as error:
            self.message.setText(str(error))

    def document_status(self, status):
        if status == QPdfDocument.Status.Ready:
            self.page.setRange(1, max(1, self.document.pageCount()))
            self.page.setValue(1)
            self.viewer.set_page(0)
        elif status == QPdfDocument.Status.Error:
            self.message.setText("Could not open this study document. Check the original source collection.")

    def print_document(self):
        if self.document.status() != QPdfDocument.Status.Ready:
            return
        printer = QPrinter(QPrinter.PrinterMode.HighResolution)
        printer.setResolution(300)
        if QPrintDialog(printer, self).exec() != QDialog.DialogCode.Accepted:
            return
        painter = QPainter()
        if not painter.begin(printer):
            self.message.setText("Could not start the print job.")
            return
        try:
            start = max(0, printer.fromPage() - 1) if printer.fromPage() else 0
            end = min(self.document.pageCount(), printer.toPage()) if printer.toPage() else self.document.pageCount()
            for page in range(start, end):
                if page != start:
                    printer.newPage()
                rect = printer.pageLayout().paintRectPixels(printer.resolution())
                points = self.document.pagePointSize(page)
                ratio = min(rect.width() / points.width(), rect.height() / points.height())
                image = self.document.render(page, QSize(int(points.width() * ratio), int(points.height() * ratio)))
                painter.drawImage(rect.x(), rect.y(), image)
        finally:
            painter.end()

    def done(self, result):
        if self.closed:
            return
        self.closed = True
        self.document.statusChanged.disconnect(self.document_status)
        self.document.close()
        if self.source_file:
            self.source_file.remove()
            self.source_file.deleteLater()
            self.source_file = None
        super().done(result)
