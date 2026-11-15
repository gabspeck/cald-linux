# Proposal

## Why

CALD3 contains a complete offline dictionary and learning suite, but its executable and custom Mozilla components depend on an obsolete Windows runtime. A modern native Linux port will preserve access to every user-facing feature and the supplied content through a maintainable desktop application.

## What Changes

- Add a native Linux application at the repository root, leaving `CALD3/` as the unchanged original Windows distribution and data. Use native controls with embedded rendering for rich entries and exercises, and an integrated PDF viewer for study pages, as agreed during exploration.
- Read the supplied SKN tables, compressed content, XML, MP3s, pictures, PDFs, and support resources without Windows DLLs or Wine; build a disposable local search index.
- Preserve dictionary browsing/search, spelling assistance, SMART thesaurus, advanced filters, linked entry supplements, pronunciation playback and recording, pictures, study pages, and every exercise interaction family the supplied exercises use.
- Preserve notes, vocabulary lists, history, preferences, copy/print actions, help, QUICKfind, and SUPERwrite. Look up text from other applications through the clipboard on explicit user action (in the application, through the launcher, or a desktop shortcut); automatic capture of text selected in other applications is not carried over.
- Deliver a modern keyboard-accessible interface, offline operation, installation instructions, and a source-to-port feature parity inventory. Full completion requires every inventory item to have implementation and verification evidence; unavailable desktop automation must remain an explicit limitation rather than be counted as exact parity.

## Capabilities

### New Capabilities

- `dictionary-data`: Validated read-only access to the original corpus, resources, and rebuildable indexes.
- `dictionary-lookup`: Browsing, search, spelling suggestions, entry rendering, supplements, and navigation.
- `lexical-discovery`: SMART thesaurus, advanced search, and interactive picture dictionary.
- `pronunciation-practice`: UK/US playback, autoplay, and microphone recording/comparison.
- `learning-content`: Study PDFs and the interactive exercise families used by the supplied exercises.
- `personal-library`: Persistent lists, annotations, history, preferences, and supported legacy data migration.
- `desktop-integration`: QUICKfind, SUPERwrite, cross-application lookup, copying, and printing.
- `native-application`: Native shell, accessibility, offline lifecycle, help, packaging, and parity acceptance.

### Modified Capabilities

None. This project currently has no main capability specifications.

## Impact

Implementation adds application source, tests, dependency metadata, launch/install assets, and documentation at the repository root (`src/`, `tests/`, `docs/`, `pyproject.toml`, `README.md`). `CALD3/` holds only the original distribution; no native files are added under it, and `CALD3/chrome/`, `CALD3/components/`, and `CALD3/cald3.data/` remain inputs, not modification targets. Proposed dependencies are Python, PySide6/Qt Widgets, Qt WebEngine, Qt PDF, Qt Multimedia, SQLite, and jeepney (pure-Python D-Bus, for the portal global shortcut, whose shortcut list QtDBus cannot marshal from Python); optional desktop integration adapters depend on the session's available interfaces. Runtime state and indexes live in user directories, allowing a read-only original distribution. No network service or Windows compatibility runtime is required.
