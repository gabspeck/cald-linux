# CALD3 Native

The current Qt 6/QML/C++ rewrite is documented in [Desktop integration](docs/desktop.md)
and [Native acceptance checks](docs/acceptance.md). Build and run that version
with CMake inside `nix develop`. Its release performance and manual desktop
checks remain open. The Python prototype and the historical instructions
below are retained until the rewrite's release gates pass.

Native Linux version of the supplied Cambridge Advanced Learner's Dictionary,
third edition. It reads the original CALD3 files in place, needs no Windows
components or Wine, and works offline. Implementation is tracked in
`openspec/changes/modern-native-cald3/tasks.md`.

Every user-facing feature of the original is ported and verified
(`docs/feature-parity.md`), except these scope exceptions, each approved by the
project owner on 2026-11-15:

- automatic lookup of text selected or pointed at in other applications (use
  clipboard lookup, the launcher or the portal global shortcut instead);
- exercise question types that no supplied exercise uses (click, word and
  sentence dictation, anagram, drag-and-drop, hints);
- the separate Look Up popup: double-clicking a word looks it up in the main
  window, and Back returns;
- double-click lookup inside SMART and advanced-search result rows;
- the word lists' jump buttons and slider tooltip.

The original runtime's internal plumbing is not counted. Some hands-on checks
(X11, a real printer, a screen reader, an isolated offline run) rest on
automated tests only; see `docs/acceptance.md`.

This repository holds only the native application. `CALD3/` is where a local
copy of the original Windows distribution goes for development and tests; it is
not tracked and nothing is written to it.

## Install

The package contains only the application (about 100 KB plus PySide6); it does
not include the dictionary. You need your own CALD3 folder, the one containing
`cald3.data` and `chrome`.

With [uv](https://docs.astral.sh/uv/) and Python 3.12–3.14, from this directory:

```sh
uv tool install .            # or: pipx install .   or: pip install --user .
cald-native --install-desktop-entry --corpus /path/to/CALD3
```

The second command adds "Cambridge Advanced Learner's Dictionary" to your
desktop's application menu, with QUICKfind and "Look up clipboard" actions,
and starts it with that dictionary folder. `cald-native --uninstall-desktop-entry`
removes the menu entry.

For development:

```sh
uv venv --python 3.12
uv pip install -e '.[test]'
uv run --no-sync cald-native
uv run --no-sync cald-native --smoke-test
```

## Finding the dictionary

CALD3 uses, in order: `--corpus PATH`; the `CALD3_CORPUS` environment variable;
the folder chosen before; `CALD3/` beside this source tree (when run from a
checkout); the working directory if it is a CALD3 folder or contains one named
`CALD3`. Otherwise it asks for the folder. The folder can be
read-only.

The runtime requires Qt Widgets, WebEngine (including its helper process), PDF,
Multimedia, and a SQLite build with FTS5. PySide6 is pinned in `pyproject.toml`,
with `jeepney` (pure Python) for the optional global shortcut through the
desktop portal.
Headless dependency/window verification can use
`QT_QPA_PLATFORM=offscreen cald-native --smoke-test`.

User data, cache, and corpus selection use the XDG
data, cache, and config directories under `cald-native`, outside the original
distribution. Relative XDG values are ignored. The application can use a read-only
corpus.

To record and verify all original source files:

```sh
cald-native --corpus CALD3 --manifest > /tmp/cald-original.json
cald-native --corpus CALD3 --verify-manifest /tmp/cald-original.json
```

`docs/original-manifest.json` records the supplied source baseline. Verification
exits nonzero for changed, missing, or added original files. No source file is
opened for writing by these commands.

The three missing SMART category pages are reconstructed from their surviving
labels and index records at read time. See
[thesaurus reconstruction](docs/thesaurus-reconstruction.md) for the recovered
content, provenance, and an export command. Hierarchy details absent from the
source are explicitly marked unavailable.

On NixOS, PyPI wheels need their runtime libraries in `LD_LIBRARY_PATH`:
glib, libglvnd, libxkbcommon, fontconfig, freetype, dbus, libxcb, nss, nspr,
libX11, libXcomposite, libXdamage, libXfixes, libXrandr, libXrender, libXtst,
libXi, alsa-lib, libgbm, libxshmfence, libxkbfile, krb5, and libpulseaudio.
PipeWire is optional for the dependency/window check and required for backend
features that use it. The foundation smoke check was run with PySide6 6.10.2,
Python 3.12.14, SQLite 3.53.1, the offscreen Qt platform, and these NixOS
libraries. Real audio and compositor acceptance remain separate checks.

The original dictionary, software, and media remain the supplied local inputs;
application packages must not include them. Cambridge content copyright
Cambridge University Press 2008. Preserve original source acknowledgments.

## Tested environment

Clean installation was checked by building the wheel, installing it with its
dependencies into a new virtual environment, running `cald-native --smoke-test`
(Qt Widgets, WebEngine, PDF, Multimedia and SQLite FTS5) and running GUI tests
against the installed package. The wheel includes the application assets and
none of the CALD3 data; PySide6 supplies Chromium's `QtWebEngineProcess`
helper. Environment: NixOS 26.11, Python 3.12.14, PySide6 6.10.2 with Qt
Multimedia's FFmpeg 7.1.2 backend, SQLite 3.53.1, Hyprland (Wayland) and the
offscreen Qt platform for automated tests. Other distributions with Python 3.12
or later and a desktop session should work; on NixOS, PyPI wheels need the
libraries listed above in `LD_LIBRARY_PATH` (plus `wayland` and the `xcb-util`
libraries for the Wayland and X11 platform plugins).

## Documentation

`docs/` describes the data formats, search, entry rendering, navigation, the
main window, personal data, pronunciation, discovery (SMART, advanced search,
pictures), learning content, desktop integration and help.
