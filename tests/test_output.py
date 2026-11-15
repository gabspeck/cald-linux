"""Copy and print scopes in the real views (opt-in GUI tests)."""

import os
from pathlib import Path
import time

import pytest

pytestmark = pytest.mark.skipif(os.environ.get("CALD_RUN_GUI") != "1", reason="requires an environment supporting the Chromium sandbox")
ROOT = Path(__file__).resolve().parents[1] / "CALD3"
ATTRIBUTION = "Cambridge Advanced Learner's Dictionary - 3rd Edition © Cambridge University Press 2008"


def wait_until(app, predicate, timeout=15):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        app.processEvents()
        if predicate():
            return
        time.sleep(0.02)
    raise AssertionError("Timed out")


def run_js(app, view, script):
    values = []
    view.page().runJavaScript(script, values.append)
    wait_until(app, lambda: bool(values))
    return values[0]


@pytest.fixture
def window(index_path, tmp_path, monkeypatch, qt_app):
    from PySide6.QtCore import QCoreApplication, QEvent
    from cald_native.window import MainWindow
    for key in ("XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME"):
        monkeypatch.setenv(key, str(tmp_path / key.lower()))
    main = MainWindow(ROOT, index_path=index_path)
    main.show()
    wait_until(qt_app, lambda: main.ready)
    yield main
    main.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)


def lookup(app, window, query):
    window.search_box.setText(query)
    window.search()
    wait_until(app, lambda: window.current_location is not None and window.current_location.query == query)
    wait_until(app, lambda: window.view.url().path().lstrip("/") in window.view.content_page.allowed_documents
               and run_js(app, window.view, "document.documentElement.dataset.caldPlaced || ''") == "1")


def clipboard():
    from PySide6.QtWidgets import QApplication
    data = QApplication.clipboard().mimeData()
    return (data.text(), data.html()) if data is not None else ("", "")


def changed(app, before):
    wait_until(app, lambda: clipboard() != before)
    return clipboard()


def test_entry_selection_and_result_scopes(window, qt_app):
    app = qt_app
    lookup(app, window, "dictionary")
    before = clipboard()
    window.copy_entry_action.trigger()
    text, html = changed(app, before)
    assert "a book that contains" in text and text.endswith(ATTRIBUTION)
    for control in ("UK audio", "US audio", "Practise pronunciation", "SMART thesaurus"):
        assert control not in text, control
    assert "<footer" not in html and "cald-focus" not in html
    # A selection copies exactly the selected words.
    run_js(app, window.view, """(()=>{const d=document.querySelector('.source-def'); const t=d.firstChild;
        const r=document.createRange(); r.setStart(t,0); r.setEnd(t,6); const s=getSelection(); s.removeAllRanges(); s.addRange(r); return s.toString();})()""")
    selected = run_js(app, window.view, "getSelection().toString()")
    before = clipboard()
    window.copy_selection_action.trigger()
    text, _ = changed(app, before)
    assert text == selected + "\n\n" + ATTRIBUTION
    # Without a selection: the selected block only, not the whole entry.
    run_js(app, window.view, "getSelection().removeAllRanges(); true")
    before = clipboard()
    window.copy_selection_action.trigger()
    text, _ = changed(app, before)
    definition = run_js(app, window.view, "document.querySelector('.cald-focus .source-def').innerText")
    others = run_js(app, window.view, "[...document.querySelectorAll('.source-def')].filter(d => !d.closest('.cald-focus')).map(d => d.innerText)")
    assert definition in text and "Note" not in text.split()
    assert all(other not in text for other in others)
    # Search results: one line per result, in order, with the original colours.
    lookup(app, window, "run")
    before = clipboard()
    window.copy_results_action.trigger()
    text, html = changed(app, before)
    lines = text.split("\n\n" + ATTRIBUTION)[0].split("\n")
    assert lines == [result.text.strip() for result in window.results.values[:1000]]
    assert "color:#003088" in html


def test_print_preview_cancel_and_print(window, qt_app, tmp_path, monkeypatch):
    from PySide6.QtPrintSupport import QPrintPreviewDialog, QPrinter
    from PySide6.QtWidgets import QDialog
    app = qt_app
    lookup(app, window, "dictionary")
    location, history = window.current_location, list(window.history)
    window.store.create_list("Kept")
    monkeypatch.setattr(QPrintPreviewDialog, "exec", lambda self: QDialog.DialogCode.Rejected)
    window.print_results_action.trigger()
    wait_until(app, lambda: window.statusBar().currentMessage() == "Printing cancelled.")
    assert window.current_location is location and window.history == history
    assert [row["name"] for row in window.store.lists()] == ["Kept"]
    output = tmp_path / "entry.pdf"
    def accept(self):
        printer = QPrinter(QPrinter.PrinterMode.HighResolution)
        printer.setOutputFormat(QPrinter.OutputFormat.PdfFormat)
        printer.setOutputFileName(str(output))
        self.paintRequested.emit(printer)
        return QDialog.DialogCode.Accepted
    monkeypatch.setattr(QPrintPreviewDialog, "exec", accept)
    window.print_entry_action.trigger()
    wait_until(app, lambda: output.exists() and output.stat().st_size > 5000, timeout=30)
    assert window.current_location is location


def test_dialog_scopes_colour_key_and_result_colours(window, qt_app):
    from PySide6.QtCore import Qt
    from PySide6.QtWidgets import QInputDialog
    from cald_native.discovery import DiscoveryDialog
    from cald_native.library import ListsDialog
    from cald_native.resources_dialog import HtmlDialog
    app = qt_app
    # Result colours follow the colour key: idioms are red.
    lookup(app, window, "run")
    idiom = next(i for i, value in enumerate(window.results.values) if "arl7" in value.display)
    assert window.results.data(window.results.index(idiom, 0), Qt.ItemDataRole.ForegroundRole).name() == "#c00000"
    window.colour_key_action.trigger()
    key = window.findChild(HtmlDialog)
    wait_until(app, lambda: run_js(app, key.view, "document.querySelectorAll('table tr').length") == 4)
    # SMART: the selected result, and all results in full and list views.
    smart = DiscoveryDialog(window, code="KJA")
    wait_until(app, lambda: smart.model.rowCount() == 219)
    smart.results.setCurrentIndex(smart.model.index(0, 0))
    before = clipboard()
    smart.output("copy", "selection")
    text, _ = changed(app, before)
    assert smart.model.values[0].text.strip().split()[0] in text
    before = clipboard()
    smart.expanded.setChecked(False)
    smart.output("copy", "results")
    text, _ = changed(app, before)
    assert len(text.split("\n\n" + ATTRIBUTION)[0].split("\n")) == 219
    smart.close()
    # My lists: the selected entry or the whole list, under its name.
    lookup(app, window, "dictionary")
    lists = ListsDialog(window)
    from unittest import mock
    with mock.patch.object(QInputDialog, "getText", return_value=("Study", True)):
        lists.new_list()
    lists.add_current()
    before = clipboard()
    lists.output("copy", "all")
    text, _ = changed(app, before)
    assert text.startswith("Study\n") and "dictionary" in text.lower()
    lists.reject()
