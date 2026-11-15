"""Qt runtime initialization, including a reproducible installation smoke check."""

import json
import sqlite3

from PySide6 import __version__ as qt_version
from PySide6.QtCore import QTimer
from PySide6.QtWidgets import QApplication, QFileDialog, QLabel, QMainWindow, QMessageBox


def check_runtime():
    from PySide6.QtWebEngineWidgets import QWebEngineView
    from PySide6.QtPdfWidgets import QPdfView
    from PySide6.QtMultimedia import QMediaPlayer, QMediaCaptureSession

    with sqlite3.connect(":memory:") as db:
        db.execute("CREATE VIRTUAL TABLE smoke USING fts5(text)")
    return {"pyside6": qt_version, "sqlite": sqlite3.sqlite_version, "fts5": True,
            "modules": [cls.__name__ for cls in (QWebEngineView, QPdfView, QMediaPlayer, QMediaCaptureSession)]}


def launch(*, smoke_test=False, corpus=None, index_path=None, lookup=None, clipboard=False, quick=False):
    report = check_runtime()
    from .webview import register_scheme
    register_scheme()
    app = QApplication.instance() or QApplication([])
    app.setApplicationName("CALD3 Native")
    app.setOrganizationName("cald-native")
    # Lets Wayland compositors match the window to cald-native.desktop.
    app.setDesktopFileName("cald-native")
    from .output import release_clipboard
    app.aboutToQuit.connect(release_clipboard)
    selected = None
    if not smoke_test:
        from .paths import UserPaths
        paths = UserPaths.discover()
        while selected is None:
            try:
                selected = paths.selected_corpus(corpus)
                paths.remember(selected)
            except (OSError, ValueError, KeyError) as error:
                selected = None
                QMessageBox.warning(None, "Select CALD3", str(error))
                corpus = QFileDialog.getExistingDirectory(None, "Select the original CALD3 directory")
                if not corpus:
                    return 1
    instance = None
    if selected:
        from .activation import Instance
        instance = Instance(selected, paths.cache)
        message = {"text": lookup, "clipboard": clipboard, "quick": quick}
        if not instance.start(message):
            return 0
        from .window import MainWindow
        window = MainWindow(selected, index_path=index_path)
        instance.activated.connect(window.receive_activation)
        if lookup is not None or clipboard or quick:
            QTimer.singleShot(0, lambda: window.receive_activation(message))
    else:
        window = QMainWindow()
    if not selected:
        window.setWindowTitle("CALD3 Native")
        window.resize(1100, 760)
    title = QLabel("Cambridge Advanced Learner’s Dictionary\nThird edition")
    title.setAccessibleName("Dictionary title")
    if not selected:
        window.setCentralWidget(title)
    if selected:
        window.statusBar().showMessage(f"Dictionary source: {selected}")
    window.show()
    if smoke_test:
        def finish():
            report["native_window_visible"] = window.isVisible()
            print(json.dumps(report))
            window.close()
            app.quit()
        QTimer.singleShot(150, finish)
    try:
        return app.exec()
    finally:
        if instance:
            instance.close()
