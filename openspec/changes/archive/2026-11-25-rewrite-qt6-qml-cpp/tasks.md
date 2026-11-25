# Tasks

Every task below that verifies with `cald-bench` passes only when the stated budget holds for the emulated reference tier and twice that budget holds for the emulated minimum tier.

## 1. Foundation

- [x] 1.1 Add the top-level `CMakeLists.txt` with ECM, Qt ≥ 6.8 (Core, Gui, Widgets, Quick, QuickControls2, Sql, Multimedia, Pdf, PdfQuick, WebEngineQuick, DBus, Test, QuickTest), KF6 (Kirigami, CoreAddons, Config, DBusAddons, I18n), Kirigami Addons and zlib, the application ID `io.gabriels.cald3` in one CMake variable, and the `src/core`, `src/app`, `src/qml`, `src/tool`, `tests`, `bench` targets; verify `cmake -B build && cmake --build build` succeeds with empty targets
- [x] 1.2 Add a Nix development shell (`flake.nix` or `shell.nix`) providing the toolchain and every dependency above; verify the build in 1.1 succeeds from a clean checkout inside it
- [x] 1.3 Create the `io.gabriels.cald3` QML module compiled with qmlcachegen/qmlsc and a minimal `Kirigami.ApplicationWindow` launched by `cald`; verify the build reports no qmlsc fallbacks to the interpreter and the window opens under `QT_QPA_PLATFORM=offscreen`
- [x] 1.4 Add the debug-build interface-thread watchdog that logs any event or timer over 50 ms with its type and receiver; verify with a Qt Test that injects a 60 ms timer and expects one log record
- [x] 1.5 Add `cald-bench` with the measurement core (event post to `frameSwapped` of the frame showing the result, private memory from `/proc/self/smaps_rollup`, JSON report, non-zero exit on failed budget, "not comparable" labelling for partial corpus, stale index or unlabelled tier) and a placeholder launch budget; verify it runs against the skeleton window and fails when the budget is set below the measured value
- [x] 1.6 Add tier emulation to `cald-bench --tier reference|minimum`: re-execution inside a delegated `systemd-run --user --scope` with `MemoryMax` on its slice, CPU affinity, a per-thread `cpu.max` in threaded cgroups (5 ms period), the calibration workload and quota search, page-cache dropping for cold runs, a 60 Hz frame target, and tier and calibration labels in the report; verify that after calibration the workload's time is within 5% of each tier's target and that a run without the scope is labelled unconstrained
- [x] 1.7 Write `docs/performance.md` with both tier definitions, the published single-thread scores and resulting calibration targets, the calibration date, the development machine (Intel Core Ultra 7 356H, 30 GB, NVMe, NixOS 26.11, Hyprland), the budget table for both tiers and how to run `cald-bench`; verify the documented commands run as written
- [x] 1.8 Remove the abandoned aarch64 Nix shell outputs, cross-compilation toolchain and CMake/CTest presets, QEMU-specific test support, and aarch64 verification claims in `docs/performance.md`; document x86-64 as the required architecture and verify the native application and core-only builds and their tests still pass

## 2. Corpus reader

- [x] 2.1 Implement memory-mapped table reading from `config.cft`/`config.cff` with bounds-checked field accessors for UBYTE, USHORT, U24, ULONG, DATA and LINK fields; verify with Qt Test synthetic fixtures for record 0, records 255/256, the last record, empty and out-of-range LINK ranges
- [x] 2.2 Implement compressed columns (`.tdz` catalog, binary-searched block starts, zlib inflate, per-thread LRU block cache, all length checks from `docs/data-format.md`); verify synthetic tests for truncated, overlong, trailing and mis-sized blocks and a full-corpus test that inflates every block of all 13 collections
- [x] 2.3 Implement virtual file systems for all 13 collections, including the trailing-zero separator rule, nested help ZIP and corpus-root containment after symlink resolution; verify full-corpus tests for first and last resources of each collection and a synthetic escape test that is refused
- [x] 2.4 Implement corpus folder discovery (`--corpus`, `CALD_CORPUS`, saved folder, chooser) and the metadata identity (sorted path, size, mtime ns, SHA-256); verify tests that a touched file changes the identity and that computing it reads no file contents
- [x] 2.5 Implement `cald-tool manifest`, `verify-manifest` and `validate [--resource-manifest]` with collection counts, byte totals, block counts and known XML cross-reference counts; verify `validate` reproduces the counts in `docs/validation-baseline.json` (443,494 resources, 838,108,601 bytes, 12,556 blocks, 34 resources with unresolved IID/KJAA/F+B references) and exits non-zero on a truncated synthetic archive
- [x] 2.6 Update `docs/data-format.md` for the new reader and tool commands; verify every documented command runs as written

## 3. Search index and query engine

- [x] 3.1 Capture `tests/data/search-golden.json` from the prototype for the fixed query set (about 2,000 queries: words, inflections, phrases, wildcards, operators, malformed expressions, SMART codes, advanced filter tokens) as source IDs in result order; verify the file loads and covers every query class listed in `docs/search-index.md`
- [x] 3.2 Define the `.cidx` format (header, section table with CRC-32, string pool, headwords, per-collection vocabulary, delta-varint postings with structures and positions, records, entries, anchors, source URLs, virtual-path hash tables) and implement the builder with a verified temporary file and atomic rename, `QLockFile`, progress callbacks and cancellation; verify a test that a cancelled build leaves the previous index intact and a full-corpus build matches the row counts in `docs/search-index.md`
- [x] 3.3 Implement the index reader (map, check magic, version, size and metadata identity, no section checksumming) and switch corpus path resolution to the stored hash tables; verify a test that opening the full index takes under 10 ms and resolves every entry path
- [x] 3.4 Implement normalization, the query parser and evaluation (terms, `&`, `|`, quoted adjacency, `*`, `?`, SMART case sensitivity, query errors) with source-order results and the original deduplication rule; verify every query in the golden file returns identical IDs in identical order and malformed queries return the documented errors
- [x] 3.5 Implement alphabetical positioning, exact-headword fallback for untypeable labels and bounded Damerau-Levenshtein spelling suggestions; verify tests for homograph positioning, labels such as `aide-mémoire` and `$64000`, and suggestions for ten misspellings, each under 5 ms
- [x] 3.6 Implement the lookup thread with generation-based cancellation and stale-result suppression, and the index lifecycle (identity check at launch, background build with progress and cancel, rebuild on identity or format change, deletion of obsolete index files); verify tests that a superseded `*ing` query never replaces `look` and that a corpus identity change triggers a rebuild while personal data is untouched
- [x] 3.7 Add `cald-tool build-index [--force]`, extend `cald-bench` with query-only timings for the benchmark set, and rewrite `docs/search-index.md` for the new format; verify the benchmark shows 95th-percentile query evaluation under 10 ms for non-wildcard queries and under 50 ms for wildcards

## 4. Entry rendering

- [x] 4.1 Spike: build the five largest entries on the lookup thread and show them through a minimal `EntryView` using `QSGTextNode` with viewport culling; record build, layout and first-frame times in `docs/entry-rendering.md` and choose the rendering path (chosen: own paragraph model with progressive `QTextLayout`, after `QTextDocument` measured over budget); verify the chosen path shows each of the five entries within 50 ms of the request in `cald-bench`
- [x] 4.2 Implement the entry builder (QXmlStreamReader, include resolution with cycle and depth limits, refusal of executable tags, style table from theme palette, font and text size, anchors, `cald:` hrefs through the ported action parser, inline icons and thumbnails, display-preference filtering, collapsed supplements); verify a full-corpus test that renders all 36,840 entries with zero unknown tags and that hidden preferences remove their content
- [x] 4.3 Implement `EntryView` scrolling to a sense or a saved offset, focus and context outlines matching the original result selection, relayout on width, theme and text-size change on the lookup thread without blocking; verify GUI tests for opening at a matching sense, restoring a scroll offset, and live color-scheme switching without reload
- [x] 4.4 Implement selection across the whole entry, copy, double-click word lookup, Tab/Shift+Tab link focus with a visible frame, Enter activation and the context menu; verify GUI tests that copy contains only the selected text, double-click looks up the word under the pointer, and F6 leaves the entry without a focus trap
- [x] 4.5 Implement `QAccessibleInterface` for `EntryView` with text and hyperlink interfaces; verify a Qt Test that reads the entry text and enumerates links through the accessibility API, and a manual Orca check recorded in `docs/acceptance.md`. Closed by user decision on 2026-11-25: the manual Orca check was not done; the AT-SPI walkthrough in `docs/acceptance.md` is the recorded evidence.
- [x] 4.6 Implement supplement expansion (collocations, extra examples, learner errors, usage notes, SMART, word building and verb endings through the HTML path) keeping the reading position; verify GUI tests for each supplement type with working internal links and a route back
- [ ] 4.7 **Aborted by user decision on 2026-11-25; not done.** Implement the entry LRU (eight documents) and speculative build of the headword selected while typing; review 50 sample entries against the original in light and dark appearances; update `docs/entry-rendering.md` and verify `cald-bench` reports lookup-to-entry 95th percentile under 100 ms for the benchmark set including `get`, `set` and `run`

## 5. Application shell and lookup interface

- [x] 5.1 Build the main window: `pageStack` in column mode with the Words/Results page and the entry page, `Kirigami.SearchField` focused at launch, Back and Forward actions; verify GUI tests for the two-column layout and the single-column narrow layout with Back returning to the list
- [x] 5.2 Implement the word list and result list models over the mapped index, `ListView` with `reuseItems` and fixed-height delegates, incremental positioning on every keystroke, Enter to search and open the first result, activation of a headword; verify GUI tests for homograph selection and `cald-bench` typing budget (50 ms per keystroke, no dropped characters at 15 characters per second)
- [x] 5.3 Implement history (back, forward, history menu, last query, reading position) and nested lookups; verify GUI tests that a double-click lookup followed by Back restores the entry, query and position, and `cald-bench` navigation budget under 100 ms
- [x] 5.4 Implement empty and error states with `Kirigami.PlaceholderMessage` (no matches with suggestion buttons, no corpus, index building with progress and Cancel) and `Kirigami.InlineMessage` for query errors; verify GUI tests that none of them opens a modal dialog
- [x] 5.5 Implement the action set: hamburger menu containing every command, optional menu bar toggled with Ctrl+M, `QKeySequence::StandardKey` shortcuts plus F6, Ctrl+L, Ctrl+Shift+V, Ctrl+Shift+M, Ctrl+Shift+N and text-size keys, shortcuts shown beside commands; verify a test that enumerates all actions and checks each is in the hamburger menu and has its documented shortcut
- [x] 5.6 Implement the KConfigXT settings class and the Kirigami Addons `ConfigurationView` (appearance and text size, autoplay, visibility options, dictionary folder, search index rebuild) and the `KAboutData` About page with source acknowledgments; verify GUI tests that settings persist across restart and apply to entries opened from search, lists, history and supplements
- [x] 5.7 Implement accessible names, visible focus and logical tab order for every control; verify the keyboard-only lookup scenario as a GUI test and record an Orca walkthrough in `docs/acceptance.md`. Closed by user decision on 2026-11-25: the Orca walkthrough was not done; the AT-SPI walkthrough in `docs/acceptance.md` is the recorded evidence.
- [x] 5.8 Write `docs/hig-conformance.md` with entries for the main window, entry page, settings and About, and rewrite `docs/interface.md`; verify each page in the shell has a reviewed checklist entry
- [x] 5.9 Extend `cald-bench` with launch-to-usable-search and immediate-first-lookup measurements; verify launch under 1 s with a current index and that launch reads no original file contents (checked with an I/O counter from `/proc/self/io`)

## 6. Personal library

- [x] 6.1 Implement the personal-data thread and `personal.sqlite` schema (corpus, list, list_item, note, history) with WAL, foreign keys, `user_version` migrations and `VACUUM INTO` backup before each migration; verify tests for an interrupted write, a migration that creates a backup, and refusal of a database from a newer schema with lookup still usable
- [x] 6.2 Implement lists (create, rename, delete with confirmation, add current entry, remove, open, copy, print) as Kirigami pages; verify the "maintain a list across sessions" scenario as a GUI test
- [x] 6.3 Implement notes (create, edit, view, delete, delete all with confirmation, note indicator in entries); verify the "notes survive navigation and restart" scenario as a GUI test
- [x] 6.4 Persist history and window state; verify a GUI test that history, last query and window geometry are restored after restart and survive deleting the search index
- [x] 6.5 Remove original Windows CALD3 profile import from the C++ application, schema, menus and tests; verify the menu inventory has no import command and native lists, notes, history and preferences still pass their tests
- [x] 6.6 Rewrite `docs/personal-data.md` and add the list and note pages to `docs/hig-conformance.md`; verify the documented file locations match the running application and the removed import feature is not advertised

## 7. Pronunciation and audio

- [x] 7.1 Implement the long-lived player with in-memory clips, UK/US variant actions, autoplay (UK, US, off) following the source focus rule, and stop-before-play; verify tests that a US activation plays the US clip and `cald-bench` audio start under 150 ms
- [x] 7.2 Implement the pronunciation practice page (Test UK/US, Record, Stop, Listen, 10 s limit, capture stopped and file deleted on close) with inline messages for missing audio, missing microphone and denied access; verify GUI tests with a fake device and a manual microphone session recorded in `docs/acceptance.md`. Closed by user decision on 2026-11-25: the manual microphone session was not done; `tests/audio/practice-session.sh` is the recorded evidence.
- [x] 7.3 Rewrite `docs/pronunciation.md` and add the practice page to `docs/hig-conformance.md`; verify the documented controls match the page

## 8. Lexical discovery

- [x] 8.1 Implement SMART thesaurus pages (root, hierarchy, parent and related categories, category search, counts, compact and expanded views, entry and sense links, "See also" from entries) through the native document pipeline; verify GUI tests for opening SMART from an entry and from the root without losing the entry context
- [x] 8.2 Port reconstruction of IID, KJAA and F+B with notices, unavailable-hierarchy markers, precedence of original pages and conflict reporting, plus `cald-tool export-thesaurus`; verify tests for all three scenarios of the reconstruction requirement
- [x] 8.3 Implement advanced search with every source filter and value, optional text, counts, clear, and compact and expanded results; verify tests that filters without text return the source combination and clearing resets filters and counts
- [x] 8.4 Implement the picture dictionary (categories, thumbnails, full illustrations, keyboard-focusable labelled hotspots, links to entries and senses); verify the "look up a pictured object" scenario as a GUI test
- [x] 8.5 Rewrite `docs/discovery.md` and `docs/thesaurus-reconstruction.md` and add the discovery pages to `docs/hig-conformance.md`; verify the documented commands run as written

## 9. Learning content and help

- [x] 9.1 Implement the lazily created web view with its off-the-record profile, `cald:` scheme handler and request interceptor carrying the containment rules; verify tests that file, data, HTTP and WebSocket requests are blocked and that no web engine process exists before help or an exercise is opened
- [x] 9.2 Implement study pages with `PdfMultiPageView` (topics, page navigation, zoom, print, dictionary references); verify the "read a study PDF" scenario as a GUI test
- [x] 9.3 Implement the exercise catalog and exercise pages with the ported shim (supported interaction families, Check Answers, Show Answers, Clear, Show Me, More, Help, print, lookup of selected text, report for unsupported types); verify tests that open every catalog item and evaluate a correct and an incorrect answer per interaction family
- [x] 9.4 Implement help (original topics, native topics, navigation, search) in the web view; verify tests that every help topic opens and its links work
- [x] 9.5 Verify the memory ceiling: `cald-bench` runs 500 lookups at or below 200 MB private memory and returns within 20 MB of it after opening and closing help, an exercise and a study PDF. Closed by user decision on 2026-11-25: the memory gate still fails, see `docs/performance.md`.
- [x] 9.6 Rewrite `docs/learning.md` and `docs/help.md` and add the learning and help pages to `docs/hig-conformance.md`; verify the documented steps match the application

## 10. Desktop integration and output

- [x] 10.1 Implement `KDBusService` single-instance activation with `cald --lookup`, `--clipboard` and `--quickfind`, the desktop file actions and AppStream metainfo; verify tests that a second invocation forwards to the running instance and `cald-bench` command-to-entry under 300 ms
- [x] 10.2 Implement QUICKfind and SUPERwrite as compact windows sharing services, with their own geometry, query preservation and return to the main window; verify the two compact-mode scenarios as GUI tests
- [x] 10.3 Implement the portal global shortcut over QtDBus with the documented fallback; verify tests against a mocked portal for granted, denied and missing cases
- [x] 10.4 Implement copy and print scopes (selection, entry, results, thesaurus and advanced results, lists, pictures, study content, exercises) with print preview and source attribution; verify tests that print to PDF for each scope and that cancelling leaves navigation and personal data unchanged
- [x] 10.5 Add CMake install rules for binaries, `io.gabriels.cald3.desktop`, icon and `io.gabriels.cald3.metainfo.xml`, and `cald-tool smoke-test`; rewrite `docs/desktop.md`; verify `cmake --install build --prefix <tmp>` produces a launchable entry, `desktop-file-validate` and `appstreamcli validate` pass (only the user-deferred `url-homepage-missing` diagnostic is downgraded to info), and the D-Bus service name is `io.gabriels.cald3`

## 11. Integration and release

- [x] 11.1 Port the inventory generator to `cald-tool inventory`, regenerate `docs/feature-parity.md`, and rewrite `docs/parity-evidence.json` to cite the new tests; verify no row is pending, partial or blocked and the 39 approved exclusions are unchanged
- [x] 11.2 Implement `cald-tool full-check` and run it on the full corpus; verify the report has no errors beyond the documented source gaps
- [x] 11.3 Re-calibrate both tiers, run the complete `cald-bench` for each, run the full functional suite natively on x86-64, and record the results in `docs/performance.md`; verify every budget passes for both tiers and the native x86-64 suite passes. Closed by user decision on 2026-11-25: the first-lookup, minimum-tier launch and memory budgets still fail, see `docs/performance.md`.
- [ ] 11.4 **Aborted by user decision on 2026-11-25; not done.** Review every page against `docs/hig-conformance.md` on Plasma and on one non-Plasma desktop; verify the checklist has no unreviewed page and every deviation has a reason
- [x] 11.5 Delete `src/cald_native/`, the pytest suite and `pyproject.toml`, and rewrite the README (build, install, corpus selection, tested environment); verify a clean checkout builds, `ctest` passes, and the README commands run as written

## Workflow follow-up

Closure (2026-11-25): by user decision, tasks 4.7 and 11.4 are aborted and
remain unchecked, and tasks 4.5, 5.7, 7.2, 9.5 and 11.3 are closed with the
gaps stated on each. The change is archived on that basis; no release pass is
claimed.

Continuation (2026-11-25): 60/67 tasks are complete; no checkbox changed.
Work on the seven open tasks:

- 9.5: read-only index and corpus maps and free heap are released after
  lookups and after learning views close (`residentmemory.h`,
  `tst_residentmemory`). The first offscreen diagnostic then passed
  (156.7 MB lookup peak, 197.1 MB after Study), but later offscreen and both
  native Wayland runs failed. The result depends on whether other processes
  map the same library files; see `docs/performance.md`. A metric that does
  not depend on other processes is the owner's decision. Still open.
- 11.3: both tiers were recalibrated and run completely on native Wayland
  (`docs/benchmark-reference.json`, `docs/benchmark-minimum.json`, which
  supersedes `benchmark-interactions-minimum.json`). The scrolling and
  interface-event failures of 2026-11-16 now pass; the search model updates
  rows in place instead of resetting. Still failing: immediate first lookup
  on both tiers (152/327 ms), minimum-tier launch by 2 ms, and memory.
  All 50 CTest checks pass. Still open.
- 4.5 and 5.7: `tests/accessibility/atspi-walkthrough.sh` runs a keyboard
  walkthrough through the real AT-SPI bridge in a private session. It fixed
  an unnamed Kirigami menu button and an unnamed empty document. The manual
  Orca check is still required.
- 7.2: `tests/audio/practice-session.sh` runs `tst_practiceaudio` against
  real Qt Multimedia devices on a private PipeWire server with a virtual
  microphone and speakers. All scenarios pass. Listening and a physical
  unplug still need the manual session.
- 4.7: the comparison of the gallery with the original Windows application
  was not attempted. 11.4: the Plasma and non-Plasma desktop reviews were
  not attempted.

Continuation (2026-11-21): 60/67 tasks are complete. By explicit user request,
task 11.5 removed the Python prototype, all 27 pytest files and Python package
metadata while retaining the native search oracle and packaging utilities.
A clean export of the staged source built with the locked Nix development
shell and passed all 48 CTest checks in 161.8 seconds with the offscreen
platform. The README now explicitly selects that platform, since Hyprland
tiling overrode a geometry test's requested size in the initial Wayland run.
The native README maintenance commands and a temporary Nix profile install
also passed, including isolated GUI launch and second-instance forwarding.
The seven previously deferred manual/performance tasks remain open; this
cleanup does not declare release readiness or archive the change.

Continuation (2026-11-16): 59/67 tasks are complete. Tasks 10.1–10.5 and
11.1–11.2 now have native implementation and evidence. The source inventory
retains all 2,011 IDs and the same 39 approved exclusions with C++ test
citations. The native full-corpus report has only the 34 exact reviewed
source gaps and no unexpected errors. A temporary installation starts its
GUI helper, owns `io.gabriels.cald3`, forwards commands and passes smoke-test.
Task 10.5 is complete. The user explicitly deferred the missing project
homepage warning on 2026-11-16. Installed AppStream validation downgrades
only `url-homepage-missing` to info; all other warnings and errors remain
failures. CTest now validates the installed desktop entry and metadata after
its temporary-install fixture. All 47 native CTest checks passed in 157.0
seconds, including the installed application and both validators. The prior
22 core-only checks also passed. Results are recorded in
`docs/acceptance.md`. This is not a full release-performance pass.

The benchmark now also covers on-screen wildcard/alternative results,
complete virtual lists, full longest-entry scrolling and maximum GUI-event
duration. The renderer reuses overlapping eight-paragraph scene-graph
batches. Final minimum-tier Wayland/OpenGL, 1×-scale diagnostics still miss
two limits: scrolling 17.06 ms at the 99th percentile versus 16.67 ms, and a
109.7 ms interface event versus 100 ms. See
`docs/benchmark-interactions-minimum.json`. The user explicitly deferred
these additional scrolling and interface-event failures on 2026-11-16.
Their limits remain enforced; task 11.3 stays unchecked and no release pass
is claimed. The earlier memory deferral remains in effect too.

Manual tasks 4.5, 4.7, 5.7, 7.2 and 11.4 remain open. The memory gate 9.5
remains deferred and unchecked. Task 11.3 still requires passing complete,
freshly calibrated runs on both tiers. The earlier task 11.5 prerequisite
to retain the prototype until the benchmark passes was superseded by the
user's explicit removal request on 2026-11-21. Removal and native README
verification are tracked independently of the deferred release gates.
No archive or release pass is claimed.

Current continuation (2026-11-15): task 1.8 is complete, as are 9.3, 9.4 and
9.6. The exercise suite covers all 123 catalog items and 262 reachable pages,
all five interaction families, Help/lookup, text and picture PDF contents,
preview cancellation and unsupported-type reporting. Help has title/body
search, verified topic/resource links, explicit external-browser activation
and navigation without a URL-binding feedback loop. The learning/help pages
and their HIG rows describe the C++ implementation.

Task 9.5 now has a real 500-lookup memory measurement and a hard failure gate
in `cald-bench`. All 40 native functional CTest checks pass. Its unconstrained full-corpus diagnostic failed: 248.2 MB
lookup peak, then 305.0/325.8/342.6 MB after closing Help/Exercises/Study,
against 200/220 MB limits. The calibrated reference-tier run then passed all
nine current latency checks but failed memory: 224.6 MB lookup peak and
294.2/313.8/330.5 MB after closing Help/Exercises/Study. Browser views were
destroyed. See `docs/memory-diagnostic.json`, `docs/benchmark-reference.json`
and `docs/performance.md`; no memory or release pass is claimed. The minimum
tier remains unverified. The user deferred this memory-budget failure and
authorized continuing implementation of the remaining tasks. Task 9.5 and
the release performance gate remain open. The manual Orca and microphone
checks also remain open by user decision.

Continuation notes (2026-11-15): 9.1 and 9.2 are verified with the full corpus.
The help startup signal conflict and navigation-test races are fixed; served
web content has a strict response CSP as well as request interception, with
real Chromium checks for file/data/HTTP/HTTPS/WS/WSS blocking. The study test
opens all 32 PDFs, checks their detected links (web/email, no dictionary
references), prints, and verifies close/reopen cleanup. All 39 native CTest
tests pass. An earlier draft Nix aarch64 shell and CMake/CTest preset could
not be configured because the pinned `mailcap-2.1.54.tar.xz` dependency
returned HTTP 404. Its core-only path builds natively and passes the skeleton,
validation and personal-data tests. By user decision, aarch64 compilation
and verification are now outside this change's scope. Task 1.8 removed
that draft configuration and its documentation; repairing the aarch64
dependency closure and running QEMU are no longer implementation or release
requirements. Both performance tiers remain required on x86-64.
After cleanup, all 39 native application tests and all 21 core-only tests
passed serially against the supplied corpus on x86-64.

Implementation notes (2026-11-15): the settings and About UI in 5.6 is implemented.
`tst_preferences` covers all six modules, immediate form bindings, a fresh-process
settings round trip, live appearance and content changes, search/direct entry
opening/history/supplements, corpus switching, and index rebuild cancellation
while lookup remains usable. `tst_lists` now verifies settings when opening a
saved meaning, completing the remaining 5.6 route after 6.2. The manual Orca checks in 4.5 and 5.7 remain open; the
walkthrough and current automated evidence are recorded in `docs/acceptance.md`.
The 5.8 source review includes offscreen screenshots of all settings modules;
manual desktop release reviews remain part of 11.4.

- Archive the change after review, then confirm `openspec/specs/responsiveness/spec.md` exists, the native-application and dictionary-data main specs contain the modified requirements, and the personal-library main spec no longer requires legacy import.
