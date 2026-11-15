"""Native display and pronunciation preferences."""

import json

from PySide6.QtCore import Qt
from PySide6.QtGui import QColor, QPalette
from PySide6.QtWidgets import QApplication, QCheckBox, QComboBox, QDialog, QDialogButtonBox, QFormLayout, QVBoxLayout


VISIBILITY = {
    "phonetics": ("Display phonetics", ".source-pron,.source-prons"),
    "us_speakers": ("Display US speaker controls", '.source-spoken-pron[data-variant="US"]'),
    "uk_speakers": ("Display UK speaker controls", '.source-spoken-pron[data-variant="UK"]'),
    "microphones": ("Display microphone controls", ".source-pronunciation-practice"),
    "grammar": ("Display grammar labels", ".source-gram,.source-grams"),
    "irregular": ("Display irregular word endings", ".source-infgrp"),
    "smart": ("Display SMART thesaurus", ".source-smartt_container"),
    "other": ("Display other entry buttons", ".source-collpan,.source-clepan,.source-extraexamps,.source-word-building,.source-verb-endings,.source-upan"),
}


TEXT_SIZES = {"Small": 0.9, "Medium": 1.0, "Large": 1.25}
_system_palette = None


def apply_palette(theme):
    """Set native colors explicitly: some platform themes ignore setColorScheme."""
    global _system_palette
    app = QApplication.instance()
    if _system_palette is None:
        _system_palette = QPalette(app.palette())
    if theme == "System":
        app.setPalette(_system_palette)
        return
    dark = theme == "Dark"
    # Matches the entry stylesheet's light-dark() background and text colors.
    colors = {
        QPalette.ColorRole.Window: "#1f2b2f" if dark else "#f4f2ec",
        QPalette.ColorRole.WindowText: "#e2ebe6" if dark else "#243836",
        QPalette.ColorRole.Base: "#192327" if dark else "#fffefb",
        QPalette.ColorRole.AlternateBase: "#22303a" if dark else "#f0eee7",
        QPalette.ColorRole.Text: "#e2ebe6" if dark else "#243836",
        QPalette.ColorRole.Button: "#26353a" if dark else "#ebe8e0",
        QPalette.ColorRole.ButtonText: "#e2ebe6" if dark else "#243836",
        QPalette.ColorRole.ToolTipBase: "#26353a" if dark else "#fffefb",
        QPalette.ColorRole.ToolTipText: "#e2ebe6" if dark else "#243836",
        QPalette.ColorRole.PlaceholderText: "#9fb0a8" if dark else "#6c7169",
        QPalette.ColorRole.Highlight: "#2f8a7c" if dark else "#006d62",
        QPalette.ColorRole.HighlightedText: "#ffffff",
        QPalette.ColorRole.Link: "#70d8bd" if dark else "#006d62",
    }
    palette = QPalette()
    for role, color in colors.items():
        palette.setColor(role, QColor(color))
    for role in (QPalette.ColorRole.Text, QPalette.ColorRole.WindowText, QPalette.ColorRole.ButtonText):
        palette.setColor(QPalette.ColorGroup.Disabled, role, QColor("#6f7d77" if dark else "#9aa19a"))
    app.setPalette(palette)


def view_script(store):
    """Script applying stored visibility and appearance to one entry/content page."""
    hidden = [selectors + "{display:none!important}" for key, (_, selectors) in VISIBILITY.items()
              if not store.get("display_" + key, True)]
    theme = store.get("theme", "System")
    if theme not in {"System", "Light", "Dark"}:
        theme = "System"
    script = """(() => {let style=document.getElementById('native-preferences');
      if(!style){style=document.createElement('style');style.id='native-preferences';style.nonce='caldpreferences';document.head.appendChild(style);}
      style.textContent=CSS;document.documentElement.style.colorScheme=SCHEME;})()"""
    return script.replace("CSS", json.dumps("\n".join(hidden))).replace("SCHEME", json.dumps({"Light": "light", "Dark": "dark", "System": "light dark"}[theme]))


def apply_view_preferences(store, view, mode=None):
    view.setZoomFactor(TEXT_SIZES.get(store.get("text_size", "Medium"), 1.0))
    script = view_script(store)
    if mode is not None:
        # QUICKfind and SUPERwrite show entries as the original qf.css and sw.css.
        script += f";document.documentElement.dataset.mode = {json.dumps(mode)}"
    view.page().runJavaScript(script)


def apply_preferences(window):
    if not window.store:
        return
    factor = TEXT_SIZES.get(window.store.get("text_size", "Medium"), 1.0)
    apply_view_preferences(window.store, window.view, getattr(window, "mode", "main"))
    if hasattr(window, "global_shortcut"):
        window.global_shortcut.set_enabled(window.store.get("global_shortcut", False))
    # Scale the native word and result lists with the entry text.
    for name in ("word_view", "result_view"):
        widget = getattr(window, name, None)
        if widget is not None:
            font = QApplication.font(widget)
            font.setPointSizeF(QApplication.font().pointSizeF() * factor)
            widget.setFont(font)
    theme = window.store.get("theme", "System")
    if theme not in {"System", "Light", "Dark"}:
        theme = "System"
    scheme = {"Light": Qt.ColorScheme.Light, "Dark": Qt.ColorScheme.Dark, "System": Qt.ColorScheme.Unknown}[theme]
    QApplication.styleHints().setColorScheme(scheme)
    apply_palette(theme)
    if hasattr(window, "styleSheet") and window.styleSheet():
        # Style-sheet widgets keep the palette from their last polish.
        window.setStyleSheet(window.styleSheet())
    # Open content windows (word building, verb endings, pictures) follow too.
    if hasattr(window, "findChildren"):
        from .resources_dialog import ResourceDialog
        for dialog in window.findChildren(ResourceDialog):
            apply_view_preferences(window.store, dialog.view)


class PreferencesDialog(QDialog):
    def __init__(self, window):
        super().__init__(window)
        self.window = window
        self.setWindowTitle("Display and sound preferences")
        self.resize(440, 480)
        layout = QVBoxLayout(self)
        form = QFormLayout()
        self.size = QComboBox()
        self.size.addItems(["Small", "Medium", "Large"])
        self.size.setCurrentText(window.store.get("text_size", "Medium"))
        self.sound = QComboBox()
        self.sound.addItems(["off", "UK", "US"])
        self.sound.setCurrentText(window.store.get("autoplay", "off"))
        self.theme = QComboBox()
        self.theme.addItems(["System", "Light", "Dark"])
        self.theme.setCurrentText(window.store.get("theme", "System"))
        form.addRow("Text size", self.size)
        form.addRow("Play pronunciation automatically", self.sound)
        form.addRow("Appearance", self.theme)
        layout.addLayout(form)
        self.add_shortcut_controls(window, layout)
        self.checks = {}
        for key, (label, _) in VISIBILITY.items():
            control = QCheckBox(label)
            control.setChecked(window.store.get("display_" + key, True))
            self.checks[key] = control
            layout.addWidget(control)
        buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Save | QDialogButtonBox.StandardButton.Cancel | QDialogButtonBox.StandardButton.Help)
        buttons.helpRequested.connect(lambda: hasattr(self.window, "help") and self.window.help("to_customise_the_dictionary.htm"))
        buttons.accepted.connect(self.save)
        buttons.rejected.connect(self.reject)
        layout.addStretch()
        layout.addWidget(buttons)

    def add_shortcut_controls(self, window, layout):
        """Global lookup shortcut through the desktop portal (opt-in)."""
        from PySide6.QtWidgets import QHBoxLayout, QLabel, QPushButton
        self.shortcut = QCheckBox("Global shortcut: look up the clipboard in QUICKfind")
        self.shortcut.setChecked(window.store.get("global_shortcut", False))
        layout.addWidget(self.shortcut)
        self.shortcut_note = QLabel()
        self.shortcut_note.setWordWrap(True)
        self.shortcut_note.setAccessibleName("Global shortcut status")
        layout.addWidget(self.shortcut_note)
        row = QHBoxLayout()
        self.install_entry = QPushButton("Install desktop entry")
        self.install_entry.setToolTip("Add CALD3 to the application menu. Desktops grant global shortcuts only to installed applications.")
        self.install_entry.clicked.connect(self.install_desktop_entry)
        row.addWidget(self.install_entry)
        row.addStretch()
        layout.addLayout(row)
        service = getattr(window, "global_shortcut", None)
        if service is not None:
            service.state.connect(self.show_shortcut_state)
            self.show_shortcut_state(*service.current)
        else:
            self.show_shortcut_state("off", "")

    def show_shortcut_state(self, kind, text):
        from .desktop import installed
        if kind == "off":
            text = ("Off. Copy a word anywhere, then press the key your desktop assigns to look it up. "
                    "Without it, bind 'cald-native --clipboard --quickfind' in your desktop's keyboard settings.")
        self.shortcut_note.setText(text)
        self.install_entry.setText("Reinstall desktop entry" if installed() else "Install desktop entry")

    def install_desktop_entry(self):
        from .desktop import install
        try:
            install(self.window.root)
        except OSError as error:
            self.shortcut_note.setText(f"Could not install the desktop entry: {error}")
            return
        self.install_entry.setText("Reinstall desktop entry")
        self.shortcut_note.setText("Installed CALD3 in the application menu. Turn on the global shortcut and save.")

    def save(self):
        store = self.window.store
        store.set("global_shortcut", self.shortcut.isChecked())
        # Saving asks the desktop again after a refusal or a missing entry.
        service = getattr(self.window, "global_shortcut", None)
        if service is not None and self.shortcut.isChecked() and service.current[0] in service.FAILED:
            service.stop()
        store.set("text_size", self.size.currentText())
        store.set("autoplay", self.sound.currentText())
        store.set("theme", self.theme.currentText())
        for key, control in self.checks.items():
            store.set("display_" + key, control.isChecked())
        apply_preferences(self.window)
        self.accept()
