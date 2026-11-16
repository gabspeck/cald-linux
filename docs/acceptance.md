# Full-corpus checks and acceptance

## Qt Quick rewrite checks

The C++ rewrite is in progress. Build and run its current suite with:

```sh
nix develop
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
ctest --test-dir build --output-on-failure -j 1
```

The supplied `CALD3/` folder is detected automatically, or configure with
`-DCALD_TEST_CORPUS=/path/to/CALD3`. CTest builds a shared `.cidx` fixture and
passes it to the core and GUI suites. Use the Nix shell for the Qt runtime
paths. Optimized builds and serial tests are needed for timing assertions;
comparable tier measurements are separate (`docs/performance.md`).

On 2026-11-16, all 47 native CTest checks passed in 157.0 seconds on NixOS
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

The passing checks include every exercise page and interaction family,
all 69 help topics and their links, native copy/PDF scopes, preview
cancellation, compact windows, single-instance forwarding, mocked global
shortcuts, settings/personal-data persistence, and an actual temporary
installation. The installed launcher starts its GUI helper, owns
`io.gabriels.cald3`, forwards a second invocation and passes the installed
maintenance smoke test. `tst_tool` verifies every inventory ID, the same 39
approved exclusions and the complete native corpus check.

Both calibrated tiers pass the launcher command target: 65.5 ms reference
and 168.9 ms minimum at the 95th percentile, against 300 ms. These are
filtered command measurements, not complete release benchmark runs. The
memory failure remains deferred by user decision; the memory and release
gates are still open. See `docs/performance.md`.

The newly added native minimum-tier interaction checks expose two further
failures: 99th-percentile scrolling is 17.06 ms against 16.67 ms, and the
longest interface event is 109.7 ms against 100 ms. Their treatment is
explicitly deferred by the user on 2026-11-16, in addition to memory. Their
budgets and release gates remain unchanged.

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

Manual screen-reader acceptance is **pending**. Orca is unavailable in the
current environment; automated tests use the offscreen platform. Tasks 4.5
and 5.7 remain open until their manual checks have evidence. On a desktop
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

Manual microphone acceptance for the C++ practice page (task 7.2) is
**pending**. Automated tests use a substitute microphone and a muted output.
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

The following sections preserve Python prototype evidence. They do not
certify parity, manual acceptance or release readiness of the C++ rewrite.

## Reproducible commands

From the repository root, with the runtime from the README:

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

