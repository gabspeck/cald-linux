# Proposal

## Why

Lookups in the Python/PySide6 prototype take one to several seconds. Measured on the supplied corpus (2026-11-15), each entry open builds a new corpus reader whose virtual-path map costs about 0.9 s cold (3.4 s under the profiler, 165,390 path normalizations), each search opens a new SQLite connection and rebuilds the 68,559-token vocabulary in Python (about 0.1 s), and the result is a 180–450 KB HTML document loaded as a fresh Chromium navigation. Startup also hashes all 526 MB of original files (1.6 s) before the index can be used. The interface is a Qt Widgets port of the original XUL layout and follows no desktop HIG. Lookup speed and usability are the product's main qualities, so the application is rewritten as a C++ Qt 6/QML application designed around latency budgets and the KDE Human Interface Guidelines.

The prototype never shipped. The rewrite keeps none of its storage formats, file locations, command-line interface or serialization code; it is designed from the current main specs. On 2026-11-21 the user explicitly requested removal of the prototype while the deferred performance and manual release checks remain open.

## What Changes

- Replace the Python prototype in `src/cald_native/` with a C++20 Qt 6 Quick application built with CMake, and delete the prototype by the user's 2026-11-21 request. Retain the native parity inventory and captured search oracle; removal does not imply completion of the remaining release checks.
- Build the interface with Kirigami and follow the KDE HIG: adaptive one- or two-column layout, page-based navigation, system theme, icons, fonts and color scheme, inline and passive feedback in place of modal error dialogs, and all commands reachable from a hamburger menu or menu bar and from the keyboard.
- Render dictionary entries, supplements, SMART pages and advanced-search results natively instead of through a web engine. The web engine is loaded only when help or an exercise is opened, because those pages run original scripts (139 of 192 help pages and the exercise engine).
- Use a memory-mapped binary search index built once per corpus. Lookups, wildcard expansion, alphabetical positioning and spelling suggestions run against it without per-query setup.
- Detect corpus changes at launch from original-file metadata instead of hashing every byte. Full content hashing stays in index builds and manifest verification.
- Add latency budgets for typing, lookup, navigation, audio start and launch on an average x86-64 PC, relaxed limits for low-end x86-64 hardware, and an automated benchmark over the full corpus that fails when a budget is exceeded for either tier. aarch64 compilation and verification are outside this change's scope.
- Design personal-data storage, settings, the index format and the command-line interface from scratch with Qt and KDE conventions.
- Drop import of original Windows CALD3 profiles. Lists, notes, history and settings are created and maintained in the native application; no legacy-profile conversion is offered.
- Implement every behavior in the current main specs, as changed by the delta specs below, and re-verify the parity inventory (`docs/feature-parity.md`, 1,285 verified items, 39 approved exclusions) against the new implementation.

## Capabilities

### New Capabilities
- `responsiveness`: reference and minimum hardware tiers; latency budgets for typing, lookup, entry navigation, audio start and launch; non-blocking interface during indexing and long work; memory ceiling while no web content is open; and an automated benchmark that enforces the budgets.

### Modified Capabilities
- `native-application`: the desktop-interface requirement now requires KDE HIG conformance, system theming and adaptive layouts; new requirements for documented HIG conformance, non-blocking feedback and command discoverability.
- `dictionary-data`: the rebuildable-index requirement defines corpus change detection from original-file metadata at launch, with full hashing reserved for builds and explicit verification.
- `personal-library`: remove the non-destructive legacy-import requirement; native lists, annotations, history and preferences remain supported.

## Impact

- Code: all of `src/cald_native/` (about 6,600 lines of Python), `pyproject.toml` and the 27 pytest modules are removed. A new C++/QML tree with `CMakeLists.txt`, Qt Test and Qt Quick Test suites and a benchmark executable replaces them.
- Dependencies: Qt 6.8 or later (Core, Gui, Quick, QuickControls2, Sql with the SQLite driver, Multimedia, Pdf/PdfQuick, WebEngineQuick, DBus), KDE Frameworks 6 (Kirigami, CoreAddons, Config, DBusAddons, I18n) with extra-cmake-modules, Kirigami Addons, the `org.kde.desktop` Qt Quick style where available, and zlib. PySide6 and jeepney are dropped.
- Data: new index, personal-data and settings files under the XDG locations for application ID `io.gabriels.cald3`. Data written by the prototype is ignored.
- Docs: README, `docs/interface.md`, `docs/search-index.md`, `docs/entry-rendering.md`, `docs/personal-data.md` and the parity evidence (`docs/parity-evidence.json`, `docs/feature-parity.md`) are rewritten for the new implementation; the evidence must cite the new tests. A new `docs/performance.md` defines the hardware tiers, their emulation profiles and the benchmark, and `docs/hig-conformance.md` holds the HIG checklist.
- Desktop integration: desktop entry, launcher actions, single-instance activation and the portal global shortcut are reimplemented in C++ against the existing desktop-integration spec.
