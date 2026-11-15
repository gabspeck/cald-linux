"""Cross-feature scenario on the real corpus, which must stay byte-for-byte unchanged."""

import os
from pathlib import Path
import time

import pytest

pytestmark = pytest.mark.skipif(os.environ.get("CALD_RUN_GUI") != "1", reason="requires an environment supporting the Chromium sandbox")
ROOT = Path(__file__).resolve().parents[1] / "CALD3"


def wait_until(app, predicate, timeout=20):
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


def test_cross_feature_scenario_leaves_the_corpus_unchanged(index_path, tmp_path, monkeypatch, qt_app):
    from PySide6.QtCore import QCoreApplication, QEvent
    from PySide6.QtPdf import QPdfDocument
    from PySide6.QtWidgets import QInputDialog
    from cald_native.discovery import DiscoveryDialog
    from cald_native.exercises import ExercisesDialog
    from cald_native.library import ListsDialog, NotesDialog
    from cald_native.media import Audio
    from cald_native.paths import compare_manifest, manifest
    from cald_native.study import StudyDialog
    from cald_native.window import MainWindow
    for key in ("XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME"):
        monkeypatch.setenv(key, str(tmp_path / key.lower()))
    monkeypatch.setattr(Audio, "reference", lambda self, path: None)
    monkeypatch.setattr(QInputDialog, "getText", lambda *args, **kwargs: ("Scenario", True))
    app = qt_app
    before = manifest(ROOT)

    def start():
        window = MainWindow(ROOT, index_path=index_path)
        window.show()
        wait_until(app, lambda: window.ready)
        return window

    def shown(window, entry_id):
        def placed():
            if window.current_location is None or window.current_location.entry_id != entry_id:
                return False
            return (window.view.url().path().lstrip("/") in window.view.content_page.allowed_documents
                    and run_js(app, window.view, "document.documentElement.dataset.caldPlaced || ''") == "1")
        wait_until(app, placed)

    window = start()
    # A linked sense: the cross-reference opens the other entry at its sense.
    window.open_entry("000010061")
    shown(window, "000010061")
    run_js(app, window.view, "document.querySelector('a[href^=\"cald://entry/000674901\"]').click(); true")
    shown(window, "000674901")
    assert window.current_location.sense_id == "000674905"
    assert run_js(app, window.view, "document.getElementById('000674905').getBoundingClientRect().top < innerHeight")
    window.go_back()
    shown(window, "000010061")
    # Lists and notes on the linked entry.
    window.go_forward()
    shown(window, "000674901")
    lists = ListsDialog(window)
    lists.new_list()
    lists.add_current()
    lists.reject()
    note = NotesDialog(window, "000674901", "000674905")
    note.editor.setPlainText("Scenario note")
    note.save()
    # SMART from the entry, then one of its words.
    run_js(app, window.view, "document.querySelector('a[href^=\"cald://category/\"]').click(); true")
    wait_until(app, lambda: any(d.isVisible() for d in window.findChildren(DiscoveryDialog)))
    smart = next(d for d in window.findChildren(DiscoveryDialog) if d.isVisible())
    wait_until(app, lambda: smart.model.rowCount() > 0)
    word = smart.model.values[0]
    smart.open_result(smart.model.index(0, 0))
    shown(window, word.entry_id)
    smart.close()
    # Advanced search with a filter only.
    advanced = DiscoveryDialog(window, advanced=True)
    advanced.filters[2].setCurrentIndex(advanced.filters[2].findText("modal verbs"))
    advanced.search()
    wait_until(app, lambda: advanced.model.rowCount() > 0)
    modal = advanced.model.values[0]
    advanced.open_result(advanced.model.index(0, 0))
    shown(window, modal.entry_id)
    advanced.close()
    # A study page linked from an entry.
    window.open_entry("000011694")
    shown(window, "000011694")
    run_js(app, window.view, "document.querySelector('a[href*=\"cald://action/study\"]').click(); true")
    wait_until(app, lambda: any(d.isVisible() for d in window.findChildren(StudyDialog)))
    study = next(d for d in window.findChildren(StudyDialog) if d.isVisible())
    wait_until(app, lambda: study.document.status() == QPdfDocument.Status.Ready)
    assert study.message.text() == "Geographical names" and study.document.pageCount() > 1
    study.reject()
    # An exercise answered and checked.
    exercises = ExercisesDialog(window)
    exercises.show()
    exercises.open_exercise(0, page=0)
    wait_until(app, lambda: run_js(app, exercises.view, "document.documentElement.dataset.caldExercise || ''") == "ready")
    run_js(app, exercises.view, """(()=>{const s=document.querySelector('select'); s.selectedIndex=[...s.options].findIndex(o=>o.hasAttribute('correct'));
        s.dispatchEvent(new Event('change',{bubbles:true})); return true;})()""")
    exercises.check_button.click()
    wait_until(app, lambda: exercises.answer.text() == "1 answered, 1 correct, 0 wrong.")
    exercises.close()
    window.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)
    # After a restart the list and note are still there and open their entry.
    window = start()
    lists = ListsDialog(window)
    assert lists.lists.currentItem().text() == "Scenario" and lists.entries.count() == 1
    lists.open_entry(lists.entries.item(0))
    shown(window, "000674901")
    assert window.store.note("000674901", "000674905") == "Scenario note"
    lists.reject()
    window.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)
    # The original files were only read.
    assert compare_manifest(ROOT, before) == {"added": [], "missing": [], "changed": []}
