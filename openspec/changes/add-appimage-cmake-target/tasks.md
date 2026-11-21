# Tasks

## 1. Native package and image payload

- [x] 1.1 Add the filtered native Nix package with version derived from CMake and explicit Qt/Kirigami/plugin/resource wrapping; verify `nix build .#cald3` succeeds and its installed launcher and maintenance tool run without development-shell Qt paths.
- [x] 1.2 Lock the AppImage bundler input and expose the image package with the `--tool` entrypoint and application metadata; verify `nix build .#appimage`, executable output, argument/exit-status preservation, metadata validation and inspection of required runtime files and excluded local/build data.
- [x] 1.3 Document the locked release-build and tracked-working-tree source contract, runtime prerequisites and NixOS-only scope in `docs/desktop.md`; verify the documented direct package/image commands match the implemented outputs.

## 2. CMake packaging target

- [x] 2.1 Add the lazy GUI/x86-64 `appimage` target and packaging driver with build-local staging, locked-input invocation, atomic output copy and actionable failures; verify the target produces the versioned executable image without changing the configured install prefix, while ordinary and core-only builds do not invoke packaging.
- [x] 2.2 Add focused driver checks for missing Nix, packaging failure after an existing output, paths/arguments containing spaces and failed-output cleanup; verify these checks pass and that a second explicit invocation re-evaluates the working tree without stale-success reporting.
- [x] 2.3 Document the CMake target, output path, launch commands, extract-and-run fallback and maintenance dispatch in `docs/desktop.md` and the native README introduction; verify the commands run as written.

## 3. Image acceptance and regression checks

- [x] 3.1 Add and run an actual-image integration check from a moved path containing spaces with isolated XDG state, scrubbed development paths and a private D-Bus session; verify extract-and-run, maintenance smoke-test against the external corpus/index, GUI startup and second-instance forwarding, then record results in `docs/acceptance.md`.
- [ ] 3.2 Verify the image on the current desktop with its default renderer and unchanged WebEngine sandbox policy, including chooser/lookup, note persistence, pronunciation, study PDF and embedded help/exercise runtime paths; record actual evidence and any unresolved checks in `docs/acceptance.md` without claiming them passed.
- [x] 3.3 Run the existing native functional suite and strict OpenSpec validation after packaging integration; verify they pass, source/install behavior stays intact and the rewrite's deferred release gates remain open.

## Workflow follow-up

- Implementation evidence (2026-11-16): 8/9 tasks complete. The CMake target produces an 883,004,376-byte image; payload/metadata inspection, moved-path maintenance and D-Bus checks, ordinary and extract-and-run Wayland/OpenGL launches, all 48 native CTest checks and strict OpenSpec validation pass. See `docs/acceptance.md` for commands and evidence.
- Task 3.2 remains open for the packaged chooser/notes/audio/PDF/help/exercise interaction walkthrough. Default rendering and lookup/QUICKfind launch are verified; source-tree feature tests and image file presence do not substitute for the remaining image interactions.
- Keep `rewrite-qt6-qml-cpp` manual/performance deferrals and the missing-homepage exception unchanged.
- Do not archive or publish the image as part of implementation; review the packaging evidence first.
