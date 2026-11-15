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


def test_nothing_reads_other_applications_selections():
    # Automatic capture was dropped: other applications' text is only read
    # from the clipboard when the user asks for a lookup.
    from pathlib import Path
    import cald_native
    package = Path(cald_native.__file__).parent
    for path in package.rglob("*.py"):
        source = path.read_text()
        for name in ("Mode.Selection", "selectionChanged", "ownsSelection", "supportsSelection"):
            assert name not in source, f"{path.name} uses {name}"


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
