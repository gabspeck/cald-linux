# Proposal

## Why

The native application installs successfully, but its Qt and Kirigami runtime currently comes from `nix develop`. A CMake packaging target should produce one executable AppImage that launches on the user's current x86-64 NixOS desktop without that development shell.

## What Changes

- Add an explicit `appimage` target, invoked as `cmake --build build --target appimage`, producing `build/appimage/CALD3-<version>-x86_64.AppImage`.
- Add a wrapped native Nix package and a locked AppImage bundler input. Package the current tracked working-tree sources in a separate Nix build, including the application, maintenance tool, desktop metadata and runtime dependencies.
- Make the image work from a normal desktop shell with its own Qt/QML/plugin/resource paths, preserving command forwarding, corpus selection and existing user-data locations.
- Keep the proprietary corpus, search caches, personal data, tests and benchmark executables out of the application payload; include dependency notices needed for bundled software.
- Verify the actual image outside the development shell and document build, launch and host prerequisites.
- Limit support to this x86-64 NixOS setup, as explicitly selected by the user. Cross-distribution support, other architectures, publishing, signing and automatic desktop installation are outside this change.

## Capabilities

### New Capabilities

- `appimage-distribution`: Opt-in creation and validation of a runnable native AppImage for the supported NixOS desktop, including runtime closure, metadata, user arguments and external corpus handling.

### Modified Capabilities

None. The existing `native-application` installation requirement remains valid; this adds another distribution format without changing lookup or desktop-integration semantics.

## Impact

- Build configuration: `CMakeLists.txt`, a dedicated CMake packaging module/driver, `flake.nix`, `flake.lock` and a native package expression.
- Packaging: a small image entrypoint, explicit metadata handling and dependency-closure inspection. The ordinary CMake install path remains available.
- Validation and docs: package smoke/integration checks, `docs/desktop.md`, `docs/acceptance.md` and the native README introduction.
- Depends on the committed C++/QML implementation from `rewrite-qt6-qml-cpp`. That change's deferred manual/performance gates and homepage-warning exception remain unchanged; producing an AppImage does not declare a release pass.
