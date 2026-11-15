"""Exercise catalog, page adaptation and the native exercise window.

The pages and the original exercise engine (cald3.jar exercise.js) run in an
isolated web view; exercise-shim.js adapts them. The catalog, the More/random
page selection, the buttons and the score display are native, following
exercises_menu.xul and ex_standard.js.
"""

from dataclasses import dataclass
import json
import random
import re

from PySide6.QtCore import QTimer, Qt, QUrl
from PySide6.QtGui import QPainter, QColor
from PySide6.QtWidgets import (QDialog, QHBoxLayout, QLabel, QPushButton, QSizePolicy, QSplitter, QTreeWidget,
    QTreeWidgetItem, QVBoxLayout, QWidget)

from .corpus import clean_path
from .paths import CorpusError
from .webview import ContentView


SECTIONS = ("Grammar", "Vocabulary", "Pictures", "Exam practice")
# ex_standard.js exercise types: text with More, text without More, pictures.
TEXT_MORE, TEXT, PICTURE = 0, 1, 2
EXERCISE_POLICY = ("default-src 'none'; script-src cald:; style-src cald: 'unsafe-inline'; img-src cald:; "
                   "frame-src cald:; font-src cald:; base-uri 'none'; form-action 'none'")
FEEDBACK_SOUNDS = {"correct": "uk/ukco/ukcor/ukcorps008.mp3", "wrong": "uk/ukwr/ukwri/ukwriti004.mp3"}


@dataclass(frozen=True)
class Exercise:
    section: int
    group: str
    label: str
    path: str
    kind: int


def menu(corpus):
    """The exercise menu of exercises_menu.xul, in its original order."""
    source = corpus.chrome_member("cald3", "content/popup/exercises_menu.xul").decode("utf-8")
    source = re.sub(r"<!--.*?-->", "", source, flags=re.S)
    items, section, group = [], -1, ""
    for match in re.finditer(r'<(hbox|button)\b([^>]*)>', source, re.S):
        tag, attributes = match.groups()
        values = dict(re.findall(r'([\w:-]+)="([^"]*)"', attributes))
        identifier = values.get("id", "")
        if tag == "hbox" and re.fullmatch(r"cald-ex-hbox-[0-3]", identifier):
            section, group = int(identifier[-1]), ""
        elif tag == "button":
            command = values.get("oncommand", "")
            kind = re.search(r"loadExercises\(this,\s*(\d)\)", command)
            if "setSubMenuChoice(this)" in command and not kind:
                group = values["label"]
            elif kind:
                items.append(Exercise(section, group, values["label"], clean_path(values["exid"]), int(kind[1])))
    return items


def page_counts(corpus):
    """Pages per grammar/vocabulary exercise (gAvoc and gAgram in custom.jar)."""
    counts = {}
    for member in ("voc.js", "gram.js"):
        text = corpus.custom_member(member).decode("utf-8")
        counts.update({name: int(count) for name, count in re.findall(r"'([\w.]+)':\s*(\d+)", text)})
    return counts


def pages(exercise, counts):
    """The pages "More" cycles through; the original starts at a random one."""
    folder = exercise.path.split("/")[-2]
    count = counts.get(folder, 0)
    if exercise.kind == PICTURE or not count:
        return [exercise.path]
    prefix = exercise.path[:exercise.path.rfind(".htm") - 2]
    return [f"{prefix}{index:02d}.html" for index in range(count)]


def adapt_page(raw):
    """Serve an original exercise page with the engine, shim and content policy."""
    for encoding in ("utf-8", "cp1252", "latin-1"):
        try:
            text = raw.decode(encoding)
            break
        except UnicodeDecodeError:
            continue
    # The map pages open graphics.js without closing the tag; the shim draws
    # the outlines it provided.
    text = re.sub(r'<script\b[^>]*graphics\.js[^>]*>(\s*</script>)?', "", text, flags=re.I)
    text = re.sub(r'<meta\b[^>]*charset[^>]*>', "", text, flags=re.I)
    text = text.replace("chrome://cald3/", "cald://chrome/cald3/").replace("chrome://plugs/", "cald://chrome/plugs/")
    scripts = ['<script src="cald://chrome/cald3/content/js/exercise.js"></script>'] if "top.LoadManager.onLoad" in text else []
    scripts += ['<script src="cald://asset/exercise-shim.js"></script>', '<script src="cald://asset/selection.js" defer></script>']
    head = (f'<meta charset="utf-8"><meta http-equiv="Content-Security-Policy" content="{EXERCISE_POLICY}">' + "".join(scripts))
    match = re.search(r"<head\b[^>]*>", text, re.I)
    if match:
        text = text[:match.end()] + head + text[match.end():]
    else:
        text = head + text
    return text.encode("utf-8")


def adapt_engine(script):
    """exercise.js restarts its timer with setTimeout("CTimerTick()"); pass the
    function instead, since the content policy refuses string evaluation."""
    for call in (b'setTimeout( "CTimerTick( );", 10)', b'setTimeout( "CTimerTick();", 10)'):
        if call not in script:
            raise CorpusError("Unexpected exercise engine: timer call not found")
        script = script.replace(call, b"setTimeout( CTimerTick, 10)")
    return script


def exercise_url(path):
    from urllib.parse import quote
    return "cald://exercise/" + quote(clean_path(path))


class ScoreBar(QWidget):
    """The original's correct/wrong/unanswered proportion bar."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.values = (0, 0, 1)
        self.setFixedHeight(10)
        self.setAccessibleName("Score")

    def set_values(self, correct, wrong, unanswered):
        self.values = (correct, wrong, unanswered)
        self.update()

    def paintEvent(self, event):
        painter = QPainter(self)
        total = max(1, sum(self.values))
        x = 0
        for value, color in zip(self.values, ("#2f9e44", "#c92a2a", "#adb5bd")):
            width = round(self.width() * value / total)
            painter.fillRect(x, 0, width, self.height(), QColor(color))
            x += width


class ExercisesDialog(QDialog):
    def __init__(self, window):
        super().__init__(window)
        self.window = window
        self.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose)
        self.setWindowTitle("Exercises")
        self.resize(1100, 760)
        self.catalog = menu(window.corpus)
        self.counts = page_counts(window.corpus)
        self.exercise = None
        self.sequence = []
        self.position = 0
        layout = QVBoxLayout(self)
        self.tree = QTreeWidget()
        self.tree.setHeaderHidden(True)
        self.tree.setAccessibleName("Exercises")
        self.items = []
        sections = [QTreeWidgetItem([title]) for title in SECTIONS]
        self.tree.addTopLevelItems(sections)
        groups = {}
        for index, exercise in enumerate(self.catalog):
            parent = sections[exercise.section]
            if exercise.group:
                key = (exercise.section, exercise.group)
                if key not in groups:
                    groups[key] = QTreeWidgetItem([exercise.group])
                    parent.addChild(groups[key])
                parent = groups[key]
            item = QTreeWidgetItem([exercise.label])
            item.setData(0, Qt.ItemDataRole.UserRole, index)
            parent.addChild(item)
            self.items.append(item)
        self.tree.itemActivated.connect(self.choose)
        self.tree.itemClicked.connect(self.choose)
        self.view = ContentView(window.corpus)
        self.view.setAccessibleName("Exercise")
        self.view.content_page.allow_exercises = True
        self.view.content_page.action.connect(window.action)
        self.view.content_page.navigate.connect(window.navigate)
        self.view.loadFinished.connect(self.loaded)
        right = QWidget()
        right_layout = QVBoxLayout(right)
        right_layout.setContentsMargins(0, 0, 0, 0)
        # The exercise page takes all spare height.
        right_layout.addWidget(self.view, 1)
        self.score = ScoreBar()
        right_layout.addWidget(self.score)
        self.answer = QLabel("[0 answered]")
        self.answer.setAccessibleName("Answers")
        self.answer.setSizePolicy(QSizePolicy.Policy.Preferred, QSizePolicy.Policy.Fixed)
        right_layout.addWidget(self.answer)
        controls = QHBoxLayout()
        self.more_button = QPushButton("More")
        self.clear_button = QPushButton("Clear")
        self.check_button = QPushButton("Check Answers")
        self.show_button = QPushButton("Show Answers")
        self.show_me_button = QPushButton("Show Me")
        self.show_me_button.setAccessibleName("Show Me: press and hold to show the selected word in the picture")
        self.print_button = QPushButton("Print")
        self.help_button = QPushButton("Help")
        self.more_button.clicked.connect(self.more)
        self.clear_button.clicked.connect(lambda: self.command("Exercises.clear()"))
        self.check_button.clicked.connect(lambda: self.command("Exercises.evaluate()"))
        self.show_button.clicked.connect(lambda: self.command("Exercises.showAnswers()"))
        # Like the original: shown while pressed, hidden when released or left.
        self.show_me_button.pressed.connect(lambda: self.command("Exercises.showPE(true)", update=False))
        self.show_me_button.released.connect(lambda: self.command("Exercises.showPE(false)", update=False))
        self.print_button.clicked.connect(self.print_exercise)
        self.help_button.clicked.connect(self.show_help)
        for button in (self.more_button, self.clear_button, self.check_button, self.show_button,
                       self.show_me_button, self.print_button, self.help_button):
            controls.addWidget(button)
        controls.addStretch()
        right_layout.addLayout(controls)
        splitter = QSplitter()
        splitter.addWidget(self.tree)
        splitter.addWidget(right)
        splitter.setSizes([300, 800])
        layout.addWidget(splitter, 1)
        # The page queues score changes and feedback sounds; read them here.
        self.poller = QTimer(self)
        self.poller.setInterval(200)
        self.poller.timeout.connect(self.poll)
        self.set_buttons(None)

    def poll(self):
        def done(value):
            if not isinstance(value, str):
                return
            try:
                state = json.loads(value)
            except ValueError:
                return
            self.update_score(state)
            for sound in state.get("sounds", []):
                if sound in FEEDBACK_SOUNDS:
                    self.window.audio.reference(FEEDBACK_SOUNDS[sound])
        self.view.page().runJavaScript("window.Exercises && Exercises.poll ? Exercises.poll() : null", done)

    def set_buttons(self, exercise):
        picture = exercise is not None and exercise.kind == PICTURE
        for button in (self.clear_button, self.print_button):
            button.setEnabled(exercise is not None)
        self.check_button.setVisible(not picture)
        self.show_button.setVisible(not picture)
        self.check_button.setEnabled(exercise is not None)
        self.show_button.setEnabled(exercise is not None)
        self.show_me_button.setVisible(picture)
        self.show_me_button.setEnabled(False)
        self.more_button.setVisible(exercise is not None and exercise.kind == TEXT_MORE)

    def choose(self, item, column=0):
        index = item.data(0, Qt.ItemDataRole.UserRole)
        if index is not None:
            self.open_exercise(index)

    def open_exercise(self, index, *, page=None):
        self.exercise = self.catalog[index]
        self.sequence = pages(self.exercise, self.counts)
        # ex_standard.js starts multi-page exercises at a random page.
        self.position = page if page is not None else (random.randrange(len(self.sequence)) if len(self.sequence) > 1 else 0)
        self.set_buttons(self.exercise)
        self.load_page()

    def load_page(self):
        self.update_score({"questions": 1, "correct": 0, "wrong": 0, "unanswered": 1, "selected": 0})
        self.setWindowTitle(f"Exercises · {self.exercise.label}")
        self.view.load(QUrl(exercise_url(self.sequence[self.position])))
        self.poller.start()

    def more(self):
        if self.exercise and len(self.sequence) > 1:
            self.position = (self.position + 1) % len(self.sequence)
            self.load_page()

    def loaded(self, ok):
        if ok and self.exercise and getattr(self.window, "store", None):
            self.view.setZoomFactor(apply_view_zoom(self.window.store))

    def command(self, script, *, update=True):
        def done(value):
            if update and isinstance(value, str):
                try:
                    self.update_score(json.loads(value))
                except ValueError:
                    pass
        self.view.page().runJavaScript(f"window.Exercises ? {script} : null", done)

    def update_score(self, state):
        correct, wrong, unanswered = (int(state.get(key, 0)) for key in ("correct", "wrong", "unanswered"))
        answered = correct + wrong
        self.answer.setText(f"{answered} answered, {correct} correct, {wrong} wrong." if answered else "[0 answered]")
        self.score.set_values(correct, wrong, unanswered)
        self.show_me_button.setEnabled(bool(int(state.get("selected", 0))))

    def print_exercise(self):
        from .printing import print_view
        if not self.exercise:
            return
        if self.exercise.kind != PICTURE:
            # The pages' own print styles show the PRINTTASK and NOBR_PRINT forms.
            print_view(self, self.view, self.exercise.label)
            return
        # Like printActive and print.html: the header across the top, the word
        # list on the left and the picture on the right, in one printable page.
        script = ("JSON.stringify(['pehead','pelist','htmlmap'].map(id => {"
                  "const doc = document.getElementById(id).contentDocument;"
                  "const copy = doc.body.cloneNode(true); copy.querySelectorAll('#cald-outlines,script').forEach(e => e.remove());"
                  "copy.querySelectorAll('img').forEach(i => i.setAttribute('src', i.src));"
                  "return copy.innerHTML; }))")
        def compose(value):
            try:
                head, words, picture = json.loads(value)
            except (TypeError, ValueError):
                return
            from .content import document
            body = ('<link rel="stylesheet" href="cald://chrome/cald3/skin/ex_pict.css">'
                    '<link rel="stylesheet" href="cald://chrome/cald3/skin/ex_idm.css">'
                    f'<table class="exercise-print"><tr><td colspan="2">{head}</td></tr>'
                    f'<tr><td valign="top">{words}</td><td valign="top">{picture}</td></tr></table>')
            self.print_page = ContentView(self.window.corpus)
            self.print_page.loadFinished.connect(lambda ok: print_view(self, self.print_page, self.exercise.label))
            self.print_page.show_html(document(body, title=self.exercise.label))
        self.view.page().runJavaScript(script, compose)

    def show_help(self):
        from .help import ROUTES
        self.window.help(ROUTES["exercises"])

    def done(self, result):
        self.poller.stop()
        self.view.stop()
        super().done(result)


def apply_view_zoom(store):
    from .preferences import TEXT_SIZES
    return TEXT_SIZES.get(store.get("text_size", "Medium"), 1.0)
