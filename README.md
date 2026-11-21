# CALD3 Native

Offline Linux reader for a locally supplied Cambridge Advanced Learner's
Dictionary, third edition. The application uses C++20, Qt 6 Quick and KDE
Kirigami, reads the original files in place, and needs no Wine or Windows
components. Dictionary entries render natively; help and exercises use
Qt WebEngine, and study pages use Qt PDF.

You need your own CALD3 folder containing `cald3.data` and `chrome`. No
dictionary, media or original software is included in application packages.
The local development copy belongs in the ignored `CALD3/` directory; the
application never writes to it. Cambridge content copyright Cambridge
University Press 2008; preserve the original source acknowledgments.

## Build and test

The locked Nix flake supplies CMake, Ninja, Qt and KDE dependencies for
x86-64 Linux. With Nix flakes enabled, run from this checkout:

```sh
nix develop
export CALD_CORPUS="$PWD/CALD3"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCALD_TEST_CORPUS="$CALD_CORPUS"
cmake --build build --parallel 4
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure -j 1
```

Set `CALD_CORPUS` to your actual corpus path if it lives elsewhere. CTest
builds its own search index. Without a corpus, full-corpus checks are skipped;
this does not constitute a full test pass. Optimized builds and serial tests
are needed for timing assertions.

Launch the development build inside the same shell:

```sh
./build/bin/cald --corpus "$CALD_CORPUS" --lookup dictionary
```

Outside Nix, provide CMake ≥ 3.25, a C++20 compiler, extra-cmake-modules,
Qt ≥ 6.8 (Core, Gui, Widgets, PrintSupport, Quick, QuickControls2, Sql with
SQLite, Multimedia, Pdf, PdfQuick, WebEngineQuick, DBus, Test and QuickTest),
KDE Frameworks ≥ 6.8 (Kirigami, CoreAddons, Config, DBusAddons, I18n,
ColorScheme and WindowSystem), Kirigami Addons ≥ 1.3, and zlib. Breeze icons
and the KDE Qt Quick desktop style provide the desktop appearance. Configure,
build and test with the CMake commands above after supplying those dependencies.

## Install on NixOS

For a fresh user-profile installation from this checkout:

```sh
nix profile add .#cald3
cald --corpus /absolute/path/to/CALD3
```

The wrapped package supplies Qt plugin, QML and WebEngine paths for desktop
launches. It installs the application-menu entry, QUICKfind and clipboard
actions, and D-Bus activation. Existing manual launchers can override profile
entries; see [desktop installation](docs/desktop.md#installation), including
the update command for this machine's existing installation.

For a conventional CMake installation, use `cmake --install build --prefix /your/prefix`
after building. On NixOS, that plain output needs the development shell's
runtime paths; use the wrapped package for desktop launches.

## AppImage on this NixOS setup

From a configured GUI build, with Nix available:

```sh
cmake --build build --target appimage
./build/appimage/CALD3-0.1.0-x86_64.AppImage --corpus /absolute/path/to/CALD3
```

The target builds a separate locked release package with its Qt/Kirigami
runtime. It targets this x86-64 NixOS setup; other distributions have not
been targeted. It requires unprivileged user namespaces and host graphics
and audio. See [AppImage usage](docs/desktop.md#appimage-on-this-nixos-setup)
for extraction, maintenance commands and packaging checks.

## Dictionary and personal data

Corpus selection uses `--corpus DIR`, then `CALD_CORPUS`, then the saved
folder; otherwise the window offers a folder chooser. First launch builds
a disposable search index with progress and cancellation. The corpus can be
read-only. Lists, notes, history and settings live separately in standard XDG
locations; see [personal data](docs/personal-data.md). Data from the removed
Python prototype is not migrated.

Maintenance tools can build an index and verify lookup without the GUI:

```sh
./build/bin/cald-tool --corpus "$CALD_CORPUS" build-index --output build/manual.cidx
./build/bin/cald-tool --corpus "$CALD_CORPUS" smoke-test --index build/manual.cidx
./build/bin/cald-tool --corpus "$CALD_CORPUS" manifest > build/original-manifest.json
./build/bin/cald-tool --corpus "$CALD_CORPUS" verify-manifest build/original-manifest.json
```

## Tested environment and status

The native application and packaging have been checked on x86-64 NixOS 26.11,
Hyprland/Wayland, Qt 6.12.0 and Kirigami 6.31.0. Automated GUI checks use the
offscreen platform; the installed application was also checked on the desktop.
The Python application, its pytest suite and package metadata have been removed.
Python remains only in optional native packaging inspection/smoke utilities.

Functional tests do not establish release readiness. Memory and minimum-tier
scrolling/interface-event failures, manual Orca/microphone/HIG reviews, and the
AppImage content walkthrough remain open. The AppStream homepage warning is
explicitly deferred. Evidence and remaining checks are recorded in
[acceptance](docs/acceptance.md), [performance](docs/performance.md),
[feature parity](docs/feature-parity.md) and [HIG conformance](docs/hig-conformance.md).

The remaining [documentation](docs/) describes the corpus formats, search,
entry rendering, pronunciation, discovery, learning content and desktop use.
