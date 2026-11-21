# Design

## Context

See proposal.md for motivation and the measured costs of the prototype. The behavior to implement is the set of current main specs (`openspec/specs/*`) plus the deltas in this change; the Python prototype is a reference for source-derived semantics only. Nothing it stores or accepts on the command line is kept.

Constraints from the corpus and the existing specs:

- The corpus (526 MB, `cald3.data/*.skn`) is read in place and read-only. Its format is documented in `docs/data-format.md`: little-endian packed tables described by `config.cft`/`config.cff`, zlib block archives indexed by `.tdz` catalogs, virtual file systems for 13 collections.
- Search semantics come from the original `search.js`/`common_search.js` and are documented in `docs/search-index.md`: token postings with structure and position, NFKD/casefold normalization (SMART codes case-sensitive), `&`/whitespace intersection, `|` alternatives, quoted adjacency, `*` and `?` wildcards, source-order results with the original deduplication rule.
- Entry XML is 36,840 documents; the largest render to 180–450 KB of HTML in the prototype, mostly attribute noise. Help (139 of 192 pages) and exercises run original JavaScript and need a browser engine. Study pages are 32 PDFs. Word-building and verb-ending supplements are script-free HTML.
- Qt 6.11/6.12 and Kirigami 6.31 are available on the development machine (NixOS).
- The development machine (Intel Core Ultra 7 356H, 16 cores, 30 GB RAM, NVMe, 120 Hz) is several times faster than both hardware tiers in the responsiveness spec, so timings taken on it unconstrained say nothing about the budgets.

## Goals / Non-Goals

**Goals:**
- Meet the budgets in `specs/responsiveness/spec.md` with margin: target half of each budget on the reference tier, and the budget itself on the minimum tier.
- Build and pass the functional tests on x86-64.
- Keep the interface thread free of I/O, decompression, XML parsing, query evaluation and text layout.
- A UI that a KDE user recognizes as a well-behaved Kirigami application, and that still works on other desktops.
- Reach parity with the main specs and the parity inventory, then delete the prototype.

**Non-Goals:**
- New dictionary features beyond the specs.
- aarch64 builds, cross-compilation and QEMU verification.
- Windows or macOS builds; Flatpak or distribution packaging (CMake install only).
- Plasma Mobile, phones and touch-only use. The narrow-window layout serves small desktop windows; touch gestures, on-screen keyboard handling and the mobile shell are not targeted.
- Shipping translations. Strings are marked for translation with KI18n so it can be added later.
- Any reading, migration or reuse of data, settings, caches or CLI from the prototype.

## Decisions

### 1. Toolchain and source layout

C++20, CMake ≥ 3.25 with extra-cmake-modules, Qt ≥ 6.8, KDE Frameworks 6. QML modules are declared with `qt_add_qml_module` and compiled with the Qt Quick Compiler (qmlcachegen and qmlsc), which requires typed, `required`-property QML with no context properties or untyped `var` models. That keeps startup and binding evaluation fast and catches type errors at build time.

```
CMakeLists.txt
src/core/      libcaldcore: corpus reader, index builder/reader, query engine, entry builder (QtCore, QtGui text only)
src/app/       QML-exposed services and models, main(), desktop integration
src/qml/       Kirigami pages and components (module io.gabriels.cald3)
src/tool/      cald-tool maintenance CLI
src/assets/    exercise shim, selection script, icons, kcfg
tests/core/    Qt Test, synthetic fixtures + full-corpus tests
tests/qml/     Qt Quick Test and GUI integration tests
bench/         cald-bench
```

`libcaldcore` has no QML or widget dependency, so the CLI, tests and benchmark link it directly.

The application ID is `io.gabriels.cald3`, held in one CMake variable. It names the desktop file (`io.gabriels.cald3.desktop`), the D-Bus service, the AppStream component and the icon, and is set as the `KAboutData` desktop file name. `KAboutData` uses component name `cald3` with no organization name, so `QStandardPaths` resolves to `~/.local/share/cald3`, `~/.cache/cald3` and `~/.config/cald3rc`.

Alternatives: Rust with cxx-qt (smaller ecosystem for Kirigami and QtPdf/WebEngine integration, slower iteration); plain Qt Widgets (does not match the requested QML stack or Kirigami's adaptive layouts).

### 2. Threading model

- Interface thread: QML, bindings, model resets, scene graph sync. Alphabetical positioning runs here because it is a binary search over a memory-mapped array (microseconds) and a thread hop would only add latency.
- Lookup thread: one dedicated `QThread` owns query evaluation and entry building, so requests are serialized and there is no lock contention on caches. Each request carries a generation number from an atomic counter; a newer request bumps it, long loops check it, and results whose generation is stale are dropped before they are posted back with a queued invocation.
- Background pool: a `QThreadPool` for index builds, validation, prefetch, image decoding and audio decoding.
- Personal-data thread: one thread owns the SQLite connection (Decision 8).

Memory-mapped corpus and index data are immutable after open and are read from any thread without locks. The zlib block cache is per thread (the lookup thread has the large one) to avoid locking.

A debug-build watchdog wraps the interface thread's event dispatch and logs any event or timer that runs longer than 50 ms, with its type and receiver, so violations surface during development rather than only in the benchmark.

### 3. Corpus reader

`QFile::map` for every table and archive. Table records are decoded with bounds-checked accessors generated from `config.cft`. Compressed columns keep the catalog as a sorted array of block starts; `read(start, end)` finds blocks by binary search and inflates with zlib into an LRU block cache (16 MB on the lookup thread). All length and range checks from `docs/data-format.md` stay, and every failure is a typed error naming the collection and resource.

Virtual paths are not resolved by building a path map at runtime, which is what cost the prototype 0.9 s per entry. The index stores, per collection, an open-addressing hash table from normalized virtual path to (file row, content start, content end). Before an index exists (first launch), a temporary map is built on the background pool.

### 4. Search index

One read-only file per corpus, `index-<corpus-id>.cidx` in `QStandardPaths::CacheLocation`, memory-mapped at open. Layout:

- Header: magic, format version, byte order, corpus metadata identity (SHA-256 over sorted relative path, size, mtime in ns of every original file), corpus content hash (SHA-256 of contents, computed during the build), section table with offset, length and CRC-32 per section.
- Sections: string pool; headwords (labels, browse keys sorted for bisection, original order); per collection (`fs`, `as`, `st`): sorted normalized vocabulary with token-row lists, postings as delta-varint record rows with structure IDs and position lists, records (display, entry ID, sense ID, context, highlight); entries, anchors and source URLs; virtual-path hash tables (Decision 3). Picture and SMART pages are small XML and HTML resources read on demand through the path tables, so the index holds no copy of them.

Opening checks magic, version, size and the metadata identity; it does not checksum sections, so open costs a few `stat` calls. Section CRCs are checked by the builder after writing and by `cald-tool validate`. The builder runs under a `QLockFile`, checks cancellation throughout, writes a temporary file beside the destination, re-opens it with every section checksum verified, and only then renames it over the destination, so the previous index stays usable until a verified new one replaces it. (`QSaveFile` commits without letting the written file be read back, so it is not used.) Obsolete index files for other corpus IDs are deleted after a successful build.

Query evaluation is a straight port of the source semantics over these arrays. Exact terms are a binary search; `*`/`?` terms scan the collection's vocabulary (at most 68,559 keys) with a non-backtracking glob matcher, which costs about a millisecond. Phrase adjacency merges sorted position lists. Spelling suggestions compute bounded Damerau-Levenshtein distance against all 41,886 browse keys with early exit and return the closest labels; this replaces the prototype's `difflib` ratio and keeps the spec's behavior (selectable alternatives when nothing matches).

Normalization uses `QString::normalized(NFKD)`, `toCaseFolded()` and removal of combining marks, plus the source punctuation-stripping rules. Results are returned in source record order with the original deduplication rule.

Alternatives: SQLite with FTS5 (cannot express structure-scoped positions and source normalization without custom tokenizers, and per-query prepare plus row decoding is the cost being removed); Xapian or Lucene++ (semantic mismatch with the source engine, extra dependency).

### 5. Entry rendering

Entries are rendered natively. The lookup thread parses entry XML with `QXmlStreamReader` (includes resolved through the path table, the prototype's cycle and depth limits kept) and builds its own paragraph model: per paragraph the text, `QTextLayout::FormatRange`s, margins and indent. (The first design built a `QTextDocument`; the 4.1 spike measured its insertion and full layout over budget for the largest entries on the reference tier, see `docs/entry-rendering.md`.)

- A style table maps each source tag to block and character formats. It is built from the current `Kirigami.Theme` palette, the default font and the text-size preference, and is passed to the builder as an immutable value, so documents can be built off the interface thread.
- Source IDs and link targets are kept in tables (paragraph, offset) rather than in character formats, which keeps the number of distinct formats small; sense, entry, SMART, picture, study, supplement and lookup targets are hrefs in a private `cald:` scheme parsed by the same validated action parser the prototype had (ported, with its argument limits).
- Pronunciation controls, note icons and thumbnails are inline images rendered from theme icons or decoded corpus images on the background pool.
- Display preferences (phonetics, speakers, microphones, grammar labels, irregular endings, SMART and other buttons) are applied while building, so hidden content takes no layout time.
- Supplements are built collapsed as activatable headers; expanding one rebuilds the document with that section expanded and keeps the reading position anchored to the block under the top of the viewport.

Paragraphs are laid out with `QTextLayout` at the current viewport width on the lookup thread, front to back: through the target position plus two screens before the entry is shown, and the rest by a second lookup-thread job right after, attached in order. Paragraph text and formats are immutable after building, so the second job reads them while the interface shows the first part.

The document is shown by `EntryView`, a C++ `QQuickItem` that draws only the paragraphs intersecting the viewport through `QSGTextNode::addTextLayout` and lives inside a `Flickable`. It implements mouse and keyboard selection across the whole entry, double-click word lookup (word boundaries from `QTextBoundaryFinder`), Tab and Shift+Tab through links with a visible focus frame, Enter to activate, context menu (copy, look up selection), and `QAccessibleInterface` with the text and hyperlink interfaces so screen readers read the entry and its links. A width change lays the paragraphs out again on the lookup thread and keeps showing the old layout until the new one arrives, so resizing does not block. Theme or text-size changes rebuild the document the same way.

The same pipeline renders SMART category pages, advanced-search result details, reconstructed thesaurus pages, and word-building and verb-ending supplements (`QTextDocument::setHtml` for the script-free HTML, then the style table).

Speculative work: while the user types, the lookup thread builds the entry for the headword currently selected in the word list after 120 ms of inactivity and keeps the last eight built documents in an LRU, so Enter or a click usually shows an already laid-out document. Back and forward reuse the same cache.

Alternatives: keep Qt WebEngine for entries with a persistent page and DOM swaps (keeps CSS and browser selection, but costs a Chromium process at startup, about 150 MB more memory, and an IPC round trip per lookup); QML `TextEdit` (lays out on the interface thread and has no keyboard link navigation); a `QTextDocument` per entry (measured in the 4.1 spike: over budget for the largest entries on the reference tier). Printing and formatted copy build a `QTextDocument` from the paragraphs when needed.

### 6. Web, PDF and media views

- Help and exercises use `WebEngineView` behind a `Loader` created on first use, so no Chromium process exists until then. `QtWebEngineQuick::initialize()` runs before the application object, which is cheap. A dedicated off-the-record profile has a C++ `cald:` scheme handler and request interceptor with the prototype's containment rules (corpus and approved assets only, no file, data, HTTP or WebSocket requests). The exercise shim and selection script are carried over as assets. The view is destroyed when its page closes, to return memory (responsiveness memory ceiling).
- Study pages use QtPdf's `PdfMultiPageView` with page navigation and zoom, and print through `QPrinter` by rendering pages with `QPdfDocument::render`.
- Audio uses one long-lived `QMediaPlayer` and `QAudioOutput`, created at startup so the backend is initialized before the first playback. Clips are read from the corpus into memory and played with `setSourceDevice` on a `QBuffer`, avoiding temporary files. Recording uses `QMediaCaptureSession` and `QMediaRecorder` with a 10 s timer, writing to `QStandardPaths::CacheLocation` and deleting the file when its view closes.

### 7. Application shell and HIG

The application object is `QApplication`, because the `org.kde.desktop` Qt Quick style and the print preview dialog need it. KDE platform integration provides KDE shortcuts, icons and color schemes on Plasma; elsewhere the Breeze icon theme fallback and the Kirigami default style are used.

- Main window: `Kirigami.ApplicationWindow` with a `pageStack` in column mode. Wide windows show the Words/Results page and the entry page side by side; narrow windows show one at a time with Back (spec: narrow window scenario). QUICKfind and SUPERwrite are separate compact `Kirigami.ApplicationWindow`s sharing the same services, with their own saved geometry.
- Header: `Kirigami.SearchField` focused at launch, Back and Forward actions, and page actions with overflow into a hamburger menu. A menu bar with every command is optional and toggled with Ctrl+M; the hamburger menu always contains every command and the option to show the menu bar (spec: discoverable commands).
- Feedback: `Kirigami.PlaceholderMessage` for empty states (no matches with suggestion buttons, no corpus), `Kirigami.InlineMessage` for recoverable errors in a page, `showPassiveNotification` for transient results (copied, list updated), `Kirigami.PromptDialog` only for destructive confirmation (delete all notes, delete a list).
- Settings: Kirigami Addons `ConfigurationView` with `FormCard` pages (Appearance and text, Audio, Entry content, Dictionary folder, Search index with a Rebuild action). About page from `KAboutData` via Kirigami Addons, with the source acknowledgments.
- Shortcuts use `QKeySequence::StandardKey` where one exists (Find, Back, Forward, Preferences, HelpContents, Quit, ZoomIn/ZoomOut, Copy, Print) and the existing documented shortcuts for the rest (F6 focus cycling, Ctrl+L, Ctrl+Shift+V, Ctrl+Shift+M, Ctrl+Shift+N).
- Lists use `ListView` with `reuseItems: true` and fixed-height delegates over C++ models that read the memory-mapped index directly, so the 41,886-row word list costs no per-row allocation.
- `docs/hig-conformance.md` holds the checklist (spec: documented HIG conformance): one section per window, page and dialog, listing the applicable KDE HIG rules (layout and spacing units, placeholder and inline messages, wording and capitalization, icons, keyboard, accessibility) and any deviation with its reason.

### 8. Personal data and settings

Designed from scratch with Qt and KDE conventions.

- Personal data: SQLite through Qt SQL (`QSQLITE`) at `QStandardPaths::AppDataLocation/personal.sqlite`, owned by the personal-data thread. WAL journal, `foreign_keys=ON`, `synchronous=NORMAL`. Schema versioned with `PRAGMA user_version` and forward-only migrations applied in one transaction, each preceded by `VACUUM INTO` a timestamped backup file (spec: transactional personal data). Tables: `corpus(id, identity)`, `list(id, corpus_id, name, created)`, `list_item(list_id, entry_id, sense_id, position)`, `note(corpus_id, entry_id, sense_id, title, body, modified)`, `history(corpus_id, position, entry_id, sense_id, query, scroll)`. Personal data is keyed by the corpus content hash, so rebuilding or deleting the index never touches it. Models update immediately and write asynchronously; a write failure reverts the model and shows an inline message.
- Settings: KConfig with a KConfigXT `.kcfg` file generating a typed settings class exposed to QML (text size, appearance, autoplay, visibility options, corpus folder). Window geometry, splitter and column state go to the KConfig state file. Corpus folder resolution order: `--corpus`, `CALD_CORPUS`, the saved folder, otherwise the folder chooser.
- Original Windows CALD3 profile import is excluded by user decision (2026-11-15). The rewrite has no import command, preview, conversion service or import bookkeeping table. Existing native personal data is kept; original profiles are neither read nor modified.

### 9. Corpus identity and index lifecycle

At launch the background pool stats every original file (a few hundred files) and computes the metadata identity. If an index with that identity exists it is opened and lookup is enabled; that is the whole launch cost besides QML loading. Otherwise the build starts with progress shown in a placeholder page with Cancel, while the rest of the window stays usable (spec: dictionary-data delta, responsiveness). Preferences → Search index → Rebuild and `cald-tool build-index --force` rebuild on demand; `cald-tool verify-manifest` hashes contents.

### 10. Single instance, activation and desktop integration

`KDBusService` in unique mode with a `DBusActivatable` desktop file. `cald --lookup TEXT`, `cald --clipboard` and `cald --quickfind` forward to the running instance through `activateRequested`; the desktop file's QUICKfind and clipboard actions map to `org.freedesktop.Application.ActivateAction`. The global lookup shortcut uses the XDG desktop portal `GlobalShortcuts` interface over QtDBus, with the documented fallback when the portal is missing or the request is denied. CMake installs the binaries, desktop file, icon and AppStream metainfo; a user install is `cmake --install build --prefix ~/.local`.

`cald-tool` (QCoreApplication, `QCommandLineParser`) has the maintenance subcommands: `manifest`, `verify-manifest`, `validate [--resource-manifest FILE]`, `build-index [--force]`, `full-check REPORT`, `export-thesaurus DIR`, `inventory`, `smoke-test`. Keeping them out of `cald` keeps the GUI binary's startup path small.

Installation tests validate the installed desktop entry and AppStream metadata.
The user deferred the project homepage on 2026-11-16: only AppStream's
`url-homepage-missing` diagnostic is downgraded to info with a tag-specific
severity override. Other warnings and errors remain failures; no placeholder
homepage is supplied.

### 11. Verification

- Core: Qt Test with synthetic table and archive fixtures for format edge cases, plus full-corpus tests that run when `CALD_CORPUS` points to a corpus (row counts and coverage from `docs/search-index.md`, every compressed block, every entry renders without unknown tags).
- Search semantics: before the prototype is deleted, its query results for a fixed query set (about 2,000 queries covering words, inflections, phrases, wildcards, operators, SMART codes and advanced filters) are captured once as source IDs into `tests/data/search-golden.json`. The prototype's semantics were verified against the original JavaScript, so the file serves as the oracle for the port. This is test data only; no runtime behavior depends on the prototype.
- GUI: Qt Quick Test and C++ integration tests under the offscreen platform drive keyboard lookup, navigation, focus cycling, compact modes, lists, notes, preferences, printing to PDF, audio with a fake output, and exercises.
- Performance: `cald-bench` loads the real QML application against the full corpus, injects key events, and measures from event posting to the `frameSwapped` signal of the frame that shows the finished result. It covers every budget in the responsiveness spec, reads private memory from `/proc/self/smaps_rollup`, writes JSON and exits non-zero on any failed budget.
- Hardware tiers are emulated on the development machine. `cald-bench --tier reference|minimum` re-executes itself inside a delegated `systemd-run --user --scope` whose slice carries `MemoryMax` (8 GB or 4 GB; on the scope itself it would keep the scope from becoming a threaded domain). The user manager does not delegate `cpuset`, so measurement children are pinned with `sched_setaffinity` to uniform efficiency cores (8 or 4). An aggregate `CPUQuota` would let one thread run at full speed, so the scope is made a cgroup v2 threaded domain and every thread of a measurement child is moved into its own threaded group with `cpu.max`; each thread then runs as fast as one core of the tier CPU. The period is 5 ms because the kernel rejects quotas under 1 ms. The quota per tier is calibrated, not guessed: a fixed single-thread workload (zlib inflate of 64 KiB blocks, XML parsing, rich-text building and layout, over deterministic synthetic entry data so calibration needs no corpus) is timed on the fastest core, and the quota is bisected until its time on the tier cores matches the tier's target. The targets derive from the ratio of published single-thread scores of the tier CPUs to the development CPU and are recorded in `docs/performance.md` with the calibration date. Each run first drops the index and corpus from the page cache with `posix_fadvise(POSIX_FADV_DONTNEED)` for cold-start measurements, and the frame target is 60 Hz regardless of the display. Results are labelled with the tier and calibration so emulated and unconstrained runs are not mixed.
- Architecture scope: builds, functional tests and release verification target x86-64. The draft aarch64 Nix shell, cross-compilation presets and QEMU test support are removed; aarch64 dependency availability does not gate implementation or release.
- Parity: `cald-tool inventory` regenerates `docs/feature-parity.md` from the original sources; `docs/parity-evidence.json` is rewritten to cite the new tests. The 39 approved exclusions stay excluded.

## Risks / Trade-offs

- [Native entry rendering differs from the HTML rendering in small ways, such as table layout and inline image alignment] → The full-corpus test renders every entry and fails on unknown tags; a visual review of a fixed sample of 50 entries in both appearances is part of the entry-rendering task.
- [Progressive layout means a paragraph's position is unknown until the paragraphs above it are laid out] → Opening at a sense lays out through that sense first; the 4.1 spike measured the five largest entries within budget on both tiers (`docs/entry-rendering.md`).
- [Custom `EntryView` must reimplement selection, link focus and accessibility that a text control would provide] → Scoped as separate tasks with tests, including an AT-SPI check with Orca.
- [Metadata-based change detection misses a content edit that keeps size and mtime] → Accepted in the dictionary-data delta; manifest verification and forced rebuild cover it.
- [Kirigami and KDE Frameworks are an extra install for non-KDE desktops] → Approved by the user. Kirigami runs without Plasma; the non-Plasma path (default Kirigami style, fallback icons) is in the GUI test matrix.
- [Two web-dependent areas (help, exercises) still need Chromium] → Loaded lazily and destroyed on close; memory ceiling scenario checks it.
- [Emulation scales CPU time but not memory bandwidth, cache sizes, storage latency or integrated-GPU speed, so it can be optimistic for the minimum tier] → Calibrate against workloads that mix decompression, parsing and layout rather than pure arithmetic; target half the budget on the reference tier so the margin absorbs the difference; measure cold starts with dropped page cache; keep scene-graph work small (culled text nodes, no shader effects) so GPU speed is not on the critical path.
- [Rewriting 1,285 parity items is large] → Groups follow the spec capabilities, each ending with its parity rows re-verified, so progress is measurable and the prototype stays runnable as a reference until the last group.

## Migration Plan

1. Build the C++ tree beside `src/cald_native/` in the same repository; the prototype stays runnable as a reference while groups land.
2. Capture the search golden file from the prototype (group 2), the only artifact taken from it.
3. Delete `src/cald_native/`, the pytest suite and `pyproject.toml`, and rewrite the README. On 2026-11-21 the user explicitly requested removal now, superseding the earlier requirement to retain the prototype until the benchmark passed. The captured search oracle and native parity evidence remain available.
4. Complete the remaining performance and manual acceptance gates before declaring a release or archiving the change. Prototype removal does not waive those gates.

There is no user data migration and no rollback path for users, because the prototype never shipped.
