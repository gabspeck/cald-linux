# Tasks

## 1. Native application foundation and parity baseline

- [x] 1.1 Create the Python package, tested dependency pins, and entry point under `CALD3/native/`; verify a clean environment can import Qt Widgets, WebEngine, PDF, Multimedia, and SQLite FTS5 and launch a native window.
- [x] 1.2 Build `docs/feature-parity.md` from `cald3.jar`, `plugs.jar`, component JavaScript, and source resource menus; verify every user-facing source control, mode, action, preference, and content family has a source reference, native destination, spec reference, and evidence/status field.
- [x] 1.3 Add user-directory handling, corpus selection, and original-asset checksum manifests; verify startup with a read-only corpus, missing corpus, and alternate selected corpus, and document development launch and runtime dependencies.
- [x] 1.4 Move the native application from `CALD3/native/` to the repository root and leave `CALD3/` with only the original distribution; update in-repository corpus detection (`CALD3/` beside the checkout), test corpus paths, documentation and inventory paths, the desktop launcher, and `.gitignore` (ignore `CALD3/` entirely); verify the full test suite including GUI tests passes from the root, `--full-check` reports ok, a clean wheel install launches against `CALD3/`, no file under `CALD3/` is tracked or added, and the original-asset manifest is unchanged.

## 2. Corpus tables and resource resolution

- [x] 2.1 Implement config-driven fixed-width tables, linked fields, string columns, paging, and sentinel handling; verify UBYTE/USHORT/U24/ULONG offsets and first/page-boundary/final records with source-derived fixtures and document the confirmed binary layout.
- [x] 2.2 Implement bounded zlib catalog reads and an LRU block cache; verify all principal content blocks match declared lengths and test truncation, invalid lengths, cross-block resource slices, and decompression limits.
- [x] 2.3 Implement virtual directory/file resolution for entries, popups, includes, audio, pictures, thumbnails, studies, exercises, SMART, advanced search, and nested help ZIP assets; verify first/last resources and cross-collection paths without corpus writes.
- [x] 2.4 Add a corpus-validation command with collection counts, resource manifests, unresolved-reference reports, and collection-specific recovery messages; verify traversal/symlink escape and malformed-resource tests and document repair/reselection behavior.

## 3. Search and cache lifecycle

- [x] 3.1 Build versioned SQLite indexing from headword and ARL source records with stable entry/sense mappings; verify source-to-index coverage, homographs, phrases, inflections, and no silent record loss.
- [x] 3.2 Implement original normalization, query expression/wildcard translation, ranking, and contextual deduplication; verify source-derived fixtures from search handlers, help, and indexed fields, including malformed queries, and document supported query semantics.
- [x] 3.3 Implement spelling candidates and incremental alphabetical positioning; verify misspellings, case/diacritic handling, empty results, and keyboard selection of distinct same-spelling entries.
- [x] 3.4 Add worker-based index/search jobs, stale-response suppression, corpus fingerprints, build locking, cancellation, and atomic cache replacement; verify interrupted and concurrent builds, changed corpus, invalid cache, and navigation during indexing, and document cache rebuild commands.

## 4. Rich entry adaptation and navigation

- [x] 4.1 Implement the restricted local resource protocol and validated native action bridge; verify allowed resources load and tests reject external network requests, arbitrary files, path escapes, external XML entities, and unknown bridge methods.
- [x] 4.2 Implement semantic XML-to-HTML adaptation, recursive includes, source anchors, phonetics, grammar labels, examples, inflections, and media controls; verify representative entry fixtures plus a corpus-wide meaningful-tag/attribute coverage report with no silent unsupported content.
- [x] 4.3 Implement collocations, usage notes, learner errors, word building, verb endings, extra examples, and associated picture/SMART actions; verify a source-derived example for every supplement and document the destination mapping in the parity inventory.
- [x] 4.4 Add shared navigation state, sense focusing, back/forward/history selection, and selected/double-clicked text lookup; verify returning from a nested lookup restores query, entry, and scroll context across main and supplementary views.

## 5. Native interface and persistent personal data

- [x] 5.1 Implement the resizable native main shell with virtualized browse/results, native navigation/actions, and integrated entry views; verify full keyboard lookup, focus movement between widgets and content, accessible names, text scaling, and light/dark appearance.
- [x] 5.2 Implement separate transactional personal storage and backup-before-migration handling; verify interrupted writes and failed upgrades preserve committed data, and cache deletion/rebuild leaves personal records intact.
- [x] 5.3 Implement native vocabulary-list creation, rename, deletion, entry addition/removal, and entry opening; verify restart persistence, invalid/duplicate names, source entry association, and update user help for list workflows.
- [x] 5.4 Implement note creation, editing, deletion, bulk-delete confirmation, and entry association; verify restart persistence, canceling bulk deletion, and restoration to the correct entry, and document note behavior.
- [x] 5.5 Implement history/last-query restoration and all original display/autoplay preferences; verify each setting across search, lists, history, and supplements after restart and record each source preference in the parity inventory.
- [x] 5.6 Implement legacy import for `annotation`, `panier`, history tables, and recognized profile preferences using the original reader/writer formats; verify preview reports, associations, repeated-import deduplication, malformed/unsupported records, and unchanged source files, and document profile selection and import limitations.

## 6. Thesaurus, advanced search, and pictures

- [x] 6.1 Implement SMART hierarchy, category search, related/parent navigation, counts, compact/expanded results, and focused entry links; verify source category fixtures and complete category/link coverage, and document thesaurus navigation.
- [x] 6.2 Load `g_AS_Array` from `cald3.data/custom.jar!/custom/content/as.js` through the source resource resolver and implement every filter/value with optional text, correct facet combinations, reset, counts, and compact/expanded results; verify filter inventory equality and representative single/multiple-filter and filter-only searches, and document the actual filters.
- [x] 6.3 Implement all picture categories, thumbnails, illustrations, labels, and hotspots; verify resource/link coverage and representative hotspot navigation in the GUI, and document picture browsing.
- [x] 6.4 Reconstruct source-missing SMART pages IID, KJAA, and F+B from original labels and token postings without modifying original files or inferring missing hierarchy; verify all nine indexed sense links, provenance export, original-page precedence, rejection of ambiguous evidence, and full-corpus reference resolution, and document the user-approved reconstruction.

## 7. Audio and pronunciation practice

- [x] 7.1 Implement UK/US reference playback, stop/replacement behavior, and autoplay; verify correct source variant selection, missing audio, rapid navigation, output-device failure, and fixture-backed source-to-audio mappings.
- [x] 7.2 Implement native Test, Record, Stop, and Listen controls with ten-second capture limit and close cleanup; verify record/replay/reference comparison, automatic timeout, no capture before Record, no microphone, and denied access using automated state checks plus a real-device session.
- [x] 7.3 Add audio-device recovery messages and pronunciation help; verify retry after a device change and document the tested multimedia backend and recording lifecycle.

## 8. Study content and exercises

- [x] 8.1 Implement the complete study-topic catalog and integrated PDF navigation, zoom, print, and dictionary links; verify every document resolves and representative multi-page documents render and navigate, and document study controls.
- [x] 8.2 Implement the full source exercise menu and resource loading, covering grammar, vocabulary, pictures, FCE, CAE, CPE, IELTS, and both BEC levels; verify each menu leaf resolves its actual content/media and document catalog coverage.
- [x] 8.3 Port single-choice, multiple-choice, and select-box interactions; verify correct/incorrect answers, supplied alternate answers where present, and scoring against source-derived fixtures for each family.
- [x] 8.4 Port text-entry interactions; verify normalization, supplied alternate answers, keyboard behavior, and scoring with source-derived fixtures.
- [x] 8.5 Drop the engine's click, word/sentence dictation, anagram, drag-and-drop, and hint types, which no supplied page uses; verify every supplied page uses only supported families, a page using a dropped type is reported instead of silently ignored, and the dropped types are recorded as an approved scope exception in the parity inventory.
- [x] 8.6 Implement Check Answers, Show Answers, Clear, Show Me, More, Help, learning lookup links, and exercise print variants; verify reveal/reset/continuation cycles and run an exercise-wide unsupported-script/interaction report, and document exercise controls.

## 9. Desktop modes, copying, and printing

- [x] 9.1 Implement QUICKfind and SUPERwrite using shared lookup services and independent saved geometry; verify source mode actions, query preservation, main-window restoration, and document both modes.
- [x] 9.2 Implement explicit clipboard lookup and text-lookup activation through the launcher; verify copied words, empty/invalid input, existing-instance activation, and ignored self-generated selection feedback, and document activation commands.
- [x] 9.3 Remove automatic selection capture (an approved scope exception: the original Windows hook has no portable Linux equivalent); verify no code reads other applications' text without an explicit user action, the automatic lookup preference and its help and documentation are gone, and the parity inventory records the exception.
- [x] 9.4 Implement global shortcut activation through the GlobalShortcuts portal where available, falling back to documented launcher bindings; verify in a named Wayland session the portal shortcut, missing and denied portal behavior, and copy-then-lookup through the shortcut.
- [x] 9.5 Implement scope-aware clipboard formatting and print/preview for selections, entries, result sets, thesaurus, advanced search, lists, pictures, studies, and exercises wherever offered by the source; verify selection boundaries, full-result/list scopes, readable output, attribution, and print cancellation, and document scope choices.

## 10. Help, installation, and integrated acceptance

- [x] 10.1 Adapt the original help catalog and nested resources and add modern installation, keyboard, desktop-capability, and recovery guidance; verify all help topics and links resolve offline and every primary feature has a discoverable help route.
- [x] 10.2 Add application-only installation assets and a desktop launcher with adjacent/explicit corpus discovery; verify clean installation on a documented supported Linux environment includes WebEngine helpers, PDF, and multimedia support without bundling the original corpus or requiring Wine.
- [x] 10.3 Run full-corpus resolution/rendering/search checks and cross-feature scenarios covering linked senses, lists/notes, discovery, exercises, PDFs, and read-only source operation; verify checksum preservation and publish counts, failures, and reproducible commands.
- [x] 10.4 Run integrated keyboard/accessibility, appearance/scaling, print, real microphone/playback, offline, and named X11/Wayland acceptance sessions; verify the combined evidence covers each applicable spec scenario and record environment-specific failures explicitly. Accepted by the user on 2026-11-15 without a separate integrated run; `docs/acceptance.md` lists what has hands-on evidence and what rests on automated tests only.
- [x] 10.5 Reconcile every source feature inventory item with implementation and evidence; verify no placeholders or unverified behaviors are marked complete and declare full parity only when all items pass or the user explicitly approves each recorded scope exception.
