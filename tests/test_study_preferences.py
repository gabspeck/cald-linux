from pathlib import Path
import time

from PySide6.QtCore import QByteArray, QBuffer, QCoreApplication, QEvent, QIODevice, QSize, Qt
from PySide6.QtPdf import QPdfDocument
from PySide6.QtWidgets import QApplication, QMainWindow

from cald_native.catalogs import study_topics
from cald_native.corpus import Corpus
from cald_native.preferences import PreferencesDialog
from cald_native.storage import Store
from cald_native.study import StudyDialog


ROOT = Path(__file__).resolve().parents[1] / "CALD3"


def until(app, condition):
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        app.processEvents()
        if condition():
            return
        time.sleep(0.01)
    raise AssertionError("PDF state did not become ready")


def test_every_study_pdf_opens_and_renders(qt_app, tmp_path):
    app = qt_app
    corpus = Corpus(ROOT)
    document = QPdfDocument()
    count = 0
    for group in study_topics(ROOT):
        for title, path in group:
            pdf = tmp_path / path
            pdf.parent.mkdir(parents=True, exist_ok=True)
            pdf.write_bytes(corpus.read("study_pages", path))
            document.load(str(pdf))
            until(app, lambda: document.status() in {QPdfDocument.Status.Ready, QPdfDocument.Status.Error})
            assert document.status() == QPdfDocument.Status.Ready, title
            assert document.pageCount() >= 1
            assert not document.render(0, QSize(120, 160)).isNull(), title
            document.close()
            count += 1
    assert count == 32
    corpus.close()


def test_native_pdf_page_and_zoom_controls(qt_app):
    app = qt_app
    window = QMainWindow()
    window.root = ROOT
    window.corpus = Corpus(ROOT)
    dialog = StudyDialog(window, 0, 0)
    until(app, lambda: dialog.document.status() == QPdfDocument.Status.Ready)
    assert dialog.document.pageCount() > 1
    dialog.page.setValue(2)
    assert dialog.viewer.page_number == 1
    dialog.zoom.setValue(175)
    assert dialog.viewer.factor == 1.75
    assert not dialog.viewer.image.pixmap().isNull()
    # The document fills the window; the status line stays one line tall.
    dialog.resize(1000, 1250)
    dialog.show()
    until(app, lambda: dialog.isVisible())
    app.processEvents()
    assert dialog.viewer.height() > dialog.height() * .8
    assert dialog.message.height() < 3 * dialog.message.fontMetrics().height()
    dialog.reject()
    window.corpus.close()
    window.close()
    # Run the dialog's deleteLater before Python collects its parent window.
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)


def test_native_preferences_persist_every_source_visibility_option(tmp_path, qt_app):
    app = qt_app
    window = QMainWindow()
    window.store = Store(tmp_path / "user.sqlite", "source")
    class Page:
        script = ""
        def runJavaScript(self, script):
            self.script = script
    class View:
        factor = 0
        browser = Page()
        def setZoomFactor(self, factor):
            self.factor = factor
        def page(self):
            return self.browser
    window.view = View()
    dialog = PreferencesDialog(window)
    assert len(dialog.checks) == 8
    dialog.size.setCurrentText("Large")
    dialog.sound.setCurrentText("US")
    for control in dialog.checks.values():
        control.setChecked(False)
    dialog.save()
    assert window.view.factor == 1.25
    assert "display:none!important" in window.view.browser.script
    window.store.close()
    reopened = Store(tmp_path / "user.sqlite", "source")
    for key in ["phonetics", "us_speakers", "uk_speakers", "microphones", "grammar", "irregular", "smart", "other"]:
        assert reopened.get("display_" + key) is False
    assert reopened.get("autoplay") == "US"
    assert reopened.get("text_size") == "Large"
    reopened.close()
    window.close()


def test_study_topic_from_entry_link_print_and_cancel(qt_app, tmp_path, monkeypatch):
    from PySide6.QtCore import QCoreApplication, QEvent
    from PySide6.QtPrintSupport import QPrintDialog, QPrinter
    from PySide6.QtWidgets import QDialog
    import cald_native.study as study
    app = qt_app
    window = QMainWindow()
    window.root = ROOT
    window.corpus = Corpus(ROOT)
    # An entry's openStudyPage('1', '1') opens "Geographical names".
    dialog = StudyDialog(window, 1, 1)
    until(app, lambda: dialog.document.status() == QPdfDocument.Status.Ready)
    assert dialog.message.text() == "Geographical names"
    pages = dialog.document.pageCount()
    assert pages > 3 and dialog.page.maximum() == pages
    # Next/Previous buttons move through the pages.
    buttons = {button.text(): button for button in dialog.findChildren(study.QPushButton)}
    buttons["Next page"].click()
    buttons["Next page"].click()
    buttons["Previous page"].click()
    assert dialog.viewer.page_number == 1
    # Printing writes every page; cancelling the print dialog prints nothing.
    output = tmp_path / "printed.pdf"
    class FilePrinter(QPrinter):
        def __init__(self, *args):
            super().__init__(*args)
            self.setOutputFormat(QPrinter.OutputFormat.PdfFormat)
            self.setOutputFileName(str(output))
    monkeypatch.setattr(study, "QPrinter", FilePrinter)
    monkeypatch.setattr(QPrintDialog, "exec", lambda self: QDialog.DialogCode.Rejected)
    dialog.print_document()
    assert not output.exists()
    monkeypatch.setattr(QPrintDialog, "exec", lambda self: QDialog.DialogCode.Accepted)
    dialog.print_document()
    printed = QPdfDocument()
    printed.load(str(output))
    until(app, lambda: printed.status() == QPdfDocument.Status.Ready)
    assert printed.pageCount() == pages
    printed.close()
    dialog.reject()
    window.corpus.close()
    window.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)
