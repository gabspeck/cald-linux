"""Startup behavior with actual Qt widgets; run with a configured Qt runtime."""

import os
import time

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtCore import QTimer
from PySide6.QtWidgets import QApplication

from cald_native.runtime import launch
from cald_native.paths import UserPaths
from cald_native.webview import register_scheme


def test_startup_selection_recovers_from_missing_corpus(tmp_path, monkeypatch, qt_app):
    # This test exercises selection/startup, not Chromium rendering. The actual
    # dictionary window has a separate GUI integration test.
    from PySide6.QtWidgets import QMainWindow
    def fake_window(*args, **kwargs):
        window = QMainWindow()
        window.receive_activation = lambda message: None
        return window
    monkeypatch.setattr("cald_native.window.MainWindow", fake_window)
    from PySide6.QtCore import QObject, Signal
    class SelectionOnlyInstance(QObject):
        activated = Signal(object)
        def __init__(self, *args):
            super().__init__()
        def start(self, message):
            return True
        def close(self):
            pass
    monkeypatch.setattr("cald_native.activation.Instance", SelectionOnlyInstance)
    register_scheme()
    corpus = tmp_path / "original"
    (corpus / "cald3.data/headwd.skn").mkdir(parents=True)
    (corpus / "cald3.data/headwd.skn/config.cft").write_text("test")
    (corpus / "chrome").mkdir()
    (corpus / "chrome/cald3.jar").write_bytes(b"test")
    paths = UserPaths(*(tmp_path / n for n in ("data", "cache", "config")))
    monkeypatch.setattr(UserPaths, "discover", classmethod(lambda cls: paths))
    monkeypatch.setattr("cald_native.runtime.QMessageBox.warning", lambda *args: None)
    chooser_calls = []
    def choose(*args):
        chooser_calls.append(True)
        return str(corpus)
    monkeypatch.setattr("cald_native.runtime.QFileDialog.getExistingDirectory", choose)
    application = qt_app
    # Ending app.exec() with quit emits aboutToQuit, and Qt WebEngine then shuts
    # down its process-wide context. Later tests in this process still need it,
    # so run the startup flow's event loop without quitting the application.
    def exec_without_quit(app):
        deadline = time.monotonic() + 0.4
        while time.monotonic() < deadline:
            app.processEvents()
            time.sleep(0.01)
        app.closeAllWindows()
        return 0
    monkeypatch.setattr(QApplication, "exec", exec_without_quit)
    for folder in [corpus, corpus / "chrome", corpus / "cald3.data", corpus / "cald3.data/headwd.skn"]:
        folder.chmod(0o555)
    QTimer.singleShot(200, application.closeAllWindows)
    assert launch(corpus=tmp_path / "missing") == 0
    assert chooser_calls == [True]
    assert paths.selected_corpus() == corpus
    assert not (corpus / "native-state").exists()
    # Explicit alternate source bypasses saved selection and the chooser.
    alternate = tmp_path / "alternate"
    (alternate / "cald3.data/headwd.skn").mkdir(parents=True)
    (alternate / "cald3.data/headwd.skn/config.cft").write_text("test")
    (alternate / "chrome").mkdir()
    (alternate / "chrome/cald3.jar").write_bytes(b"test")
    QTimer.singleShot(200, application.closeAllWindows)
    assert launch(corpus=alternate) == 0
    assert paths.selected_corpus() == alternate
    assert len(chooser_calls) == 1
