# appimage-distribution Specification

## Purpose

Provide an explicit build command that produces a runnable native AppImage for the supported x86-64 NixOS desktop, with its runtime dependencies and application metadata, while keeping dictionary content and user data external.

## Requirements

### Requirement: Explicit AppImage build target
GUI-enabled x86-64 Linux builds SHALL expose an opt-in `appimage` CMake target producing an executable `appimage/CALD3-<version>-x86_64.AppImage` under the selected build directory. Ordinary configure, build and install operations SHALL NOT build the image or fetch packaging tools.

#### Scenario: Build the image on demand
- **WHEN** the developer runs `cmake --build build --target appimage`
- **THEN** the target builds the package from the current tracked working-tree sources and reports the versioned output path
- **AND** it leaves the user's install prefix untouched

#### Scenario: Ordinary development build
- **WHEN** the developer configures, builds or installs the application without requesting `appimage`
- **THEN** those operations do not invoke the AppImage packaging toolchain

### Requirement: Packaging failure reporting
The packaging target MUST fail with an actionable diagnostic when its build prerequisites are missing or packaging fails. It MUST NOT report a stale or partially written image as a new successful result. Unsupported architectures and core-only configurations SHALL NOT expose a working image target.

#### Scenario: Missing packaging prerequisite
- **WHEN** the developer requests an image without a usable Nix executable or with an unavailable locked input
- **THEN** packaging exits nonzero and identifies the failed prerequisite
- **AND** the ordinary application build remains usable

#### Scenario: Failure after an earlier successful build
- **WHEN** image production fails after a prior image exists
- **THEN** the target exits nonzero and does not present the prior image as the output of the failed invocation

### Requirement: Launch without the development shell
The image SHALL launch on the documented current x86-64 NixOS desktop from a normal user session without `nix develop`, custom Qt environment variables, the source tree or a user-installed CALD binary. Documented host graphics, session and image-runtime facilities remain prerequisites. Other distributions and architectures are outside the compatibility contract.

#### Scenario: Move and launch the image
- **WHEN** the user copies the image to a directory containing spaces and launches it from an unrelated working directory without development-shell Qt paths
- **THEN** the native interface opens with usable icons and a working corpus chooser or dictionary view

#### Scenario: Launch without FUSE
- **WHEN** the user invokes the documented extract-and-run mode on a host with the required namespace support but no usable FUSE mount
- **THEN** the packaged application starts through that mode

### Requirement: Runtime and metadata completeness
The image MUST contain the application launcher, GUI helper, maintenance tool and runtime dependencies needed for QML, personal-data storage, audio, PDF and embedded help/exercises. It SHALL carry desktop and AppStream metadata and its icon under application ID `io.gabriels.cald3`, plus bundled dependency notices. Source/build-tree paths MUST NOT supply runtime resources.

#### Scenario: Exercise packaged content paths
- **WHEN** the user opens an entry, creates a personal note, plays a pronunciation, opens a study PDF and opens embedded help or an exercise through the image
- **THEN** those features find their packaged runtime components without missing-module, SQL-driver, multimedia-backend or WebEngine-resource errors

#### Scenario: Inspect image metadata
- **WHEN** the built image is inspected
- **THEN** its desktop file, icon and metainfo identify `io.gabriels.cald3`
- **AND** validation preserves only the already approved missing-homepage diagnostic exception

### Requirement: Preserved commands and maintenance access
The image SHALL forward normal application arguments unchanged, including `--corpus`, `--lookup`, `--clipboard` and `--quickfind`, and retain the `io.gabriels.cald3` single-instance service. A leading image-level `--tool` argument SHALL invoke the packaged maintenance tool with the remaining arguments and preserve its exit status.

#### Scenario: Forward a second invocation
- **WHEN** one image instance is running and a second image invocation requests `--lookup cat --quickfind`
- **THEN** the request reaches the same service owner without a second main application process

#### Scenario: Run the maintenance smoke test
- **WHEN** the user runs the image with `--tool --corpus DIR --index FILE smoke-test` against a valid external corpus and index
- **THEN** it returns the maintenance JSON report with `ok: true` and exit status zero

### Requirement: External corpus and persistent user data
The image MUST exclude the proprietary CALD3 corpus, generated indexes, personal databases, local settings and build/test artifacts from its payload. Corpus selection SHALL retain existing behavior and personal data SHALL use the same writable user locations as the installed native application, outside the read-only image.

#### Scenario: Package a checkout containing local data
- **WHEN** an image is built from a checkout that also contains `CALD3/`, build directories and local caches
- **THEN** those local files are absent from the image and its packaged application closure

#### Scenario: First launch and later restart
- **WHEN** the user launches without a corpus, selects an external corpus, saves a note and restarts the image
- **THEN** the chooser and index lifecycle work normally and the saved note persists outside the image

### Requirement: Documented package verification
The project SHALL document the build command, artifact location, NixOS support boundary, host prerequisites, normal and extract-and-run launch commands, maintenance dispatch and actual package verification results. Missing verification evidence MUST remain explicitly pending.

#### Scenario: Follow the packaging instructions
- **WHEN** the developer follows the documented packaging and verification commands
- **THEN** they can locate the image, launch it outside the development shell and distinguish passing checks from unresolved acceptance work
