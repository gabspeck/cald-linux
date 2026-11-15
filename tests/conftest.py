import os
from pathlib import Path

import pytest


@pytest.fixture(scope="session")
def qt_app():
    os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
    # Chromium's GPU process crashes intermittently on the offscreen platform.
    if os.environ["QT_QPA_PLATFORM"] == "offscreen":
        os.environ.setdefault("QTWEBENGINE_CHROMIUM_FLAGS", "--disable-gpu")
    from cald_native.webview import register_scheme
    register_scheme()
    from PySide6.QtCore import QCoreApplication, QEvent
    from PySide6.QtWidgets import QApplication
    application = QApplication.instance() or QApplication([])
    yield application
    # Tests copy rich clipboard data; release it as the application does on quit.
    from cald_native.output import release_clipboard
    release_clipboard()
    application.closeAllWindows()
    application.processEvents()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)


@pytest.fixture(scope="session")
def index_path(tmp_path_factory):
    supplied = os.environ.get("CALD_TEST_INDEX")
    if supplied:
        path = Path(supplied)
        assert path.is_file(), "CALD_TEST_INDEX must name a previously built corpus index"
        return path
    from cald_native.search import build_index
    path = tmp_path_factory.mktemp("cald-index") / "index.sqlite"
    build_index(Path(__file__).resolve().parents[1] / "CALD3", path)
    return path
