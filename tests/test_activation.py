import json
import os
import time

import pytest

from cald_native.activation import Instance, parse_message


@pytest.mark.parametrize("value", [{"text": "word", "clipboard": False}, {"text": None, "clipboard": True}])
def test_activation_accepts_only_text_and_clipboard_requests(value):
    assert parse_message(json.dumps(value)) == {**value, "quick": False}


@pytest.mark.parametrize("value", [{"command": "shell"}, {"text": "x", "clipboard": "yes"}, {"text": "x" * 257, "clipboard": False}, {"text": {}, "clipboard": False}])
def test_invalid_activation_messages_are_rejected(value):
    with pytest.raises(ValueError):
        parse_message(json.dumps(value))


@pytest.mark.skipif(os.environ.get("CALD_SKIP_IPC") == "1", reason="test environment disallows local sockets")
def test_running_instance_receives_lookup_without_second_owner(tmp_path, qt_app):
    from PySide6.QtWidgets import QApplication
    app = qt_app
    first = Instance(tmp_path, tmp_path)
    second = Instance(tmp_path, tmp_path)
    received = []
    first.activated.connect(received.append)
    assert first.start({"text": None, "clipboard": False})
    assert not second.start({"text": "dictionary", "clipboard": False})
    deadline = time.monotonic() + 3
    while not received and time.monotonic() < deadline:
        app.processEvents()
        time.sleep(0.01)
    assert received == [{"text": "dictionary", "clipboard": False, "quick": False}]
    second.close()
    first.close()


def test_quickfind_flag_is_optional_and_typed():
    assert parse_message(json.dumps({"text": "word", "clipboard": False})) == {"text": "word", "clipboard": False, "quick": False}
    assert parse_message(json.dumps({"text": None, "clipboard": True, "quick": True}))["quick"] is True
    with pytest.raises(ValueError):
        parse_message(json.dumps({"text": "x", "clipboard": False, "quick": "yes"}))


def test_lookup_text_normalizes_copied_text():
    from cald_native.window import lookup_text
    assert lookup_text("  dictionary,\n") == "dictionary"
    assert lookup_text("“look\n  up”") == "look up"
    assert lookup_text(" ... ") == "" and lookup_text(None) == ""


def test_capture_ignores_own_selection_and_repeats(qt_app, monkeypatch):
    from PySide6.QtCore import QObject, Signal
    from PySide6.QtGui import QClipboard
    from cald_native.capture import CaptureMonitor

    class Clipboard(QObject):
        selectionChanged = Signal()
        def __init__(self):
            super().__init__()
            self.owned, self.value = False, ""
        def ownsSelection(self):
            return self.owned
        def text(self, mode):
            assert mode == QClipboard.Mode.Selection
            return self.value

    clipboard = Clipboard()
    monitor = CaptureMonitor(clipboard=clipboard)
    monitor.delay.setInterval(0)
    captured = []
    monitor.captured.connect(captured.append)

    def select(text, owned=False):
        clipboard.value, clipboard.owned = text, owned
        clipboard.selectionChanged.emit()
        deadline = time.monotonic() + 1
        while time.monotonic() < deadline:
            qt_app.processEvents()
            time.sleep(0.01)

    select("ignored while off")
    monitor.set_wanted(True)
    select("still off outside compact modes")
    monitor.set_enabled(True)
    select(" serendipity. ")
    select("serendipity")            # same text again: one lookup
    select("own text", owned=True)   # selected in CALD3 itself
    select("x" * 300)                # not a word or short expression
    select("look up")
    monitor.set_enabled(False)
    select("after leaving QUICKfind")
    assert captured == ["serendipity", "look up"]


def test_capabilities_describe_the_session(qt_app):
    from cald_native.capture import capabilities
    result = capabilities()
    assert set(result) == {"platform", "session", "selection", "automatic", "summary"}
    assert result["summary"]
    # The test platform is offscreen: no automatic capture is claimed.
    assert result["platform"] == "offscreen" and result["automatic"] is False


@pytest.mark.skipif(os.environ.get("CALD_SKIP_IPC") == "1", reason="test environment disallows local sockets")
def test_launcher_forwards_lookup_to_the_running_instance(tmp_path, qt_app, monkeypatch):
    """`cald-native --lookup … --quickfind` hands the word to the running copy and exits."""
    import subprocess
    import sys
    from pathlib import Path
    from cald_native.paths import UserPaths
    root = Path(__file__).resolve().parents[1] / "CALD3"
    env = dict(os.environ, XDG_DATA_HOME=str(tmp_path / "data"), XDG_CACHE_HOME=str(tmp_path / "cache"),
               XDG_CONFIG_HOME=str(tmp_path / "config"))
    for key in ("XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME"):
        monkeypatch.setenv(key, env[key])
    paths = UserPaths.discover()
    paths.prepare(root)
    running = Instance(root, paths.cache)
    received = []
    running.activated.connect(received.append)
    assert running.start({"text": None, "clipboard": False})
    process = subprocess.Popen([sys.executable, "-m", "cald_native", "--corpus", str(root), "--lookup", "serendipity", "--quickfind"],
                               env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    deadline = time.monotonic() + 30
    while process.poll() is None and time.monotonic() < deadline:
        qt_app.processEvents()
        time.sleep(0.02)
    while not received and time.monotonic() < deadline:
        qt_app.processEvents()
        time.sleep(0.02)
    assert process.returncode == 0, process.stderr.read().decode()
    assert received == [{"text": "serendipity", "clipboard": False, "quick": True}]
    running.close()
