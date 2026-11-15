# Design

## Context

See `proposal.md` for motivation and the eight delta specs for behavior contracts. The repository contains the original CALD3 Windows distribution and OpenSpec scaffolding, with no native implementation or tests. The user's agreed direction is a native Linux shell with embedded rich-content rendering.

Observed inputs:

- `CALD3/chrome/cald3.jar` includes readable XUL, CSS, and JavaScript for the main dictionary, compact modes, supplements, lists, settings, recording, and exercises. `plugs.jar` supplies custom XBL controls. These reference Mozilla XPCOM and IDM Windows components and cannot run unchanged in a modern browser.
- `CALD3/cald3.data/` contains approximately 503 MB across headwords, entries, popup entries, includes, thesaurus, advanced search, pictures, thumbnails, audio, studies, exercises, and help.
- `config.cft` declares typed table fields and offsets, including UBYTE, USHORT, U24, ULONG, linked records, and null-terminated string columns. `config.cff` describes virtual directory and file relationships. Record paging and sentinel conventions still require fixture-level confirmation before deriving authoritative counts.
- Exploration decoded all blocks in the nine principal content archives in memory. Their catalogs contain little-endian uncompressed/compressed length pairs and their content uses zlib streams. Representative decoded data contains entry XML, sense XML, MP3, HTML, PDF, and ZIP help resources. This confirms decompression, not complete resource resolution or behavioral parity.
- Search JavaScript queries `fs.skn/arl.skn`, `as.skn/arl.skn`, and `st.skn/arl.skn`, normalizes input, deduplicates by entry and display context, and maps results to focused senses. Implementation inspection resolved `g_AS_Array` to `cald3.data/custom.jar!/custom/content/as.js`: seven filter groups and 99 values. Study topic definitions are in the same archive.
- `skAnnotation.js` and `skBasket.js` store annotations and lists in original Mozilla profile directories named `annotation` and `panier`; history and settings have additional source formats. No complete sample migrated profile has been verified.
- Recording uses a ten-second maximum; pronunciation Test buttons play UK/US reference audio. QUICKfind and SUPERwrite are separate compact modes; automatic capture relies on a Windows component.

## Goals / Non-Goals

**Goals:** Keep original corpus identity and cross-links, isolate platform dependencies, reuse source content without retaining the obsolete runtime, and make feature completeness auditable. Support a read-only corpus and a responsive desktop during cold indexing.

**Non-Goals:** Reproducing the old skin pixel for pixel, modifying original data, Windows/macOS ports, cloud synchronization, replacing Cambridge content with online definitions, or claiming a platform fallback is identical to automatic capture. These boundaries do not exclude any original user-facing dictionary or learning feature.

## Decisions

### 1. Python and PySide6 native shell

Use Python with Qt Widgets for the native shell, Qt WebEngine for entry/exercise/help HTML, Qt PDF for study documents, and Qt Multimedia for reference playback and recording. Qt provides both an [embedded web widget](https://doc.qt.io/qtforpython-6/PySide6/QtWebEngineWidgets/QWebEngineView.html) and an [integrated PDF viewer](https://doc.qt.io/qtforpython-6/PySide6/QtPdfWidgets/QPdfView.html); its [capture/recording APIs](https://doc.qt.io/qtforpython-6/PySide6/QtMultimedia/QMediaRecorder.html) support the audio design. Pin a tested dependency set during implementation instead of assuming any system Qt installation includes all modules.

This combines direct standard-library binary parsing, zlib, and SQLite with one UI toolkit. GTK/WebKit is viable but would require separate PDF and media integration. C++/Qt adds build complexity without an established native codebase to reuse. A browser-only shell would not implement the agreed native controls.

Layout at the repository root: the `src/cald_native/` package (one module per area: corpus, lookup, content, window, media, storage, capture, …) with its assets, `tests/`, `docs/`, `pyproject.toml`, and desktop assets. `CALD3/` contains only the original distribution and is ignored by version control, since the corpus is proprietary and supplied locally.

```text
Original CALD3 tables and JAR assets (read only)
                    |
          bounded corpus reader
           |                |
   resource resolver    index builder --> corpus SQLite cache
           |                                  |
     content adapter <--- application services/search
           |                         |
      embedded views <-------- native Qt shell
                                     |
                         user SQLite / audio / settings
                                     |
                           desktop capability adapters
```

### 2. Read the corpus in place; cache only derived data

Implement the documented source field types, page/sentinel handling, directory relationships, compressed-block catalog, and file offsets. Use memory-mapped or bounded reads and a bounded decompressed-block LRU; never inflate all audio or the corpus on every launch. Resolve file length and offset conventions against adjacent records and collection boundaries, with strict bounds checks. Handle both null-terminated text and binary assets without assuming one length convention fits both.

Use normalized identifiers `(corpus identity, collection, source id/path)` rather than row positions as application references. Validate references across entries, popups, includes, media, and learning resources. Resolve legacy virtual paths centrally and support nested ZIP help assets. Reject traversal, symlink escape, external XML entities, and oversized decompression. Fail individual collections gracefully with actionable diagnostics.

A bulk extraction copy would duplicate hundreds of megabytes, obscure provenance, and require writable installation files. Direct runtime use of DLLs would retain the obsolete platform dependency.

### 3. Separate search cache and durable personal state

Build a versioned SQLite corpus cache using original headword and ARL search records, typed advanced facets, SMART hierarchy, and source sense references. Use FTS5 for appropriate text indexes, explicit normalized columns for alphabetical/prefix lookup, and a translation layer for source query syntax. FTS syntax alone is not the source search contract. Derive normalization, wildcard/operator rules, spelling candidates, filter intersections, ordering, and deduplication from source resources and fixtures. Do not index only entry headings and call that full search parity.

Run building and heavy searches on workers with cancellation and request IDs so stale responses cannot replace newer queries. A fingerprint covers corpus manifests and streamed source checksums recorded during validation; file metadata invalidates the fingerprint fast path. Build a new database beside the active cache, verify it, then replace atomically. Detect concurrent builders with a cache lock.

Store caches under the user's cache location and a separate transactional `user.sqlite` under the user's application-data location. Store lists, memberships, notes, history, preferences, schema version, and import provenance; keep settings scoped by corpus where references depend on it. Use atomic migrations and pre-migration backups. A cache rebuild never modifies personal state. Old profile import is explicit, previews counts and failures, and uses provenance to avoid duplicates.

### 4. Adapt content through a narrow local resource protocol

Translate source XML into modern semantic HTML while preserving all meaningful nodes, labels, source IDs, sense anchors, and supplements. Resolve include fragments recursively with cycle detection. Replace `sk_img`, virtual links, and old chrome assets with validated application URLs and explicit actions. Maintain a tag/attribute coverage report; unknown meaningful content cannot silently disappear.

Serve resources with a dedicated Qt WebEngine URL handler rather than an HTTP server or unrestricted `file://` access. Use an isolated profile, request interception, a restrictive content policy, and a small validated bridge for entry lookup, audio, picture links, and native actions. Reject arbitrary file access, shell execution, and unsolicited network requests. Theme adapted HTML alongside native controls and provide predictable focus transitions and keyboard links.

Retain exercise HTML, prompts, supplied answers, styles, and useful logic, adapting browser APIs and event handling in an application-owned compatibility layer. Replace XPCOM and obsolete drag handlers; verify radio, multi-choice, click, type-in, dictation, select-box, drag/drop, and anagram behavior individually. A static rendering is insufficient. Scope JavaScript to exercise views; only adapted application scripts are allowed. Open PDF bytes in Qt PDF and translate supplied dictionary references through application navigation. Keep copy/print rendering separate from interactive controls.

### 5. Shared services across native views

Use one navigation model for main dictionary, QUICKfind, SUPERwrite, and content popups, retaining query, selected source ID/sense, and scroll context. Main layout has search/actions, a virtualized word/result pane, rich entry content, and native destinations for discovery, studies, exercises, lists, and notes. Compact modes use separate saved geometries and share lookup services.

Native media services own playback and recording state, stop overlapping playback, cap recording at ten seconds, stop capture on close, and manage temporary audio in user directories. Reference controls preserve UK/US distinctions. Copy and print share explicit scope models so selection, entry, results, and full-list actions do not accidentally operate on the same content.

### 6. Desktop integration is capability driven

Provide a command-line/desktop activation entry point for text lookup and an explicit clipboard action on every session. On X11, use supported selection and shortcut interfaces and test actual cross-application capture. Qt documents [X11 selection separately from the clipboard](https://doc.qt.io/qt-6/qclipboard.html). On Wayland, prefer the [GlobalShortcuts portal](https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.GlobalShortcuts.html) when the session implements it; a shortcut does not itself grant access to text in another application. Probe actual capabilities and compositor-approved integrations rather than equating session type with successful capture.

Keep automatic capture opt-in, ignore the application's own selection feedback, and expose unavailable capabilities in plain language. Include copy-then-lookup fallback and documented desktop shortcut activation. No unrestricted keylogger or silent screenshot/OCR substitute. If automatic capture cannot be reproduced on a target session, record that source behavior as unresolved; full parity cannot be declared without a working adapter or a user-approved scope exception.

### 7. Verify parity against source behavior, not screen presence

Maintain a feature inventory referencing archive members, source handlers, resource paths, original actions, native destinations, and test/manual evidence. Include all source controls, menu items, settings, compact-mode actions, exercise families, and learning assets. Generate resource manifests and check all links; cover representative rendered structures plus all unsupported-tag diagnostics. Meaningful automated tests exercise parsing boundaries, corruption, search semantics, state durability, bridge restrictions, and answer rules. Manual GUI acceptance covers audio devices, printing, accessibility, and X11/Wayland integration on named environments. No inventory item passes on a placeholder or screenshot alone.

## Risks / Trade-offs

The user approved rebuilding three source-missing SMART pages (IID, KJAA, F+B).
Use a lazy read-only overlay in the corpus resource API. Recover the exact
category labels from indexed `as.skn` senses and result membership from original
SMART token postings; preserve sense IDs and original result display markup.
Mark each page as reconstructed and its category hierarchy as unavailable.
Prefer original pages when present. Validation reports derived resources
separately, and an optional export provides the XML plus source-row/ID/checksum
provenance outside the original distribution. No inferred ancestors or sibling
relationships are added.

- Binary paging and file-boundary conventions are only partly verified -> Complete bounded-reader fixtures across every field width and collection before relying on counts or offsets.
- Legacy XBL transformations and source search-engine semantics are not portable directly -> Build explicit adapters and source-derived fixtures; unresolved behaviors stay on the parity ledger.
- Native controls plus embedded rendering increase dependencies and focus complexity -> Pin and smoke-test the complete Qt deployment, including WebEngine helpers, PDF, media, and keyboard traversal.
- Arbitrary cross-application text capture varies by session -> Capability probes and documented fallback retain lookup utility; unsupported automation remains a parity blocker.
- Complete decompression does not prove every PDF, nested help archive, picture hotspot, or exercise works -> Scan references and validate each content family, with catalog-wide coverage reports.
- Proprietary content is already supplied locally -> Package application code separately and reference the user's corpus, preserving attribution and avoiding embedding the corpus into install artifacts.

## Migration Plan

1. Add the port at the repository root beside the original `CALD3/` distribution; record checksums for original assets.
2. Install a tested dependency set and native launcher. Allow explicit corpus selection; detect `CALD3/` beside the checkout for in-repository launch.
3. Validate resources and build the disposable index with visible progress. Use bounded lazy resource access thereafter.
4. Create new user storage; offer previewed legacy import without writing to the old profile.
5. Run the feature ledger and full-corpus checks, then desktop/media/manual acceptance. Publish exact tested environments and unresolved items; do not label an incomplete result as full parity.
6. Roll back by removing the native installation and its cache. Retain original CALD3 and user-data backups; restoring a pre-migration user database restores the previous personal format.
