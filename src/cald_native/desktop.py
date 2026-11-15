"""Desktop launcher installation (XDG desktop entry and icon), per user."""

from importlib.resources import files
import os
from pathlib import Path
import shlex
import shutil
import sys


ENTRY = """[Desktop Entry]
Type=Application
Name=Cambridge Advanced Learner's Dictionary
GenericName=Dictionary
Comment=Offline Cambridge Advanced Learner's Dictionary, third edition
Exec={exec}
Icon=cald-native
Terminal=false
StartupWMClass=cald-native
Categories=Office;Dictionary;Education;
Keywords=dictionary;English;Cambridge;thesaurus;learner;
Actions=quickfind;clipboard;

[Desktop Action quickfind]
Name=QUICKfind
Exec={exec} --quickfind

[Desktop Action clipboard]
Name=Look up clipboard
Exec={exec} --clipboard --quickfind
"""


def data_home():
    value = Path(os.environ.get("XDG_DATA_HOME", ""))
    return value if value.is_absolute() else Path.home() / ".local/share"


def launcher_command():
    """The installed cald-native script, else this Python running the package."""
    beside = Path(sys.executable).parent / "cald-native"
    found = str(beside) if beside.is_file() else shutil.which("cald-native")
    if found:
        return shlex.quote(str(Path(found).resolve()))
    return f"{shlex.quote(sys.executable)} -m cald_native"


def install(corpus=None):
    command = launcher_command()
    if corpus:
        command += " --corpus " + shlex.quote(str(Path(corpus).resolve()))
    entry = data_home() / "applications/cald-native.desktop"
    icon = data_home() / "icons/hicolor/scalable/apps/cald-native.svg"
    entry.parent.mkdir(parents=True, exist_ok=True)
    icon.parent.mkdir(parents=True, exist_ok=True)
    entry.write_text(ENTRY.format(exec=command))
    icon.write_bytes(files("cald_native").joinpath("assets", "cald-native.svg").read_bytes())
    return {"desktop_entry": str(entry), "icon": str(icon), "exec": command}


def installed():
    return (data_home() / "applications/cald-native.desktop").is_file()


def uninstall():
    removed = []
    for path in (data_home() / "applications/cald-native.desktop", data_home() / "icons/hicolor/scalable/apps/cald-native.svg"):
        if path.exists():
            path.unlink()
            removed.append(str(path))
    return {"removed": removed}
