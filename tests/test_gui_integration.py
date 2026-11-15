"""Opt-in real WebEngine acceptance; requires Chromium's normal sandbox support."""

import json
import os
import time

import pytest

pytestmark = pytest.mark.skipif(os.environ.get("CALD_RUN_GUI") != "1", reason="requires an environment supporting the Chromium sandbox")


def wait_until(app, predicate, timeout=15):
    from PySide6.QtTest import QTest
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        app.processEvents()
        if predicate():
            return
        # QTest.qWait can retain the Python GIL on this Qt build. Release it so
        # corpus/search workers run while Qt events are pumped, as app.exec does.
        time.sleep(0.02)
    raise AssertionError("Timed out waiting for native application state")


def text_of(app, view):
    received = []
    view.page().toPlainText(received.append)
    wait_until(app, lambda: bool(received))
    return received[0]


def test_native_keyboard_lookup_back_forward_and_personal_dialogs(index_path, tmp_path, monkeypatch, qt_app):
    from pathlib import Path
    from cald_native.webview import register_scheme
    register_scheme()
    from PySide6.QtWidgets import QApplication, QInputDialog, QMessageBox
    from PySide6.QtCore import Qt, QTimer
    from PySide6.QtTest import QTest
    from cald_native.library import ListsDialog, NotesDialog
    from cald_native.window import MainWindow
    for key in ("XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME"):
        monkeypatch.setenv(key, str(tmp_path / key.lower()))
    app = qt_app
    root = Path(__file__).resolve().parents[1] / "CALD3"
    window = MainWindow(root, index_path=index_path)
    window.show()
    ticks = []
    timer = QTimer()
    timer.setInterval(20)
    timer.timeout.connect(lambda: ticks.append(True))
    timer.start()
    try:
        wait_until(app, lambda: window.ready)
    except AssertionError as error:
        raise AssertionError(window.statusBar().currentMessage()) from error
    assert len(ticks) > 2, "cache preparation must not block native event handling"
    window.search_box.setFocus()
    QTest.keyClicks(window.search_box, "dictionary")
    QTest.keyClick(window.search_box, Qt.Key.Key_Return)
    wait_until(app, lambda: window.current_location is not None)
    wait_until(app, lambda: "a book that contains" in text_of(app, window.view))
    dictionary_id = window.current_location.entry_id
    assert "UK audio" in text_of(app, window.view)
    assert "US audio" in text_of(app, window.view)
    # Position and activate a word with the keyboard, retaining both homographs.
    window.search_box.setText("abominable snowman")
    window.position_headword()
    wait_until(app, lambda: window.word_view.currentIndex().isValid() and window.words.values[window.word_view.currentIndex().row()][1] == "abominable snowman")
    window.word_view.setFocus()
    QTest.keyClick(window.word_view, Qt.Key.Key_Return)
    wait_until(app, lambda: window.current_location.entry_id != dictionary_id)
    assert window.back_action.isEnabled()
    window.go_back()
    wait_until(app, lambda: window.current_location.entry_id == dictionary_id)
    assert window.search_box.text() == "dictionary"
    assert window.forward_action.isEnabled()
    window.go_forward()
    wait_until(app, lambda: window.current_location.entry_id != dictionary_id)
    snowman_id = window.current_location.entry_id
    # A headword that cannot be typed as a query still opens from the word list.
    window.search_box.setText("aide-mémoire")
    window.position_headword()
    wait_until(app, lambda: window.word_view.currentIndex().isValid() and window.words.values[window.word_view.currentIndex().row()][1] == "aide-mémoire")
    window.word_view.setFocus()
    QTest.keyClick(window.word_view, Qt.Key.Key_Return)
    wait_until(app, lambda: window.current_location.entry_id != snowman_id)
    wait_until(app, lambda: "mémoire" in text_of(app, window.view))
    window.go_back()
    wait_until(app, lambda: window.current_location.entry_id == snowman_id)
    notes = NotesDialog(window, dictionary_id)
    notes.editor.setPlainText("Keep this personal note")
    notes.save()
    assert window.store.note(dictionary_id) == "Keep this personal note"
    reopened = NotesDialog(window, dictionary_id)
    assert reopened.editor.toPlainText() == "Keep this personal note"
    monkeypatch.setattr(QMessageBox, "question", lambda *args: QMessageBox.StandardButton.No)
    reopened.delete_all()
    assert window.store.note(dictionary_id) == "Keep this personal note"
    lists = ListsDialog(window)
    monkeypatch.setattr(QInputDialog, "getText", lambda *args, **kwargs: ("Study", True))
    lists.new_list()
    lists.add_current()
    assert lists.entries.count() == 1
    monkeypatch.setattr(QInputDialog, "getText", lambda *args, **kwargs: ("Revised", True))
    lists.rename()
    assert lists.lists.currentItem().text() == "Revised"
    lists.entries.setCurrentRow(0)
    lists.remove()
    assert lists.entries.count() == 0
    # Deleting a list asks first: No keeps it, Yes deletes it.
    monkeypatch.setattr(QMessageBox, "question", lambda *args: QMessageBox.StandardButton.No)
    lists.delete()
    assert [row["name"] for row in window.store.lists()] == ["Revised"]
    monkeypatch.setattr(QMessageBox, "question", lambda *args: QMessageBox.StandardButton.Yes)
    lists.delete()
    assert window.store.lists() == []
    # Delete this note removes only that note.
    NotesDialog(window, dictionary_id).delete()
    assert not window.store.note(dictionary_id)
    # Native appearance changes must reach the embedded reading view.
    from cald_native.preferences import PreferencesDialog
    prefs = PreferencesDialog(window)
    prefs.size.setCurrentText("Large")
    prefs.theme.setCurrentText("Dark")
    prefs.checks["phonetics"].setChecked(False)
    prefs.save()
    assert window.view.zoomFactor() == 1.25
    values = []
    window.view.page().runJavaScript("getComputedStyle(document.querySelector('.source-pron')).display", values.append)
    wait_until(app, lambda: bool(values))
    assert values[0] == "none"
    before = window.search_box.text()
    main_width = window.width()
    window.switch_mode("quick")
    assert window.tabs.isVisible() and not window.menuBar().isVisible()
    assert window.search_box.text() == before
    window.switch_mode("super")
    assert window.tabs.isVisible()
    window.switch_mode("main")
    assert window.width() == main_width
    assert window.search_box.text() == before
    # Clipboard lookup is explicit and routes through the same lookup service.
    QApplication.clipboard().setText("dictionary")
    window.clipboard_lookup()
    wait_until(app, lambda: window.current_location.entry_id == dictionary_id)
    QApplication.clipboard().setText("")
    window.clipboard_lookup()
    assert "no text" in window.statusBar().currentMessage()
    timer.stop()
    window.close()
    app.processEvents()


def run_js(app, view, script):
    values = []
    view.page().runJavaScript(script, values.append)
    wait_until(app, lambda: bool(values))
    return values[0]


def test_nested_lookup_restores_query_entry_scroll_and_focus(index_path, tmp_path, monkeypatch, qt_app):
    from pathlib import Path
    from PySide6.QtCore import QCoreApplication, QEvent
    from cald_native.resources_dialog import ResourceDialog
    from cald_native.window import MainWindow
    for key in ("XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME"):
        monkeypatch.setenv(key, str(tmp_path / key.lower()))
    app = qt_app
    window = MainWindow(Path(__file__).resolve().parents[1] / "CALD3", index_path=index_path)
    window.resize(900, 600)
    window.show()
    wait_until(app, lambda: window.ready)

    def lookup(text):
        window.search_box.setText(text)
        window.search()

    def loaded(entry_id):
        wait_until(app, lambda: window.current_location is not None and window.current_location.entry_id == entry_id)
        def placed():
            # The previous document also carries the marker; require the new one.
            current = window.view.url().path().lstrip("/") in window.view.content_page.allowed_documents
            return current and run_js(app, window.view, "document.documentElement.dataset.caldPlaced || ''") == "1"
        wait_until(app, placed)

    # A search result focuses its source block, like selectDictItemResult.
    lookup("bumptiousness")
    wait_until(app, lambda: window.current_location is not None and window.current_location.sense_id == "000094793")
    loaded(window.current_location.entry_id)
    wait_until(app, lambda: run_js(app, window.view, "!!document.querySelector('.cald-focus')"))
    assert run_js(app, window.view, "document.getElementById('000094782').classList.contains('cald-focus')")
    assert run_js(app, window.view, "document.getElementById('000094793').classList.contains('cald-context')")

    lookup("run")
    wait_until(app, lambda: window.current_location.query == "run")
    run_id = window.current_location.entry_id
    loaded(run_id)
    wait_until(app, lambda: float(run_js(app, window.view, "window.scrollTo(0, 1400); window.scrollY")) > 1000)
    scrolled = float(run_js(app, window.view, "window.scrollY"))

    # Double-clicking selected entry text runs a nested lookup.
    run_js(app, window.view, """(function(){const node=[...document.querySelectorAll('.source-def')].map(d=>d.firstChild).find(n=>n&&n.nodeType===3&&/\\bmove\\b/.test(n.data));
        const r=document.createRange();const i=node.data.search(/\\bmove\\b/);r.setStart(node,i);r.setEnd(node,i+4);
        const s=window.getSelection();s.removeAllRanges();s.addRange(r);
        document.dispatchEvent(new MouseEvent('dblclick',{bubbles:true}));return s.toString();})()""")
    wait_until(app, lambda: window.current_location.entry_id != run_id and window.current_location.query == "move")
    assert window.search_box.text() == "move"

    window.go_back()
    loaded(run_id)
    assert window.search_box.text() == "run"
    wait_until(app, lambda: abs(float(run_js(app, window.view, "window.scrollY")) - scrolled) < 40)
    wait_until(app, lambda: window.results_query == "run")
    current = window.results.values[window.result_view.currentIndex().row()]
    assert current.entry_id == run_id

    # Choosing an earlier history item restores that entry and query.
    window.populate_history()
    item = next(action for action in window.history_menu.actions() if action.text() == "bumptiousness")
    item.trigger()
    wait_until(app, lambda: window.current_location.entry_id == window.history[0].entry_id)
    assert window.search_box.text() == "bumptiousness"
    window.go_forward()
    loaded(run_id)

    # The explicit native action looks up the current selection.
    run_js(app, window.view, "const s=window.getSelection();s.removeAllRanges();const r=document.createRange();r.selectNodeContents(document.querySelector('.source-head .source-hw'));s.addRange(r);s.toString()")
    wait_until(app, lambda: window.view.selectedText().strip() == "run")
    window.selection_lookup()
    wait_until(app, lambda: window.history_position == len(window.history) - 1 and window.current_location.query == "run")

    # A supplementary view routes entry links and lookups through the main history.
    before = window.current_location.entry_id
    dialog = ResourceDialog(window, "extra/wordbuild", "WB000001.HTM", "Word building")
    dialog.show()
    wait_until(app, lambda: "disability" in text_of(app, dialog.view))
    dialog.navigate("cald://source/3001715")
    wait_until(app, lambda: window.current_location.entry_id != before)
    assert "ability" in text_of(app, window.view)
    window.go_back()
    loaded(before)
    # Double-clicking a word in the content window looks it up in the main window.
    run_js(app, dialog.view, """(function(){const w=document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
        let node; while((node=w.nextNode()) && !/\\bdisability\\b/.test(node.data));
        const r=document.createRange();const i=node.data.search(/\\bdisability\\b/);r.setStart(node,i);r.setEnd(node,i+10);
        const s=window.getSelection();s.removeAllRanges();s.addRange(r);
        document.dispatchEvent(new MouseEvent('dblclick',{bubbles:true}));return s.toString();})()""")
    wait_until(app, lambda: window.current_location.query == "disability")
    dialog.close()
    window.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)


def test_main_shell_keyboard_focus_names_scaling_and_appearance(index_path, tmp_path, monkeypatch, qt_app):
    from pathlib import Path
    from PySide6.QtCore import QCoreApplication, QEvent, Qt
    from PySide6.QtGui import QAction
    from PySide6.QtTest import QTest
    from PySide6.QtWidgets import QAbstractButton, QApplication, QWidget
    from cald_native.window import MainWindow
    for key in ("XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME"):
        monkeypatch.setenv(key, str(tmp_path / key.lower()))
    app = qt_app
    window = MainWindow(Path(__file__).resolve().parents[1] / "CALD3", index_path=index_path)
    window.show()
    window.activateWindow()
    wait_until(app, lambda: window.ready)

    # Every keyboard-focusable native control has an accessible name or label.
    unnamed = [w for w in window.findChildren(QWidget) if w.isVisible() and w.focusPolicy() & Qt.FocusPolicy.TabFocus
               and not w.accessibleName() and not (isinstance(w, QAbstractButton) and w.text())
               and not window.view.isAncestorOf(w)]
    assert not unnamed, [type(w).__name__ for w in unnamed]
    # Every toolbar command is reachable from the menu bar.
    menu_actions = set()
    def collect(menu):
        for item in menu.actions():
            menu_actions.add(item)
            if item.menu():
                collect(item.menu())
    for top in window.menuBar().actions():
        collect(top.menu())
    for item in (window.back_action, window.forward_action, window.find_action, window.cancel_action,
                 window.lists_action, window.note_action, window.preferences_action, window.thesaurus_action,
                 window.advanced_action, window.pictures_action, window.study_action, window.quick_action,
                 window.super_action, window.clipboard_action, window.selection_action):
        assert item in menu_actions, item.text()
        assert item.text().replace("&", "").strip()

    # Keyboard-only lookup: focus search, type, Enter, then move between panes.
    QTest.keyClick(window, Qt.Key.Key_F, Qt.KeyboardModifier.ControlModifier)
    wait_until(app, lambda: QApplication.focusWidget() is window.search_box)
    QTest.keyClicks(window.search_box, "dictionary")
    QTest.keyClick(window.search_box, Qt.Key.Key_Return)
    wait_until(app, lambda: window.current_location is not None)
    wait_until(app, lambda: "a book that contains" in text_of(app, window.view))
    # Typing schedules alphabetical positioning; Enter must not lose the results.
    for _ in range(30):
        app.processEvents(); time.sleep(0.01)
    assert window.tabs.currentWidget() is window.result_view
    QTest.keyClick(window.search_box, Qt.Key.Key_F6)
    wait_until(app, lambda: QApplication.focusWidget() is window.result_view)
    QTest.keyClick(window.result_view, Qt.Key.Key_F6)
    wait_until(app, lambda: QApplication.focusWidget() is not None and window.view.isAncestorOf(QApplication.focusWidget())
               or QApplication.focusWidget() is window.view)
    # Tab moves into the entry's links: the content is keyboard reachable.
    QTest.keyClick(QApplication.focusWidget(), Qt.Key.Key_Tab)
    wait_until(app, lambda: run_js(app, window.view, "document.activeElement && document.activeElement.tagName") == "A")
    # F6 leaves the web content again (no focus trap), back to the search box.
    QTest.keyClick(QApplication.focusWidget(), Qt.Key.Key_F6)
    wait_until(app, lambda: QApplication.focusWidget() is window.search_box)
    QTest.keyClick(window.search_box, Qt.Key.Key_F6, Qt.KeyboardModifier.ShiftModifier)
    wait_until(app, lambda: QApplication.focusWidget() is not None and window.view.isAncestorOf(QApplication.focusWidget())
               or QApplication.focusWidget() is window.view)

    # Text scaling applies to the entry and the native lists, and is persisted.
    base = window.result_view.font().pointSizeF()
    window.larger_action.trigger()
    assert window.store.get("text_size") == "Large"
    assert window.view.zoomFactor() == 1.25
    assert window.result_view.font().pointSizeF() > base
    window.smaller_action.trigger()
    window.smaller_action.trigger()
    assert window.store.get("text_size") == "Small" and window.view.zoomFactor() == 0.9
    window.normal_action.trigger()
    assert window.store.get("text_size") == "Medium" and window.view.zoomFactor() == 1.0

    # Light and dark appearance reach both native controls and the entry page.
    from cald_native.preferences import apply_preferences
    background = "getComputedStyle(document.documentElement).backgroundColor"
    window.store.set("theme", "Dark")
    apply_preferences(window)
    from PySide6.QtGui import QPalette
    app.processEvents()
    assert window.search_box.palette().color(QPalette.ColorRole.Base).lightness() < 80
    wait_until(app, lambda: run_js(app, window.view, background) == "rgb(25, 35, 39)")
    window.store.set("theme", "Light")
    apply_preferences(window)
    app.processEvents()
    assert window.search_box.palette().color(QPalette.ColorRole.Base).lightness() > 200
    wait_until(app, lambda: run_js(app, window.view, background) == "rgb(255, 254, 251)")
    system = QApplication.palette()
    window.store.set("theme", "System")
    apply_preferences(window)
    assert QApplication.palette() != system  # the original platform palette is back

    # At the minimum size the menu bar still offers every command.
    window.resize(window.minimumSize())
    app.processEvents()
    assert window.menuBar().isVisible() and window.view.isVisible() and window.search_box.isVisible()
    window.switch_mode("quick")
    assert not window.menuBar().isVisible()
    window.switch_mode("main")
    assert window.menuBar().isVisible()
    window.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)


def test_preferences_history_and_lists_survive_restart(index_path, tmp_path, monkeypatch, qt_app):
    from pathlib import Path
    from PySide6.QtCore import QCoreApplication, QEvent
    from PySide6.QtWidgets import QInputDialog
    from cald_native.library import ListsDialog
    from cald_native.media import Audio
    from cald_native.preferences import PreferencesDialog, apply_preferences
    from cald_native.resources_dialog import ResourceDialog
    from cald_native.window import MainWindow
    for key in ("XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME"):
        monkeypatch.setenv(key, str(tmp_path / key.lower()))
    played = []
    monkeypatch.setattr(Audio, "reference", lambda self, path: played.append(path))
    app = qt_app
    root = Path(__file__).resolve().parents[1] / "CALD3"

    def start():
        window = MainWindow(root, index_path=index_path)
        window.show()
        wait_until(app, lambda: window.ready)
        return window

    def opened(window, entry_id=None):
        def placed():
            if window.current_location is None or (entry_id and window.current_location.entry_id != entry_id):
                return False
            current = window.view.url().path().lstrip("/") in window.view.content_page.allowed_documents
            return current and run_js(app, window.view, "document.documentElement.dataset.caldPlaced || ''") == "1"
        wait_until(app, placed)

    def hidden(window, selector):
        script = f"[...document.querySelectorAll('{selector}')].every(e => getComputedStyle(e).display === 'none')"
        script = f"document.querySelectorAll('{selector}').length > 0 && " + script
        wait_until(app, lambda: run_js(app, window.view, script) is True)

    first = start()
    dialog = PreferencesDialog(first)
    dialog.size.setCurrentText("Large")
    dialog.sound.setCurrentText("US")
    for control in dialog.checks.values():
        control.setChecked(False)
    dialog.save()
    first.search_box.setText("abandon")
    first.search()
    opened(first)
    abandon = first.current_location.entry_id
    lists = ListsDialog(first)
    monkeypatch.setattr(QInputDialog, "getText", lambda *args, **kwargs: ("Study", True))
    lists.new_list()
    lists.add_current()
    lists.reject()
    first.search_box.setText("dictionary")
    first.search()
    wait_until(app, lambda: first.current_location.entry_id != abandon)
    opened(first)
    dictionary = first.current_location.entry_id
    us_paths = [path for variant, path in first.references if variant == "US"]
    assert us_paths and played[-1] == us_paths[0]
    first.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)

    played.clear()
    second = start()
    # Last query, history position and the restored entry come back.
    assert second.search_box.text() == "dictionary"
    assert [location.entry_id for location in second.history] == [abandon, dictionary]
    opened(second, dictionary)
    wait_until(app, lambda: second.words.values[second.word_view.currentIndex().row()][1].startswith("dictionary")
               if second.word_view.currentIndex().isValid() else False)
    wait_until(app, lambda: second.results_query == "dictionary")
    assert second.tabs.currentWidget() is second.result_view
    # Display preferences apply to entries opened from history...
    assert second.view.zoomFactor() == 1.25
    hidden(second, ".source-pron")
    hidden(second, ".source-gram")
    assert played and played[-1] == next(path for variant, path in second.references if variant == "US")
    second.go_back()
    opened(second, abandon)
    hidden(second, ".source-pron")
    # ...from lists (the chosen list is remembered)...
    lists = ListsDialog(second)
    assert lists.lists.currentItem().text() == "Study"
    second.go_forward()
    opened(second, dictionary)
    lists.open_entry(lists.entries.item(0))
    opened(second, abandon)
    hidden(second, ".source-pron")
    lists.reject()
    # ...from a new search...
    second.search_box.setText("book")
    second.search()
    wait_until(app, lambda: second.current_location.query == "book")
    opened(second)
    hidden(second, ".source-pron")
    # Every original display option hides its elements ("go" has all of them).
    from cald_native.preferences import VISIBILITY
    second.search_box.setText("go")
    second.search()
    wait_until(app, lambda: second.current_location.query == "go")
    opened(second)
    for key, (label, selectors) in VISIBILITY.items():
        hidden(second, selectors)
    # ...and in supplementary content windows.
    supplement = ResourceDialog(second, "extra/vending", "V0000001.HTM", "Verb endings")
    supplement.show()
    wait_until(app, lambda: "abandoning" in text_of(app, supplement.view))
    wait_until(app, lambda: supplement.view.zoomFactor() == 1.25)
    supplement.close()
    second.store.set("theme", "System")
    apply_preferences(second)
    second.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)


def test_picture_dictionary_hotspot_opens_sense_and_picture_stays(index_path, tmp_path, monkeypatch, qt_app):
    from pathlib import Path
    from PySide6.QtCore import QCoreApplication, QEvent, Qt
    from cald_native.resources_dialog import PicturesDialog
    from cald_native.window import MainWindow
    for key in ("XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME"):
        monkeypatch.setenv(key, str(tmp_path / key.lower()))
    app = qt_app
    window = MainWindow(Path(__file__).resolve().parents[1] / "CALD3", index_path=index_path)
    window.show()
    wait_until(app, lambda: window.ready)
    # Opened from an entry's picture link: TOC row 239 (foot), area 680.
    dialog = PicturesDialog(window, 239, "680")
    dialog.show()
    wait_until(app, lambda: "Achilles tendon" in text_of(app, dialog.view))
    assert dialog.topics.currentIndex().data() == "foot"
    assert run_js(app, dialog.view, "document.querySelectorAll('.selected-area polygon').length") == 1
    # Eight labelled areas plus the whole-image target (the foot itself).
    assert run_js(app, dialog.view, "document.querySelectorAll('map area[href]').length") == 8
    assert run_js(app, dialog.view, "document.querySelectorAll('a > img').length") == 1
    # A real click inside the hotspot opens Picture Look Up beside the picture
    # (picture.js areaClick); the main window stays where it was.
    from PySide6.QtCore import QPoint
    from PySide6.QtTest import QTest
    before = window.current_location
    point = run_js(app, dialog.view, """(()=>{const a=document.querySelector('area[href*="000005490"]'); const img=document.querySelector('img[usemap]');
        const c=a.coords.split(',').map(Number); let x=0,y=0; for(let i=0;i<c.length;i+=2){x+=c[i];y+=c[i+1];}
        const r=img.getBoundingClientRect(), n=c.length/2;
        return JSON.stringify([r.x+x/n*r.width/img.naturalWidth, r.y+y/n*r.height/img.naturalHeight]);})()""")
    x, y = json.loads(point)
    assert "area" in run_js(app, dialog.view, f"document.elementFromPoint({x},{y}).tagName.toLowerCase()")
    QTest.mouseClick(dialog.view.focusProxy(), Qt.MouseButton.LeftButton, Qt.KeyboardModifier.NoModifier, QPoint(int(x), int(y)))
    wait_until(app, lambda: dialog.lookup is not None and dialog.lookup.isVisible())
    wait_until(app, lambda: "Achilles tendon" in text_of(app, dialog.lookup.view) and "Show" in dialog.lookup.show_button.text())
    assert (dialog.lookup.entry_id, dialog.lookup.sense_id) == ("000005483", "000005490")
    assert window.current_location is before and dialog.isVisible()
    # Show in main dictionary opens that meaning there.
    dialog.lookup.show_button.click()
    wait_until(app, lambda: window.current_location is not None and window.current_location.sense_id == "000005490")
    assert window.current_location.entry_id == "000005483"
    # The named word list reuses the same window.
    lookup_window = dialog.lookup
    link = json.loads(run_js(app, dialog.view, """JSON.stringify((()=>{const a=[...document.querySelectorAll('ul a')].find(a => a.textContent === 'big toe');
        a.scrollIntoView(); const r=a.getBoundingClientRect(); return [r.x+r.width/2, r.y+r.height/2];})())"""))
    QTest.mouseClick(dialog.view.focusProxy(), Qt.MouseButton.LeftButton, Qt.KeyboardModifier.NoModifier, QPoint(int(link[0]), int(link[1])))
    wait_until(app, lambda: "the largest toe on your foot" in text_of(app, dialog.lookup.view))
    assert dialog.lookup is lookup_window and window.current_location.sense_id == "000005490"
    # Category list, filter and back/forward within the picture window.
    dialog.search.setText("planes")
    rows = [dialog.proxy.index(i, 0).data() for i in range(dialog.proxy.rowCount())]
    assert rows == ["planes"]
    assert dialog.proxy.index(0, 0).data(Qt.ItemDataRole.DecorationRole) is not None
    dialog.topics.setCurrentIndex(dialog.proxy.index(0, 0))
    wait_until(app, lambda: "helicopter" in text_of(app, dialog.view))
    dialog.go_back()
    wait_until(app, lambda: "Achilles tendon" in text_of(app, dialog.view))
    dialog.close()
    window.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)


def test_autoplay_rapid_navigation_and_block_selection(index_path, tmp_path, monkeypatch, qt_app):
    from pathlib import Path
    from PySide6.QtCore import QCoreApplication, QEvent
    from cald_native.media import Audio
    from cald_native.window import MainWindow
    for key in ("XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME"):
        monkeypatch.setenv(key, str(tmp_path / key.lower()))
    played = []
    monkeypatch.setattr(Audio, "reference", lambda self, path: played.append(path))
    app = qt_app
    window = MainWindow(Path(__file__).resolve().parents[1] / "CALD3", index_path=index_path)
    window.show()
    wait_until(app, lambda: window.ready)
    window.store.set("autoplay", "US")

    def settled(entry_id):
        def placed():
            if window.current_location is None or window.current_location.entry_id != entry_id:
                return False
            current = window.view.url().path().lstrip("/") in window.view.content_page.allowed_documents
            return current and run_js(app, window.view, "document.documentElement.dataset.caldPlaced || ''") == "1"
        wait_until(app, placed)
        for _ in range(20):
            app.processEvents()
            time.sleep(0.01)

    # Rapid navigation: only the entry that ends up displayed plays.
    for entry_id in ("000000000", "000000058", "000000360", "000000900", "000000715"):
        window.open_entry(entry_id)
    settled("000000715")
    assert played == ["ab/abdu/abduc/abduct.mp3"]
    # Clicking a block selects it and plays its own recording.
    window.open_entry("000000360")
    settled("000000360")
    assert played[-1] == "ab/aban/aband/abandon.mp3"
    run_js(app, window.view, "document.querySelector('[id=\"000000407\"] .source-runon_b, [id=\"000000407\"] div').click(); true")
    wait_until(app, lambda: window.current_location.sense_id == "000000407")
    assert played[-1] == "ab/aban/aband/abandonment.mp3"
    assert run_js(app, window.view, "document.getElementById('000000407').classList.contains('cald-focus')")
    # Clicking a link inside a block does not change the selection.
    count = len(played)
    run_js(app, window.view, "document.querySelector('[id=\"000000364\"] summary').click(); true")
    for _ in range(30):
        app.processEvents()
        time.sleep(0.01)
    assert window.current_location.sense_id == "000000407" and len(played) == count
    window.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)


def test_help_contents_links_search_and_routes(index_path, tmp_path, monkeypatch, qt_app):
    from pathlib import Path
    from PySide6.QtCore import QCoreApplication, QEvent, Qt
    from cald_native.help import ROUTES, TOPICS, HelpWindow, contents
    from cald_native.window import MainWindow
    for key in ("XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME"):
        monkeypatch.setenv(key, str(tmp_path / key.lower()))
    app = qt_app
    window = MainWindow(Path(__file__).resolve().parents[1] / "CALD3", index_path=index_path)
    window.show()
    wait_until(app, lambda: window.ready)
    help_window = window.help()
    assert help_window.tree.currentItem().data(0, Qt.ItemDataRole.UserRole) == ROUTES["main"]

    def shown(fragment):
        wait_until(app, lambda: fragment in text_of(app, help_window.view))

    # Every topic of the original contents and every native page opens offline.
    def urls(nodes):
        for name, url, children in nodes:
            if url:
                yield url
            yield from urls(children)
    topics = list(urls(contents(window.corpus)))
    assert len(topics) == 63
    for key in [*topics, *("native:" + name for name in TOPICS)]:
        help_window.show_topic(key)
        wait_until(app, lambda: len(text_of(app, help_window.view).strip()) > 80)
    # Links between topics stay in the help window, with Back and Forward.
    help_window.show_topic("native:linux")
    shown("Choosing your dictionary files")
    run_js(app, help_window.view, "document.querySelector('a[href*=\"topic=keyboard\"]').click(); true")
    shown("Ctrl+Shift+V")
    help_window.show_topic("native:pronunciation")
    shown("If the microphone does not work")
    run_js(app, help_window.view, "document.querySelector('a[href*=\"pronunciation_symbols\"]').click(); true")
    wait_until(app, lambda: run_js(app, help_window.view, "(() => { const i = document.querySelector('img[src*=\"pronunciation_symbols.gif\"]'); return i ? i.naturalWidth : 0; })()") == 500)
    help_window.step(-1)
    shown("If the microphone does not work")
    help_window.step(1)
    wait_until(app, lambda: run_js(app, help_window.view, "!!document.querySelector('img[src*=\"pronunciation_symbols.gif\"]')"))
    # Finding a topic searches titles and text.
    help_window.filter.setText("wild cards")
    visible = [item.text(0) for item in help_window.items.values() if not item.isHidden()]
    assert "Using wild cards to find a word" in visible and "Welcome" not in visible
    help_window.filter.clear()
    # Each window's help route names an existing topic; F1 follows the mode.
    for route in ROUTES.values():
        assert route in help_window.items, route
    window.switch_mode("quick")
    window.help_action.trigger()
    assert help_window.tree.currentItem().data(0, Qt.ItemDataRole.UserRole) == ROUTES["quick"]
    window.switch_mode("main")
    window.action("help", {"topic": "pronunciation"})
    shown("If the microphone does not work")
    assert len(window.findChildren(HelpWindow)) == 1
    window.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)


def test_quickfind_and_superwrite_modes(index_path, tmp_path, monkeypatch, qt_app):
    from pathlib import Path
    from PySide6.QtCore import QCoreApplication, QEvent, Qt
    from cald_native.window import MainWindow
    for key in ("XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME"):
        monkeypatch.setenv(key, str(tmp_path / key.lower()))
    app = qt_app
    window = MainWindow(Path(__file__).resolve().parents[1] / "CALD3", index_path=index_path)
    window.show()
    wait_until(app, lambda: window.ready)
    window.search_box.setText("abandon")
    window.search()
    wait_until(app, lambda: window.current_location is not None)
    wait_until(app, lambda: "abandon" in text_of(app, window.view))
    main_size = window.size()

    def shown(selector):
        return run_js(app, window.view, f"[...document.querySelectorAll('{selector}')].some(e => getComputedStyle(e).display !== 'none')")

    # QUICKfind: same query, compact stacked layout, on top, plain entries.
    window.switch_mode("quick")
    assert window.search_box.text() == "abandon" and window.windowTitle().startswith("QUICKfind")
    assert window.tabs.isVisible() and window.splitter.orientation() == Qt.Orientation.Vertical
    assert window.windowFlags() & Qt.WindowType.WindowStaysOnTopHint
    assert not window.menuBar().isVisible() and not window.lists_action.isVisible() and window.main_mode_action.isVisible()
    assert (window.width(), window.height()) == (328, 419)
    wait_until(app, lambda: run_js(app, window.view, "document.documentElement.dataset.mode") == "quick")
    assert not shown(".source-extraexamps") and not shown(".source-verb-endings") and not shown(".source-prons, .source-pron")
    window.resize(350, 450)
    # Lookups in the compact mode use the same services.
    window.search_box.setText("dictionary")
    window.search()
    wait_until(app, lambda: window.current_location.query == "dictionary")
    wait_until(app, lambda: "a book that contains" in text_of(app, window.view))
    # SUPERwrite keeps the writing references but not pronunciation or SMART.
    window.switch_mode("super")
    assert window.search_box.text() == "dictionary" and (window.width(), window.height()) == (488, 374)
    window.search_box.setText("abandon")
    window.search()
    wait_until(app, lambda: window.current_location.query == "abandon")
    wait_until(app, lambda: run_js(app, window.view, "document.documentElement.dataset.mode") == "super"
               and run_js(app, window.view, "!!document.querySelector('.source-extraexamps')"))
    assert shown(".source-extraexamps") and shown(".source-verb-endings")
    assert not shown(".source-prons") and not shown(".source-smartt_container")
    # Back to the main dictionary: its geometry, layout and query return.
    window.switch_mode("main")
    assert window.size() == main_size and window.search_box.text() == "abandon"
    assert window.menuBar().isVisible() and window.lists_action.isVisible()
    assert not window.windowFlags() & Qt.WindowType.WindowStaysOnTopHint
    assert window.splitter.orientation() == Qt.Orientation.Horizontal
    wait_until(app, lambda: run_js(app, window.view, "document.documentElement.dataset.mode") == "main")
    assert shown(".source-prons") or shown(".source-spoken-prons")
    # Each compact mode keeps its own size, also after a restart.
    window.switch_mode("quick")
    assert (window.width(), window.height()) == (350, 450)
    window.switch_mode("main")
    window.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)
    again = MainWindow(Path(__file__).resolve().parents[1] / "CALD3", index_path=index_path)
    again.show()
    wait_until(app, lambda: again.ready)
    again.switch_mode("quick")
    assert (again.width(), again.height()) == (350, 450)
    again.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)


def test_activation_and_clipboard_lookup_paths(index_path, tmp_path, monkeypatch, qt_app):
    from pathlib import Path
    from PySide6.QtCore import QCoreApplication, QEvent
    from PySide6.QtWidgets import QApplication
    from cald_native.window import MainWindow
    for key in ("XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME"):
        monkeypatch.setenv(key, str(tmp_path / key.lower()))
    app = qt_app
    window = MainWindow(Path(__file__).resolve().parents[1] / "CALD3", index_path=index_path)
    window.show()
    # A lookup forwarded before the dictionary is ready waits for it.
    window.receive_activation({"text": "  dictionary,\n", "clipboard": False, "quick": True})
    assert window.mode == "quick"
    wait_until(app, lambda: window.ready)
    wait_until(app, lambda: window.current_location is not None and window.current_location.query == "dictionary")
    # Copied text: whitespace and surrounding punctuation are dropped.
    QApplication.clipboard().setText("“look\n up”")
    window.clipboard_action.trigger()
    wait_until(app, lambda: window.current_location.query == "look up")
    # Empty and oversized clipboard text explain themselves and change nothing.
    for text, message in (("  \n", "The clipboard has no text"), ("word " * 60, "at most 256 characters")):
        QApplication.clipboard().setText(text)
        window.clipboard_lookup()
        assert message in window.statusBar().currentMessage()
        assert window.current_location.query == "look up"
    window.receive_activation({"text": " ", "clipboard": False, "quick": False})
    assert "Enter or copy a word" in window.statusBar().currentMessage()
    # A launcher request for the clipboard reads it after activation.
    QApplication.clipboard().setText("serendipity")
    window.receive_activation({"text": None, "clipboard": True, "quick": False})
    wait_until(app, lambda: window.current_location.query == "serendipity")
    # The portal's global shortcut does the same as --clipboard --quickfind.
    window.switch_mode("main")
    assert window.global_shortcut.current[0] == "off"
    QApplication.clipboard().setText("abandon")
    window.global_shortcut.activated.emit()
    wait_until(app, lambda: window.current_location.query == "abandon")
    assert window.mode == "quick"
    # Preferences: the shortcut is opt-in and its state is explained.
    from cald_native.preferences import PreferencesDialog
    dialog = PreferencesDialog(window)
    assert not dialog.shortcut.isChecked() and "cald-native --clipboard --quickfind" in dialog.shortcut_note.text()
    window.global_shortcut.state.emit("denied", "The global shortcut was declined.")
    assert dialog.shortcut_note.text() == "The global shortcut was declined."
    dialog.close()
    window.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)


def test_tall_dialogs_give_spare_height_to_their_content(index_path, tmp_path, monkeypatch, qt_app):
    """Labels, bars and buttons keep their natural height when a window is tall.

    Qt's web view only has a Preferred size policy, so siblings without a
    stretch share the spare height with it (seen in Study and Exercises)."""
    from pathlib import Path
    from PySide6.QtCore import QCoreApplication, QEvent
    from PySide6.QtWebEngineWidgets import QWebEngineView
    from PySide6.QtWidgets import (QAbstractScrollArea, QGroupBox, QScrollBar, QSplitter, QSplitterHandle,
        QStackedWidget, QTabWidget, QWidget)
    from cald_native.discovery import DiscoveryDialog
    from cald_native.exercises import ExercisesDialog
    from cald_native.help import HelpWindow
    from cald_native.library import ListsDialog, NotesDialog
    from cald_native.media import PronunciationDialog
    from cald_native.preferences import PreferencesDialog
    from cald_native.resources_dialog import PicturesDialog
    from cald_native.study import StudyDialog
    from cald_native.window import MainWindow
    for key in ("XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME"):
        monkeypatch.setenv(key, str(tmp_path / key.lower()))
    app = qt_app
    window = MainWindow(Path(__file__).resolve().parents[1] / "CALD3", index_path=index_path)
    window.show()
    wait_until(app, lambda: window.ready)
    window.open_entry("000010061")
    wait_until(app, lambda: window.current_location is not None)
    containers = (QAbstractScrollArea, QWebEngineView, QSplitter, QSplitterHandle, QScrollBar, QTabWidget,
                  QStackedWidget, QGroupBox)

    def stretched(dialog):
        dialog.resize(1000, 1300)
        dialog.show()
        deadline = time.monotonic() + .5
        while time.monotonic() < deadline:
            app.processEvents()
        line = dialog.fontMetrics().height()
        found = []
        for child in dialog.findChildren(QWidget):
            if not child.isVisible() or child.window() is not dialog or isinstance(child, containers):
                continue
            if type(child) is QWidget:  # plain containers and the web view's render widget
                continue
            hint = max(child.sizeHint().height(), child.minimumSizeHint().height())
            if child.height() > max(3 * line, 2 * hint + line):
                found.append(f"{type(child).__name__} {child.accessibleName()!r} {child.height()}px")
        dialog.close()
        return found

    exercises = ExercisesDialog(window)
    exercises.open_exercise(0, page=0)
    dialogs = {
        "study": StudyDialog(window, 0, 0), "exercises": exercises,
        "smart": DiscoveryDialog(window, code="KJA"), "advanced": DiscoveryDialog(window, advanced=True),
        "lists": ListsDialog(window), "notes": NotesDialog(window, "000010061"),
        "preferences": PreferencesDialog(window), "help": HelpWindow(window), "pictures": PicturesDialog(window),
        "pronunciation": PronunciationDialog(window.audio, "abandon", None, None, window),
    }
    problems = {name: found for name, dialog in dialogs.items() if (found := stretched(dialog))}
    assert problems == {}
    window.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)


def test_full_list_view_all_notes_and_attributed_copy(index_path, tmp_path, monkeypatch, qt_app):
    from pathlib import Path
    from PySide6.QtCore import QCoreApplication, QEvent, Qt
    from PySide6.QtWebEngineCore import QWebEnginePage
    from PySide6.QtWidgets import QApplication, QInputDialog
    from cald_native.library import ListsDialog, NotesDialog
    from cald_native.output import ATTRIBUTION
    from cald_native.resources_dialog import ResourceDialog
    from cald_native.window import MainWindow
    for key in ("XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME"):
        monkeypatch.setenv(key, str(tmp_path / key.lower()))
    app = qt_app
    window = MainWindow(Path(__file__).resolve().parents[1] / "CALD3", index_path=index_path)
    window.show()
    wait_until(app, lambda: window.ready)

    def lookup(query):
        window.search_box.setText(query)
        window.search()
        wait_until(app, lambda: window.current_location is not None and window.current_location.query == query)

    # My lists: the saved entries in full, where double-click looks words up.
    monkeypatch.setattr(QInputDialog, "getText", lambda *args, **kwargs: ("Reading", True))
    lists = ListsDialog(window)
    lists.new_list()
    lookup("dictionary")
    dictionary = window.current_location
    lists.add_current()
    lookup("serendipity")
    lists.add_current()
    assert lists.entries.count() == 2
    lists.show()
    lists.full_button.setChecked(True)
    assert lists.entry_views.currentWidget() is lists.full_view
    wait_until(app, lambda: "a book that contains" in text_of(app, lists.full_view) and "lucky tendency" in text_of(app, lists.full_view))
    run_js(app, lists.full_view, """(function(){const w=document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
        let node; while((node=w.nextNode()) && !/\\blucky\\b/.test(node.data));
        const r=document.createRange();const i=node.data.search(/\\blucky\\b/);r.setStart(node,i);r.setEnd(node,i+5);
        const s=window.getSelection();s.removeAllRanges();s.addRange(r);
        document.dispatchEvent(new MouseEvent('dblclick',{bubbles:true}));return true;})()""")
    wait_until(app, lambda: window.current_location.query == "lucky")
    lists.full_button.setChecked(False)
    assert lists.entry_views.currentWidget() is lists.entries
    lists.close()

    # Notes: the All notes section lists every note and opens its entry.
    note = NotesDialog(window, dictionary.entry_id, dictionary.sense_id)
    note.title.setText("Reference books")
    note.editor.setPlainText("Compare with thesaurus.")
    note.save()
    notes = NotesDialog(window, dictionary.entry_id, dictionary.sense_id)
    notes.sections.setCurrentIndex(1)
    assert notes.all_notes.count() == 1
    item = notes.all_notes.item(0)
    assert "dictionary" in item.text().lower() and item.text().endswith("— Reference books")
    notes.open_note(item)
    wait_until(app, lambda: window.current_location.entry_id == dictionary.entry_id)

    # Supplement windows: Ctrl+C copies the selection with the attribution.
    dialog = ResourceDialog(window, "extra/wordbuild", "WB000001.HTM", "Word building")
    dialog.show()
    wait_until(app, lambda: "disability" in text_of(app, dialog.view))
    wait_until(app, lambda: run_js(app, dialog.view, "!!window.caldAttributedCopy"))
    selected = run_js(app, dialog.view, """(function(){const w=document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
        let node; while((node=w.nextNode()) && !/\\bdisability\\b/.test(node.data));
        const r=document.createRange();const i=node.data.search(/\\bdisability\\b/);r.setStart(node,i);r.setEnd(node,i+10);
        const s=window.getSelection();s.removeAllRanges();s.addRange(r);return s.toString();})()""")
    QApplication.clipboard().setText("before")
    # As with Ctrl+C, the copy goes to the focused view.
    dialog.activateWindow()
    dialog.view.setFocus()
    dialog.view.page().triggerAction(QWebEnginePage.WebAction.Copy)
    wait_until(app, lambda: QApplication.clipboard().text() != "before")
    assert QApplication.clipboard().text() == selected + "\n\n" + ATTRIBUTION
    assert "3rd Edition © Cambridge University Press 2008</small>" in QApplication.clipboard().mimeData().html()
    dialog.close()
    window.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)
