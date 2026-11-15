"""Exercise catalog, page adaptation, every interaction family and the controls."""

import collections
import os
from pathlib import Path
import re
import time

import pytest

from cald_native.corpus import Corpus
from cald_native.exercises import PICTURE, TEXT, TEXT_MORE, adapt_engine, adapt_page, menu, page_counts, pages


ROOT = Path(__file__).resolve().parents[1] / "CALD3"
GUI = pytest.mark.skipif(os.environ.get("CALD_RUN_GUI") != "1", reason="requires an environment supporting the Chromium sandbox")


@pytest.fixture(scope="module")
def corpus():
    source = Corpus(ROOT)
    yield source
    source.close()


def test_menu_matches_the_original_catalog(corpus):
    catalog = menu(corpus)
    assert len(catalog) == 123
    assert collections.Counter((e.section, e.kind) for e in catalog) == {(0, TEXT_MORE): 8, (1, TEXT_MORE): 8, (2, PICTURE): 58, (3, TEXT): 49}
    groups = list(dict.fromkeys(e.group for e in catalog if e.section == 3))
    assert groups == ["FCE: Reading", "FCE: Use of English", "CAE: Reading", "CAE: English in Use", "CPE: Reading",
                      "CPE: Use of English", "IELTS: Reading", "BEC Vantage: Reading", "BEC Higher: Reading"]
    assert catalog[0].label == "Adjectives and adverbs" and catalog[0].path == "gram/adjadv.txt/e00.html"
    counts = page_counts(corpus)
    assert counts["prefx.txt"] == 36 and counts["adjadv.txt"] == 10 and len(counts) == 16
    reachable = {page for exercise in catalog for page in pages(exercise, counts)}
    assert all(corpus.has_resource("exercises", page) for page in reachable)
    # Pages in the collection that the original menu never reaches: the last
    # page of most text exercises (the counts in voc.js/gram.js exclude it),
    # the print copies of exam pages, and the picture frames.
    html = {p for p in corpus.collection("exercises").paths if p.endswith((".htm", ".html"))}
    unreached = html - reachable
    frames = {p for p in unreached if re.search(r"_(head|list|map)\.htm$", p)}
    prints = {p for p in unreached if "_print/" in p}
    extra = sorted(unreached - frames - prints)
    assert len(frames) == 58 * 3 and len(prints) == 49
    assert extra == ["gram/adjadv.txt/e10.html", "gram/cntnoun.txt/e14.html", "gram/irverbs.txt/e16.html", "gram/perform.txt/e07.html",
                     "gram/verbpat.txt/e05.html", "voc/adj.txt/e05.html", "voc/homo.txt/e11.html", "voc/phrvbs.txt/e06.html",
                     "voc/suffx.txt/e15.html"]


def test_pages_are_adapted_without_executing_their_inline_code(corpus):
    page = adapt_page(corpus.read("exercises", "gram/adjadv.txt/e00.html")).decode()
    head = page[:page.index("<title>")]
    assert 'http-equiv="Content-Security-Policy"' in head and "script-src cald:" in head and "unsafe-eval" not in head
    assert head.index("exercise.js") < head.index("exercise-shim.js")
    assert "chrome://" not in page and "cald://chrome/cald3/skin/exercise.css" in page
    assert 'onload="top.LoadManager.onLoad(document,this)"' in page  # read by the shim, blocked by the policy
    picture_map = adapt_page(corpus.read("exercises", "pict/html/amounts of food_map.htm")).decode()
    assert "graphics.js" not in picture_map and "exercise.js" not in picture_map and "exercise-shim.js" in picture_map
    engine = adapt_engine(corpus.chrome_member("cald3", "content/js/exercise.js"))
    assert b'"CTimerTick' not in engine and engine.count(b"setTimeout( CTimerTick, 10)") == 2


# --- Real exercise view ------------------------------------------------------

def wait_until(app, predicate, timeout=15):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        app.processEvents()
        if predicate():
            return
        time.sleep(0.02)
    raise AssertionError("Timed out waiting for the exercise view")


def run_js(app, view, script):
    values = []
    view.page().runJavaScript(script, values.append)
    wait_until(app, lambda: bool(values))
    return values[0]


CLICK = "(el)=>{for (const t of ['mousedown','mouseup','click']) el.dispatchEvent(new MouseEvent(t,{bubbles:true,cancelable:true}));}"


@pytest.fixture
def exercises(index_path, tmp_path, monkeypatch, qt_app):
    from PySide6.QtCore import QCoreApplication, QEvent
    from cald_native.exercises import ExercisesDialog, exercise_url
    from cald_native.media import Audio
    from cald_native.window import MainWindow
    for key in ("XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME"):
        monkeypatch.setenv(key, str(tmp_path / key.lower()))
    played = []
    monkeypatch.setattr(Audio, "reference", lambda self, path: played.append(path))
    window = MainWindow(ROOT, index_path=index_path)
    window.show()
    wait_until(qt_app, lambda: window.ready)
    dialog = ExercisesDialog(window)
    dialog.show()

    def open_page(match, page=0):
        index = next(i for i, e in enumerate(dialog.catalog) if match(e))
        dialog.open_exercise(index, page=page)
        url = exercise_url(dialog.sequence[dialog.position])
        wait_until(qt_app, lambda: dialog.view.url().toString(QUrl.ComponentFormattingOption.FullyEncoded) == url
                   and run_js(qt_app, dialog.view, "document.documentElement.dataset.caldExercise || ''") == "ready")
        return dialog

    from PySide6.QtCore import QUrl
    dialog.open_page = open_page
    dialog.played = played
    dialog.js = lambda script: run_js(qt_app, dialog.view, script)
    yield dialog
    dialog.close()
    window.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)


def press(app, button):
    button.click()
    wait_until(app, lambda: True)
    for _ in range(20):
        app.processEvents()
        time.sleep(0.01)


@GUI
def test_select_box_family_check_show_clear(exercises, qt_app):
    d = exercises.open_page(lambda e: e.path == "gram/adjadv.txt/e00.html")
    assert d.js("Exercise.aQuestions.length") == 10
    d.js(f"""(()=>{{const s=[...document.querySelectorAll('select')];
        const pick=(sel, ok)=>{{ sel.selectedIndex=[...sel.options].findIndex(o=> ok ? o.hasAttribute('correct') : (!o.hasAttribute('correct') && o.index>0)); sel.dispatchEvent(new Event('change',{{bubbles:true}})); }};
        pick(s[0], true); pick(s[1], false); return true;}})()""")
    press(qt_app, d.check_button)
    wait_until(qt_app, lambda: d.answer.text() == "2 answered, 1 correct, 1 wrong.")
    assert d.js("[...document.querySelectorAll('img.evalMarker')].slice(0,3).map(i=>i.src.split('/').pop()).join()") == "emQV.gif,emQX.gif,emQQ.gif"
    press(qt_app, d.show_button)
    assert d.js("[...document.querySelectorAll('select')].every(s=>s.options[s.selectedIndex].hasAttribute('correct'))")
    wait_until(qt_app, lambda: d.answer.text() == "[0 answered]")
    press(qt_app, d.clear_button)
    assert d.js("[...document.querySelectorAll('select')].every(s=>s.selectedIndex===0)")


@GUI
def test_radio_and_multiple_choice_families(exercises, qt_app):
    d = exercises.open_page(lambda e: e.path == "exam/FCE/FCread29.htm")
    assert not d.more_button.isVisible() and d.check_button.isVisible()
    d.js(f"(()=>{{const c={CLICK}; const q=[...document.querySelectorAll('[logic=radioQuestion]')]; c(q[0].querySelector('[correct=\"1\"]')); c(q[1].querySelector('[correct=\"0\"]')); return true;}})()")
    press(qt_app, d.check_button)
    wait_until(qt_app, lambda: d.answer.text() == "2 answered, 1 correct, 1 wrong.")
    d = exercises.open_page(lambda e: e.path == "exam/CAE/CAEread5.htm")
    questions = int(d.js("Exercise.aQuestions.length"))
    # A multiple-choice answer is right only with every correct choice and no other.
    d.js(f"""(()=>{{const c={CLICK}; const q=[...document.querySelectorAll('[logic=multiQuestion]')];
        q[0].querySelectorAll('[correct="1"]').forEach(c);
        q[1].querySelectorAll('[correct="1"]').forEach(c); c(q[1].querySelector('[correct="0"]')); return true;}})()""")
    state = d.js("Exercises.evaluate()")
    assert f'"questions":{questions},"correct":1,"wrong":1' in state


@GUI
def test_type_in_family_normalization_alternates_and_keyboard(exercises, qt_app):
    from PySide6.QtCore import Qt
    from PySide6.QtTest import QTest
    d = exercises.open_page(lambda e: e.path == "exam/CAE/CAEenu9.htm")
    # Real keystrokes: the engine marks an input answered on keypress.
    d.activateWindow()
    d.view.setFocus()
    wait_until(qt_app, lambda: d.view.focusProxy() is not None and d.view.focusProxy().hasFocus())
    d.js("document.querySelector('input[correct2]').focus(); true")
    wait_until(qt_app, lambda: d.js("document.activeElement === document.querySelector('input[correct2]')"))
    # (The engine clears an input holding only spaces or punctuation on key-up,
    # so a leading space would be dropped, as in the original.)
    QTest.keyClicks(d.view.focusProxy(), "Cause. ")
    wait_until(qt_app, lambda: d.js("document.querySelector('input[correct2]').value") == "Cause. ")
    QTest.keyClick(d.view.focusProxy(), Qt.Key.Key_Tab)
    wait_until(qt_app, lambda: d.js("document.activeElement.tagName === 'INPUT' && document.activeElement !== document.querySelector('input[correct2]')"))
    QTest.keyClicks(d.view.focusProxy(), "zzz")
    wait_until(qt_app, lambda: d.js("document.activeElement.value") == "zzz")
    state = d.js("Exercises.evaluate()")
    assert '"correct":1,"wrong":1' in state
    assert d.js("document.querySelector('input[correct2]').className + ',' + document.activeElement.className") == "correct,wrong"
    d.js("Exercises.showAnswers()")
    assert d.js("document.querySelector('input[correct2]').value") == d.js("document.querySelector('input[correct2]').getAttribute('correct')")
    d.js("Exercises.clear()")
    assert d.js("[...document.querySelectorAll('input[logic=inputReceiver]')].every(i=>!i.value)")
    # Normalization: case, surrounding spaces and punctuation are ignored.
    d = exercises.open_page(lambda e: e.path == "gram/irverbs.txt/e00.html")
    d.js("""(()=>{const i=document.querySelector('input[logic=inputReceiver]'); i.value=' TORE! ';
        i.dispatchEvent(new KeyboardEvent('keypress',{bubbles:true,key:'a',charCode:97})); return true;})()""")
    assert '"correct":1,"wrong":0' in d.js("Exercises.evaluate()")


@GUI
def test_picture_family_select_guess_show_me_and_clear(exercises, qt_app):
    d = exercises.open_page(lambda e: e.path == "pict/html/amounts of food.htm")
    assert d.show_me_button.isVisible() and not d.check_button.isVisible() and not d.show_button.isVisible()
    wait_until(qt_app, lambda: d.js("!!document.getElementById('pelist').contentDocument.querySelector('a.listlink')"))
    assert not d.show_me_button.isEnabled()
    d.js("document.getElementById('pelist').contentDocument.querySelector('a[correct=\"96542\"]').click(); true")
    wait_until(qt_app, lambda: d.show_me_button.isEnabled())
    # Show Me outlines the selected word's area while pressed.
    d.show_me_button.pressed.emit()
    wait_until(qt_app, lambda: d.js("document.getElementById('htmlmap').contentDocument.querySelectorAll('#cald-outlines *').length") == 1)
    d.show_me_button.released.emit()
    wait_until(qt_app, lambda: d.js("document.getElementById('htmlmap').contentDocument.querySelectorAll('#cald-outlines *').length") == 0)
    area = "document.getElementById('htmlmap').contentDocument.querySelector('area[ref=\"{}\"]').click(); true"
    d.js(area.format("60009"))  # wrong object
    wait_until(qt_app, lambda: d.answer.text() == "1 answered, 0 correct, 1 wrong.")
    assert d.played[-1] == "uk/ukwr/ukwri/ukwriti004.mp3"
    d.js(area.format("96542"))
    wait_until(qt_app, lambda: d.answer.text() == "2 answered, 1 correct, 1 wrong.")
    assert d.played[-1] == "uk/ukco/ukcor/ukcorps008.mp3"
    assert d.js("document.getElementById('pelist').contentDocument.querySelector('a[correct=\"96542\"]').className") == "listlinkhidden"
    assert not d.show_me_button.isEnabled()
    press(qt_app, d.clear_button)
    wait_until(qt_app, lambda: d.answer.text() == "[0 answered]")
    assert d.js("[...document.getElementById('pelist').contentDocument.querySelectorAll('a')].every(a=>a.className==='listlink')")


@GUI
def test_more_help_lookup_and_print(exercises, qt_app, tmp_path, monkeypatch):
    from PySide6.QtPrintSupport import QPrintDialog, QPrinter
    from PySide6.QtWidgets import QDialog
    import cald_native.printing as printing
    from cald_native.resources_dialog import ResourceDialog
    d = exercises.open_page(lambda e: e.path == "voc/adj.txt/e00.html", page=4)
    assert d.more_button.isVisible() and d.sequence[-1] == "voc/adj.txt/e04.html"
    press(qt_app, d.more_button)  # wraps to the first page, as in the original
    wait_until(qt_app, lambda: d.view.url().path().endswith("voc/adj.txt/e00.html"))
    # Double-clicking a word looks it up in the main window.
    wait_until(qt_app, lambda: d.js("document.documentElement.dataset.caldExercise || ''") == "ready")
    d.js("""(()=>{const t=[...document.querySelectorAll('h1')][0].firstChild; const r=document.createRange(); r.setStart(t,0); r.setEnd(t,10);
        const s=getSelection(); s.removeAllRanges(); s.addRange(r); document.dispatchEvent(new MouseEvent('dblclick',{bubbles:true})); return s.toString();})()""")
    wait_until(qt_app, lambda: d.window.search_box.text() == "Adjectives")
    # Help opens the original help topic.
    from cald_native.help import HelpWindow
    press(qt_app, d.help_button)
    wait_until(qt_app, lambda: any(h.windowTitle() == "Help · To do an exercise" for h in d.window.findChildren(HelpWindow)))
    # Print: cancelling prints nothing; confirming prints the exercise.
    output = tmp_path / "exercise.pdf"
    class FilePrinter(QPrinter):
        def __init__(self, *args):
            super().__init__(*args)
            self.setOutputFormat(QPrinter.OutputFormat.PdfFormat)
            self.setOutputFileName(str(output))
    monkeypatch.setattr(printing, "QPrinter", FilePrinter)
    monkeypatch.setattr(QPrintDialog, "exec", lambda self: QDialog.DialogCode.Rejected)
    d.print_exercise()
    assert not output.exists()
    monkeypatch.setattr(QPrintDialog, "exec", lambda self: QDialog.DialogCode.Accepted)
    d.print_exercise()
    wait_until(qt_app, lambda: output.exists() and output.stat().st_size > 1000, timeout=30)
    # A picture exercise prints its header, word list and picture together.
    output.unlink()
    d = exercises.open_page(lambda e: e.path == "pict/html/amounts of food.htm")
    wait_until(qt_app, lambda: d.js("!!document.getElementById('htmlmap').contentDocument.querySelector('img')"))
    d.print_exercise()
    wait_until(qt_app, lambda: output.exists() and output.stat().st_size > 20000, timeout=30)
    from PySide6.QtPdf import QPdfDocument
    printed = QPdfDocument()
    def complete():
        # The file grows while Chromium writes it; reload until it parses.
        printed.close()
        printed.load(str(output))
        deadline = time.monotonic() + 1
        while printed.status() == QPdfDocument.Status.Loading and time.monotonic() < deadline:
            qt_app.processEvents()
            time.sleep(0.02)
        return printed.status() == QPdfDocument.Status.Ready
    wait_until(qt_app, complete, timeout=30)
    assert printed.pageCount() >= 1  # Qt prints web pages as images; check the composed page's text
    printed.close()
    text = []
    d.print_page.page().toPlainText(text.append)
    wait_until(qt_app, lambda: bool(text))
    assert "Amounts of food" in text[0] and "a pinch of salt" in text[0]
    # The print-only task text is present for the print style sheet.
    assert run_js(qt_app, d.print_page, "document.querySelector('printtask').textContent").startswith("Label the picture")
    assert d.js("1") and run_js(qt_app, d.print_page, "document.querySelector('img').naturalWidth") == 520


@GUI
def test_dropped_interaction_types_are_reported_not_built(exercises, qt_app):
    # Click, dictation, anagram, drag-and-drop and hint logics are out of scope:
    # no supplied page uses them. A page that did would be reported.
    d = exercises.open_page(lambda e: e.path == "gram/adjadv.txt/e00.html")
    before = d.js("Exercise.aQuestions.length")
    dropped = ["clickQuestion", "wordDictationQuestion", "sentenceDictationQuestion", "anagramQuestion",
               "dragDropInQuestion", "singleDropDonor", "endlessDropDonor", "hint"]
    del d.view.content_page.console[:]
    d.js(f"""(()=>{{for (const logic of {dropped!r}) {{const n=document.createElement('span'); n.setAttribute('logic', logic);
        document.body.appendChild(n); Exercise.visit(n, logic, document);}} return true;}})()""")
    wait_until(qt_app, lambda: len(d.view.content_page.console) >= len(dropped))
    assert d.js("Exercise.aQuestions.length") == before and d.js("Exercise.aDragDonors.length") == 0
    warnings = [message for level, message, _, _ in d.view.content_page.console if level >= 1]
    assert warnings == [f"exercise: unsupported interaction type {logic}" for logic in dropped]
    # The supported types still build questions through the same lookup.
    d.js("(()=>{const n=document.querySelector('[logic=selectBoxQuestion]').cloneNode(true); document.body.appendChild(n); Exercise.visit(n, 'selectBoxQuestion', document); return true;})()")
    assert d.js("Exercise.aQuestions.length") == before + 1


@GUI
def test_every_reachable_exercise_page_runs_without_unsupported_script(exercises, qt_app):
    from PySide6.QtCore import QUrl
    from cald_native.exercises import exercise_url
    d = exercises
    families = collections.Counter()
    issues = []
    known = ("Refused to execute inline event handler",)
    for index, exercise in enumerate(d.catalog):
        d.open_exercise(index, page=0)
        for position in range(len(d.sequence)):
            if position:
                d.position = position
                d.load_page()
            url = exercise_url(d.sequence[position])
            del d.view.content_page.console[:]
            wait_until(qt_app, lambda: d.view.url().toString(QUrl.ComponentFormattingOption.FullyEncoded) == url
                       and run_js(qt_app, d.view, "document.documentElement.dataset.caldExercise || ''") == "ready")
            if exercise.kind == PICTURE:
                wait_until(qt_app, lambda: d.js("(()=>{const f=['pehead','pelist','htmlmap'].map(i=>document.getElementById(i).contentDocument); return f.every(x=>x && x.readyState==='complete') && f[2].querySelectorAll('area').length>0 && f[1].querySelectorAll('a.listlink').length>0;})()"))
                families["picture"] += 1
            else:
                kinds = d.js("[...new Set([...document.querySelectorAll('[logic$=Question]')].map(n=>n.getAttribute('logic')))].join()")
                assert d.js("Exercise.aQuestions.length") > 0, d.sequence[position]
                for kind in kinds.split(","):
                    families[kind] += 1
            for level, message, line, source in d.view.content_page.console:
                if level >= 1 and not message.startswith(known):
                    issues.append((d.sequence[position], message, source, line))
    assert not issues, issues[:5]
    assert families == {"selectBoxQuestion": 134, "typeInQuestion": 57, "picture": 58, "radioQuestion": 16, "multiQuestion": 4}
