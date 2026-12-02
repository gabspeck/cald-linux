# Full-corpus checks and acceptance

## Qt Quick rewrite checks

The C++ rewrite is in progress. Build and run its current suite with:

```sh
nix develop
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure -j 1
```

The supplied `CALD3/` folder is detected automatically, or configure with
`-DCALD_TEST_CORPUS=/path/to/CALD3`. CTest builds a shared `.cidx` fixture and
passes it to the core and GUI suites. Use the Nix shell for the Qt runtime
paths. Optimized builds and serial tests are needed for timing assertions;
comparable tier measurements are separate (`docs/performance.md`).

Before AppImage integration on 2026-11-16, all 47 native CTest checks passed
in 157.0 seconds on NixOS
with Qt 6.12.0 and Kirigami 6.31.0, using the supplied corpus,
RelWithDebInfo and the offscreen platform. This includes validation of the
installed desktop entry and AppStream metadata after the temporary-install
fixture. The user explicitly deferred the missing project homepage warning:
only `url-homepage-missing` is downgraded to info with
`--override=url-homepage-missing=info`. Other warnings and errors remain
failures. A negative check with a missing AppStream description still failed
with `app-description-required` and exit status 3.

The earlier `CALD_BUILD_GUI=OFF` build also passed all 22 core checks in
45.3 seconds, including the native maintenance tools. That historical count
included ECM's generic AppStream check; packaging validation now belongs to
the GUI installation suite.

### Both dictionaries: suite and walkthrough (2026-11-29 and 11-30)

The full suite ran with `CALD_TEST_CORPUS` and `CALD_TEST_OED` set three
times, once for each form of the supplied OED2 disc (OED2 on CD-ROM 1.13):
the disc image, a folder holding the `OED2.DAT` extracted from it, and that
`OED2.DAT` itself. The image run also set `CALD_TEST_OED_DATA` to the
extracted file, for the content-hash comparison. All 59 checks passed each
time, in 284, 245 and 252 seconds (`QT_QPA_PLATFORM=offscreen`, `-j 1`).
A verbose run showed one skipped case, `PracticeAudioTest`, which runs only
through `tests/audio/practice-session.sh`. These runs found that the OED2
fixture replaced, instead of extending, `tst_lexicon`'s test environment,
so its CALD3 cases skipped whenever `CALD_TEST_OED` was set; with that fixed,
its 25 cases ran and passed for each form, and a second full run with the
image passed all 59 checks in 286 seconds.

`oedwalkthrough` (`tests/qml/oedwalkthrough.cpp`) drives the running window
with both dictionaries configured, on the supplied CALD3 folder and the disc
image, and writes a screenshot per step and a JSON summary. It moves the OED2
source away for the unreachable-source step, so it was given a reflink copy
of the image with an OED2 index built for it in a private cache folder;
the original image and the user's cache were not touched. Screenshots show
dictionary text, so they stay out of the repository:

```sh
XDG_CACHE_HOME=/scratch/cache cald-tool oed-build-index --oed /scratch/oed2.iso
XDG_CACHE_HOME=/scratch/cache QT_QPA_PLATFORM=offscreen \
  build/bin/oedwalkthrough CALD3 /scratch/oed2.iso build/oed-walkthrough
```

| Step | Result | Checked |
| --- | --- | --- |
| CALD3 "run", scrolled to 900 | pass | entry shown |
| Switch to OED2 | pass, 32 ms | title names the Oxford English Dictionary |
| OED2 "acceptably" | pass | IPA "ækˈsɛptəblɪ" in the text |
| Switch back | pass, 68 ms | CALD3 "run" at 900, query "run" |
| A list with a CALD3 and an OED2 item | pass | each row names its dictionary |
| Open the OED2 item ("set v.¹" at A.1.a) from CALD3 | pass, 50 ms | OED2 active, focus on the sense |
| Back | pass, 36 ms | CALD3 "run" |
| "set v.¹" (753 senses) at its last sense | pass, 35 ms | the sense in view |
| The whole of "set v.¹" | pass | 3,908 paragraphs, still at the last sense |
| Full text "Momus" | pass | first result opened with the word highlighted |
| OED2 item with the source moved away | pass | inline message naming the source, Dictionary Settings button, CALD3 entry and list item kept |
| About page | pass | OED2 acknowledgment with disc version 1.13 |

The first runs failed four steps and showed three faults, now fixed with
tests in `tst_dictionaryswitch`:

- Back after a switch went to an earlier page of the same dictionary: the
  page a switch shows again was not the current page of the one history.
  Opening "set v.¹" from CALD3 and going Back showed OED2 "set n.¹" instead
  of CALD3 "run". A switch now records the page it shows.
- A long entry opened at a sense jumped to its head once complete, when the
  window width changed while the first part was shown: the relayout kept a
  paragraph counted from the first part's sense as if it were counted from
  the entry's start.
- The "source cannot be reached" message disappeared within 200 ms: closing
  the lists page changes the entry page's width, and the relayout cleared
  the message. A relayout now keeps it.

A code review of the change then found six more faults, each now covered by a
`tst_dictionaryswitch` test that fails without its fix: replacing or removing
a source cleared and saved an empty history (both dictionaries' rows lost);
replacing the active OED2 source while a long entry was building crashed
(confirmed: a segmentation fault without the fix); a saved history whose
current page's dictionary was not open lost that dictionary's pages at the
next lookup; a search running at a switch delivered its results to the other
dictionary; Back to an unreachable dictionary moved the history position and
dropped a page; and Back across dictionaries forgot the page being left. The
suite (59 checks) and the walkthrough (12 steps) passed again afterwards.
Its eighth finding, a word-list prefetch delaying the next lookup, was
measured (up to 455 ms at the minimum tier for "take") and fixed; the
benchmark now covers it as `oed_lookup_paused` (`docs/performance.md`).

The walkthrough's own first version also moved a symbolic link to the disc,
which leaves the source reachable since the dictionary keeps the canonical
path, and opened the last sense without its scroll target; both are fixed.

### Python prototype removal (2026-11-21)

By explicit user request, `src/cald_native/`, all 27 pytest files and
`pyproject.toml` have been removed. The search golden file, native Qt tests
and Python utilities for inspecting/testing the native package remain.
The README now documents the native build, installation and corpus selection.

A clean export of the staged source built successfully with the locked Nix
development shell, Ninja and RelWithDebInfo, using the external local corpus.
All **48 native CTest checks passed in 161.8 seconds** with
`QT_QPA_PLATFORM=offscreen`. The initial Wayland run passed 47/48 checks;
Hyprland tiling overrode the compact-window geometry assertion. The README
and commands above now explicitly select the offscreen platform.

The README's index-build, smoke-test, manifest and verify-manifest commands
passed against that fresh build; verification reported no added, changed or
missing original files. `nix profile add` also succeeded with a temporary
profile, whose package passed maintenance, isolated GUI startup and
second-instance forwarding with development runtime paths scrubbed.
The user's installed profile and running application were left intact.
Prototype removal supersedes its earlier retention prerequisite, while all
previously deferred performance and manual release checks remain open.

### Entry layout repair (2026-11-21)

The reported `sniping` lookup exposed icon slots narrower than the icons,
section anchors pointing into neighboring paragraphs, and highlight padding
painting across adjacent lines. Icons now get measured nonbreaking slots at
the base font size; their labels retain the smaller font. Point/pixel text
sizes keep their units, inflection labels retain spaces, and section bounds
follow paragraph breaks. Two logical pixels of vertical inset keep text and
icons clear of highlight borders, whose vertical expansion has been removed.

All **48 native CTest checks passed in 342.2 seconds** after the fixes,
including all-corpus entry parsing, maintenance tools, selection/accessibility
and output. The targeted geometry regression passed 12 combinations of font
size/unit and pane width; the pixel-level border check also passed at 2×
display scaling. Light/dark `sniping` screenshots were inspected, followed by
a capture of the rebuilt installed app on the actual Hyprland desktop.
The live `sniping` entry shows separated controls and a border clear of the
preceding SMART link and following Note control. These are functional/visual
checks, not new release performance measurements.

The wrapped native package was rebuilt, checked with isolated settings and
activated through `~/.local/lib/cald3-native`; the application was reopened
on `sniping`. The AppImage was refreshed at the same documented build path
(883,004,376 bytes), with SHA-256
`b052cee4aae61a6e75882534e3b1417ca30bbf7c10dda79327bf5a63a513e695`.
The refreshed image passed payload/metadata inspection and the isolated
desktop launch, maintenance and single-instance forwarding checks.
The previous AppImage content-walkthrough and rewrite release gates remain
open.

### Installed desktop launch repair (2026-11-21)

The earlier plain CMake installation under `~/.local` failed outside the
development shell with `QtQuick.Controls` plugin `qtquickcontrols2plugin`
not found. Its installed launchers now point to the wrapped flake package
through the persistent Nix output link `~/.local/lib/cald3-native`. The user
desktop entry's main and action commands use absolute launcher paths; the
D-Bus service invokes the same wrapped launcher. Previous binaries and
metadata were backed up under
`~/.local/share/cald3-launcher-backups/20261121T094455Z`.

The repaired native installation passed the existing runtime smoke check on
Wayland with development-specific Qt paths removed and isolated user data.
GIO then launched the installed desktop file through a private D-Bus daemon
with the actual service registration: cold activation and a second launch
passed with the same service owner. A temporary copy with
`DBusActivatable=false` also passed the direct `Exec` path with `~/.local/bin`
absent from PATH. Desktop-file validation passed. User settings and personal
data were preserved; these checks do not cover the AppImage content
walkthrough.

### AppImage packaging (2026-11-16)

The `add-appimage-cmake-target` build passed through
`cmake --build build --target appimage`, producing
`build/appimage/CALD3-0.1.0-x86_64.AppImage` (883,004,376 bytes, about
842.1 MiB). Its SHA-256 is
`5245afa2a8654aacda021c2915b429774c3e07a879c2119de3403df5cac3f907`.
The copied image matches the Nix package output. The target leaves the
configured `~/.local` installation untouched. Core-only target listings
contain no `appimage` target; normal configure/build/install do not package.

The image was copied to a path containing spaces and run from an unrelated
working directory with isolated configuration/data/cache and a private
D-Bus session. Development-specific QML, Qt plugin, library and WebEngine
paths were unset. Both ordinary invocation and extract-and-run passed:
index creation against the external corpus, maintenance JSON smoke-test,
explicit index arguments containing spaces, maintenance failure exit status,
GUI startup, QUICKfind forwarding to the same service owner and normal exit.
The desktop run used Wayland and the default OpenGL backend: Intel/Mesa
OpenGL 4.6, Mesa 26.3.0. It did not force software rendering or disable the
WebEngine sandbox. These checks do not exercise a WebEngine view.

The namespace runtime includes a pinned fallback-mount fix and a private
bind-mount union when overlayfs is unavailable, preserving the host graphics
driver closure. Bundled font configuration supplies fonts without host
fontconfig paths. This host's `appimage-run` performs extraction and prints
cache messages before tool output. Its FHS environment also contains a
dangling `/lib32` path reported by the upstream launcher; launch and rendering
still pass. The private test bus intentionally provides no desktop portal.

Payload inspection validated the image's own desktop file and metainfo,
with only the approved missing-homepage diagnostic downgraded to info.
Inspection found the GUI helper, maintenance tool, WebEngine process/data/
locales, Kirigami and PDF imports, SQLite/Wayland/multimedia plugins and
dependency acknowledgments. The application payload excludes the proprietary
corpus, native prototype, local build outputs, indexes, databases, tests and
benchmark executable. Dependency packages can carry their own build support
files; those are distinct from local project build artifacts.

After integration, all **48 native CTest checks passed in 158.1 seconds**,
including the new packaging-driver check. Strict OpenSpec validation passes.
The packaging driver tests cover missing Nix, locked-build failure, paths
containing spaces, repeated invocations and rejecting invalid image output.

**Image interaction walkthrough (2026-11-25):** the developer ran the
packaged chooser and notes persistence walkthrough, audible pronunciation,
study PDF view, and embedded help/exercise interaction with the sandbox left
enabled, and closed task 3.2. No command output or screenshots are recorded
for this manual pass. The rewrite's earlier performance and manual release
gates remain open.

Run the image checks explicitly (they do not build an image during CTest):

```sh
nix shell --inputs-from . nixpkgs#squashfsTools nixpkgs#appstream \
  nixpkgs#desktop-file-utils --command python3 tests/packaging/inspect_image.py \
  build/appimage/CALD3-0.1.0-x86_64.AppImage
dbus-run-session --config-file=tests/data/session-bus.conf -- \
  python3 tests/packaging/image_smoke.py \
  --image build/appimage/CALD3-0.1.0-x86_64.AppImage --corpus CALD3 --desktop
```

Add `--extract-and-run` to the smoke-check command to exercise that mode.

### Functional coverage and remaining release checks

The passing checks include every exercise page and interaction family,
all 69 help topics and their links, native copy/PDF scopes, preview
cancellation, compact windows, single-instance forwarding, mocked global
shortcuts, settings/personal-data persistence, and an actual temporary
installation. The installed launcher starts its GUI helper, owns
`io.gabriels.cald3`, forwards a second invocation and passes the installed
maintenance smoke test. `tst_tool` verifies every inventory ID, the same 39
approved exclusions and the complete native corpus check.

Complete, freshly calibrated runs of both tiers on native Wayland
(2026-11-25) pass every latency budget except the immediate first lookup
(152 ms reference, 327 ms minimum, against 100/200 ms). The minimum-tier
launch misses its 2,000 ms budget by 2 ms. The memory gate fails
on both tiers. The scrolling and interface-event failures recorded on
2026-11-16 now pass. All 50 native CTest checks pass. The user closed task
11.3 on 2026-11-25 with these failures; no release pass is claimed. Details
and reports are in `docs/performance.md`.

The settings tests exercise all modules, form bindings, a fresh-process
settings round trip, and settings across search, direct entry opening,
history and supplements. `tst_lists` verifies the personal-list settings route
and a full list lifecycle across a fresh-process restart. `tst_notes` verifies
note persistence, source meanings, the entry indicator, failed saves and
deletion confirmation. Entry tests read the accessibility text and
hyperlink interfaces and activate a link.

The current Kirigami/desktop-style build logs null-property binding warnings
while destroying configuration pages (`ScrollablePage.qml` and
`ScrollBar.qml`). Page creation, form changes, reopening and lookup pass;
the warnings remain visible in test logs for the manual desktop review.

### Automated AT-SPI walkthrough (2026-11-25)

`tests/accessibility/atspi-walkthrough.sh` checks the application as an
assistive technology receives it, through Qt's real AT-SPI bridge rather
than in-process interfaces. It starts a private D-Bus session with its own
accessibility bus and registry, a headless sway compositor, and the
application on Wayland with accessibility enabled. A pyatspi script then
types with wtype and records `object:state-changed:focused` events, names,
roles and the entry document. The run of 2026-11-25
([`atspi-walkthrough.json`](atspi-walkthrough.json)), with sway 1.12 and
at-spi2-core 2.62, found:

- The search field has focus at launch. Entering `run` opens the entry. The
  document frame is named after the entry and exposes its 26,215 characters
  of text and its 321 links as named children, with no unnamed link.
- F6 cycles from the result row ("run v GO QUICKLY") to the entry document
  and back to the search field. Tab moves through the entry's links in
  reading order (UK, US, Practise, Verb endings, Word building, Extra
  examples, SMART thesaurus, Note, then the next sense), and Shift+Tab goes
  back.
- The press action of a cross-reference ("diarrhoea") opens that entry, and
  Alt+Left returns to "run". The earlier references in the entry (tights,
  wicket, batsman, mast and others) are picture-dictionary references and
  leave the entry in place.
- Two defects were fixed. Kirigami's menu button reached the accessibility
  bus without a name; the application now names it after its tooltip
  ("Open menu"). The entry document had no name before an entry opened; it
  is now "Dictionary entry". `tst_mainwindow` checks the menu button's name.
  A first version of the menu-button fix crashed while pages were being
  destroyed; `tests/audio/practice-session.sh` found the crash, and the final
  version needs no QML context.

Every wtype run connects a new virtual keyboard, so the window briefly loses
and regains keyboard focus. That produces extra focus events for the
previously focused object, which a desktop keyboard does not cause. The
walkthrough does not hear speech: what Orca announces, and in which order,
still needs the manual check below.

Manual screen-reader acceptance is **pending**. Orca is unavailable in the
current environment; automated tests use the offscreen platform. The user
closed tasks 4.5 and 5.7 on 2026-11-25 without this check. On a desktop
with Orca enabled:

1. Launch `build/bin/cald --corpus CALD3`, type `run` and press Enter.
2. Use F6 to visit results and the entry. Check announcements of the current
   word, document name, entry text and link names.
3. Read beyond the first viewport, follow an entry link and use Back. Check
   updated text/links and the restored reading position.
4. Use Tab/Shift+Tab through controls and links. Check visible focus,
   activation and a route back to search.
5. Open settings from the keyboard, change text size and appearance, and
   visit Entry Content and About. Check useful names for every control.
6. Record the date, desktop, Orca/Qt versions and any failures here.

### Real-device practice session (2026-11-25)

`tests/audio/practice-session.sh` runs `tst_practiceaudio` against the real Qt
Multimedia capture and playback on a private PipeWire 1.6.11 server with
WirePlumber, with every hardware monitor disabled. It has a virtual
microphone (a loopback that receives a 440 Hz tone) and virtual speakers,
and does not touch the desktop's audio server or devices. Without the
script the test is skipped. Four consecutive runs on 2026-11-25 passed all
scenarios:

- Test UK and Test US reach the speakers (RMS 3,853 and 2,930 on a 16-bit
  scale, recorded from the speakers' monitor), with one output stream.
- Opening the page opens no capture stream. Record opens exactly one, the
  take contains the microphone's tone (RMS 8,485), Stop releases the stream
  and Listen plays the take at the speakers (RMS 5,398).
- Recording without Stop ends by itself after 10 seconds and releases the
  microphone.
- Going back while recording releases the microphone and leaves no
  `practice-*.wav` in the cache.
- Removing the microphone disables Record and says "No microphone" in place,
  without a dialog. Re-creating it enables Record, and recording works
  again.

Hearing the recordings, the desktop's microphone indicator and a physical
unplug are not covered; they remain in the manual list below.

Manual microphone acceptance for the C++ practice page is **pending**;
the user closed task 7.2 on 2026-11-25 without it. Automated tests use a substitute microphone and a muted output.
With speakers and a microphone connected:

1. Launch `build/bin/cald --corpus CALD3`, look up `abandon` and activate the
   UK and US buttons. Check that each variety is heard and that the second
   stops the first.
2. Set Preferences → Audio → Autoplay to UK, search `abandonment`, and check
   that the run-on's recording plays.
3. Activate the microphone button. Check that no microphone is in use
   (desktop indicator) before Record.
4. Record a word, Stop, Listen; then Test UK and Test US. Check that the take
   and both references are heard.
5. Record without pressing Stop and check that recording ends after ten
   seconds.
6. Record, then go Back while recording. Check that the microphone is
   released and no `practice-*.wav` remains in `~/.cache/cald3`.
7. Disconnect the microphone with the page open, check the message and the
   disabled Record button, reconnect it and record again.
8. Record the date, desktop, audio server, Qt version and any failures here.

## Native full-corpus maintenance check

```sh
build/bin/cald-tool --corpus CALD3 --index build/test-index.cidx \
  full-check build/full-corpus-native.json
build/bin/cald-tool --corpus CALD3 --evidence docs/parity-evidence.json \
  --output docs/feature-parity.md inventory
```

The reviewed report is [`full-corpus-native.json`](full-corpus-native.json).
It records 36,840 native entry documents, 686,822 anchors, no unknown tags,
41,886 reachable headwords, 2,177 SMART categories and 80,250 linked SMART
records, 99 advanced filters, 677 decoded pictures with 1,875 hotspots,
32 study PDFs with 74 pages, 123 exercises with 262 reachable pages and
63 original help topics. Every one of the 1,024 original files has the same
checksum before and after the run.

Raw validation still reports the 34 missing SMART references in the supplied
distribution. The report distinguishes those exact reviewed source gaps
from unexpected errors; there are no unexpected errors. The application
reconstructs the three absent category pages from surviving evidence. The
source-gap catalog cannot exempt other errors or change the original files.

The generated inventory retains all 2,011 source IDs: 1,285 verified,
687 internal and 39 approved exclusions, with no pending/partial/blocked
row. Its native test citations do not replace manual accessibility,
desktop or performance release checks.

The following sections preserve historical Python prototype evidence. The
prototype, its pytest suite and package metadata were removed by explicit
user request on 2026-11-21. These historical commands require an older Git
revision; use the native instructions above for the current tree. They do
not certify parity, manual acceptance or release readiness of the C++ rewrite.

## Historical prototype commands

From the prototype-era repository root and its Python runtime:

```sh
# Full-corpus resolution, rendering and search checks (about one minute).
cald-native --corpus CALD3 --full-check docs/full-corpus-report.json

# Automated tests; the opt-in GUI tests need Chromium's sandbox and a Qt platform.
cald-native --corpus CALD3 --build-index /tmp/cald-search.sqlite
CALD_RUN_GUI=1 CALD_TEST_INDEX=/tmp/cald-search.sqlite python -m pytest -q
```

`--full-check` hashes every original file before and after the run and fails
if any file was added, removed or changed. `docs/full-corpus-report.json` is the
report from the supplied corpus.

## Results on the supplied corpus

| Check | Result |
| --- | --- |
| Original files | 1,024 files, 548 MB; identical before and after |
| Validation | 13 collections, no errors; 376,731 include, 456,423 SMART, 20,359 entry, 12,423 word-building and 247,010 pronunciation references resolve; 3 reconstructed SMART pages |
| Entry rendering | all 36,840 entries render; 767,433 anchors; no unknown tags |
| Headword search | 41,886 headwords searched; 38 return no results as typed queries (below); all 41,886 open from the word list |
| SMART thesaurus | 2,177 categories; 80,250 records, all linked to entries; category `FjE` has no words |
| Advanced search | all 99 filters return results |
| Pictures | 677 pictures, 1,904 hotspots, no unsupported scripts |
| Study pages | 32 PDFs, 74 pages, all open |
| Exercises | 123 exercises, 262 reachable pages, all present |

The 38 headwords without results are words whose spelling contains a hyphen,
apostrophe, parenthesis or digit pattern that the original query rule removes
or joins (for example `aide-mémoire` becomes `aidemémoire`, while the index holds
`aide` and `mémoire`), plus `geddit?`, where `?` is a wildcard. The original
applied the same rule (`search.js`), so it found nothing for them either,
including from its own word list, which searched for the label. Here a word-list
choice whose search finds nothing falls back to entries whose headword is
exactly that label (ignoring markup such as the subscript in `vitamin B12` and
digit separators such as `$64000`/`$64,000`), so all of them open. Typing their
parts (`aide mémoire`) also works. The full list is in the report.

## Cross-feature scenario

`tests/test_acceptance.py` runs one session against the supplied corpus:
follow an entry cross-reference to its sense and back; save that entry to a list
and write a note on it; open the SMART thesaurus from the entry and a word from
it; run a filter-only advanced search and open a result; open a study page from
an entry link; answer and check an exercise; restart and open the saved entry
from the list with its note; and confirm with checksums that the original files
were only read.

## Other automated coverage

`tests/test_gui_integration.py`, `tests/test_exercises.py` and
`tests/test_output.py` cover the main window, compact modes, help, pictures,
audio state, every exercise page and family, and copy/print scopes; their
documents in `docs/` describe what each checks.

## Historical prototype acceptance (prototype task 10.4)

The user accepted task 10.4 on 2026-11-15 without a separate integrated run.
What has hands-on evidence, and what was accepted on automated evidence only:

| Area | Evidence |
| --- | --- |
| Microphone and playback | Real session on Hyprland/Wayland with PipeWire (`docs/pronunciation.md`) |
| Wayland session | Hyprland 0.57.1: main window, Study and Exercises windows, QUICKfind, the portal global shortcut and clipboard lookup while unfocused (`docs/desktop.md`) |
| X11 session | Not run; automated tests only (offscreen platform) |
| Keyboard and accessibility | Automated focus order, F6, accessible names and keyboard lookup; no keyboard-only or screen-reader session |
| Appearance and scaling | Automated palette and text-size checks. Known failure on NixOS with the PyPI PySide6: the session's qt5ct/qt6ct theme plugin cannot load, so "System" appearance is Qt's default light Fusion rather than the desktop theme |
| Printing | Preview, cancellation and PDF output automated; no real printer |
| Offline | No network access by design and blocked in web views; no network-isolated run |

