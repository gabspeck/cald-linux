# Design

## Context

See `proposal.md` for motivation. The user selected the current x86-64 NixOS setup only. The repository already has CMake install rules and a pinned Nix development shell, but no Nix package output or AppImage target. Installed `cald` resolves its GUI helper relative to its own binary directory; ECM currently places that helper under `lib/libexec`. The helper imports compiled project QML plus external Qt/Kirigami modules and starts QtWebEngine lazily. Personal data requires the SQLite driver; audio uses QtMultimedia.

`tests/qml/tst_installed.cpp` verifies installed launch, D-Bus ownership, second-instance forwarding and maintenance smoke-test, but inherits development-shell paths. Packaging acceptance must remove that dependency. The active rewrite change explicitly excluded distribution packaging; this separate change adds it without editing that change's remaining acceptance gates.

## Goals / Non-Goals

**Goals:**

- Reuse the existing native install contract inside a Nix derivation and capture runtime references explicitly.
- Give developers one opt-in CMake target and a copied, executable image at a predictable build-local path.
- Verify packaging separately from the application's deferred release performance and manual accessibility work.

**Non-Goals:**

- Reusing arbitrary outer-build binaries or honoring its install prefix inside the image. Packaging performs a separate locked release build of the current tracked working tree.
- General Linux portability, aarch64, host system reconfiguration, automatic desktop registration or a publishing pipeline.
- Changing the application's persistent paths, lookup semantics, default rendering backend or WebEngine sandbox policy.

## Decisions

### 1. Use a locked Nix package and closure-aware bundler

Expose `packages.x86_64-linux.cald3` and `packages.x86_64-linux.appimage`. Add `nix-appimage` as a locked flake input and use its `lib.x86_64-linux.mkAppImage` interface. This fits the selected NixOS scope and retains Nix runtime paths inside the bundle. Upstream documents its namespace-based runtime and the cross-distribution graphics limitation; those are reasons to retain the user's narrow compatibility boundary ([upstream documentation](https://github.com/ralismark/nix-appimage)).

The ordinary package uses the existing CMake install rules with testing disabled and builds the installed targets. Its source filter includes only necessary project/build/packaging files, excluding the original corpus, Python prototype, user data and generated directories. Parse the version from the project's CMake declaration instead of maintaining a second version constant. Use the local Git flake so tracked uncommitted edits are included; document that newly introduced source files must be tracked. Never silently build a clean HEAD snapshot instead of the working tree.

Alternative: linuxdeploy plus its Qt plugin and a separate non-Nix build baseline. That would introduce cross-distribution work the user explicitly excluded. A thin image that merely points at `~/.local/bin/cald` would retain the original runtime problem and is rejected.

### 2. Wrap the native payload and a small image entrypoint

Use the nixpkgs Qt wrapping support plus explicit runtime references for external QML imports, platform/image/SQL/multimedia plugins, WebEngine helper/resources/locales, icons and color schemes. Include the application's required dependency notices. Verify the actual helper location rather than assuming top-level `libexec`.

A small separate entrypoint named `cald` executes the wrapped native launcher, or dispatches a leading `--tool` to the wrapped `cald-tool`. It passes the remaining argument vector and exit status unchanged. This avoids adding image-specific options to application code. The entrypoint package carries the desktop file and icon so the bundler can discover them. Its references retain the complete native package, including the maintenance binary and helper, in the closure.

Explicitly inspect the resulting image metadata and runtime contents. Upstream's packaging interface accepts a program and image name and constructs the image from its referenced store closure ([bundler source](https://github.com/ralismark/nix-appimage/blob/main/mkAppImage.nix)); a successful bundler exit alone is insufficient acceptance evidence.

Alternative: copy development-shell environment variables verbatim into a generic shell launcher. That risks relying on unrelated store objects and misses dynamically loaded resources. Instead, wrapper references must make those dependencies part of the packaged closure.

### 3. Keep CMake orchestration lazy and independent

Implementation note (2026-11-16): the locked bundler's fallback bind mount
uses `AppDir/nix` as the source for `/nix/store`, producing a misplaced
`/nix/store/store` when the overlay fails under this host's `appimage-run`
environment. Apply a one-line pinned-source patch to bind `AppDir/nix/store`
instead. An image-only bind mount then hides the host's graphics-driver
closures and prevents OpenGL initialization. When overlayfs is unavailable,
construct the same union with private bind mounts: bundled store entries
first, followed by host entries absent from the bundle. Destinations live
only in AppRun's private tmpfs; the host store is not modified. Include a
bundled font configuration and fonts as well. The image entrypoint also
consumes an extract-and-run flag when the host interpreter forwards it after
extraction. Actual-image validation covers these paths; host configuration
and the default rendering backend remain unchanged.

Register `appimage` only for GUI-enabled x86-64 Linux configurations. A CMake driver invoked by that target finds Nix at invocation time, builds the flake's image output with lock-file updates disabled, and copies the result through a temporary file to `<binary-dir>/appimage/CALD3-<version>-x86_64.AppImage`. It reports the absolute destination. Keep the Nix result link and temporary work under that same build-local directory.

The custom target is not part of `ALL` or installation, and no Nix evaluation or download runs during ordinary configuration/build/install. Packaging never calls install against the user's prefix. The inner Nix build cannot recursively invoke `appimage` because the target is opt-in. Each explicit invocation re-evaluates current tracked sources; Nix supplies the build cache. A failed invocation removes its temporary output, returns failure and labels any prior image as a previous result, not a fresh success.

Alternative: attach packaging to the default build or require packaging tools at configure time. Both would burden normal development and core-only builds.

### 4. Preserve external data and desktop identity

The entrypoint retains `--corpus`, environment/settings discovery and the existing XDG user-data paths. Packaging neither mounts the corpus read-only nor copies it: the user supplies an ordinary external directory. The image's metadata uses `io.gabriels.cald3`. Validate desktop/metainfo with the existing tag-specific homepage exception. Packaging does not install its internal D-Bus service file into the host or register an ephemeral mount path there; running instances continue to own and forward through the ordinary session-bus name.

### 5. Validate the produced image outside the development environment

Add packaging-focused checks for opt-in behavior, missing-Nix/failing-build diagnostics, argument quoting, failed-copy cleanup and output reporting. Inspect the image for required payload/metadata and absence of corpus, databases, indexes and benchmark/test executables. Run the actual moved image from a path containing spaces with isolated XDG data, a private D-Bus session and development-specific Qt/QML/plugin paths unset. Verify `--tool` smoke-test, successful GUI loading and second-instance forwarding. Reuse the installed-test lifecycle where practical, including safe cleanup of only the test instance.

Exercise runtime families through package probes and/or a recorded desktop walkthrough: personal notes, pronunciation playback, PDF and embedded help/exercise content. Record evidence honestly; missing desktop evidence remains open. Include a normal session launch on this host without forcing software rendering or disabling the Chromium sandbox.

The image runtime's extract-and-run mode is the fallback when FUSE is unavailable ([AppImage runtime documentation](https://docs.appimage.org/user-guide/troubleshooting/fuse.html)). Test that mode explicitly and document the namespace prerequisite; do not modify the user's NixOS configuration.

## Risks / Trade-offs

- [Large QtWebEngine/KDE runtime closure] → Inspect closure contents and image size, exclude build-only outputs, and record the size without inventing a new performance budget.
- [Host graphics paths or helpers unavailable inside the image namespace] → Include required runtime references and verify the default desktop backend on the selected host; packaging is not accepted solely on an offscreen launch.
- [FUSE or unprivileged namespaces unavailable] → Test extract-and-run, document prerequisites and report host restrictions without automatic system changes.
- [Ambient development paths hide missing imports] → Scrub those paths in image tests and move the artifact outside the build tree.
- [New untracked files omitted by Git-backed flakes] → Document the tracked-source contract and diagnose missing required packaging inputs; do not use an unfiltered `path:` snapshot that copies `CALD3/`.
- [Packaging mistaken for release completion] → Preserve existing deferred gates and label package evidence separately.

## Migration Plan

Add the package and image outputs, then the lazy CMake target, verification and documentation. The existing user installation remains usable throughout. Rollback removes the new packaging integration and build-local output without migrating or deleting user data.
