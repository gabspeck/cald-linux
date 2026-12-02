# Tasks

## 1. Dictionary backend interface

- [x] 1.1 Add `cald::DictionaryBackend` with kind, identity, index, lexicon, entry building, link resolution, entry label and capability flags (design decision 1), and `Cald3Backend` wrapping `Corpus`. Verify that `tst_corpus`, `tst_entrydocument`, `tst_lexicon` and `tst_query` pass unchanged.
- [x] 1.2 Make `Dictionary` hold one backend per configured source plus the active one, keep the inactive backend open, cancel the lookup channels on a switch, and expose `capabilities` and `activeKind` to QML. Verify with a new `tst_dictionary` case that switches between two synthetic backends, checks that a job started before the switch keeps its backend alive, and checks that its result is dropped.
- [x] 1.3 Move `EntryController`, `SearchModel`, `WordListModel`, `OutputControl`, `DesktopControl` and `SessionState` to the backend interface. Leave the CALD-only services on `corpus()`, disabled when it is null (design decision 2). Verify that the full ctest suite and the CALD3 full-corpus tests (`CALD_TEST_CORPUS`) pass, and that `cald-bench` CALD3 results stay within their budgets.

## 2. Sources, settings and personal data schema 2

- [x] 2.1 Add the `OedSource` and `ActiveDictionary` settings and the `--oed PATH` option to the application, and use `discoverOed2` with `CALD_OED`. Verify with a launcher test that `--oed` and `CALD_OED` open OED2 active, and that the saved source is used otherwise.
- [x] 2.2 Make schema 2 the only personal-data format (design decision 9): create it in an empty database, open a schema 2 database, and refuse any other version without changing the file. Remove the v1 → v2 conversion, the pre-upgrade `VACUUM INTO` backup and their tests. Verify with `tst_personaldata` cases: an empty database gets schema 2, a schema 1 database is refused with the "not recognized" message and stays byte-identical, and a schema 2 database opens.
- [x] 2.3 Store each item's source dictionary in `PersonalLibrary` and `SessionState`, and show each dictionary's label in the list, note and history rows. Store the session state per dictionary (query, entry, scroll, scope). Verify with `tst_personaldata` cases for a mixed list and for notes on the same entry id in two dictionaries.
- [x] 2.4 Document schema 2 in `docs/personal-data.md`, stating that earlier formats are not converted, and remove the backup and rollback procedure. Verify that the document names no conversion, backup or restore step.

## 3. OED2 index format and build

- [x] 3.1 Define the OED2 index magic, kind and sections (`OedEntries`, `OedSenses`, headwords, the `OedForms` and `OedText` collections, `OedLinks`) in `indexformat.h`, with delta-encoded record rows in OED2 postings. Make `SearchIndex::open` refuse an index of the other kind. Verify with `tst_searchindex` cases that read a hand-built OED2 index and that refuse a CALD index opened as OED2 and the reverse.
- [x] 3.2 Write the SGML scanner that carries the element stack across block boundaries and yields entries (`<e>`, `<ve>`), headword groups, senses with level, number and status, lemmas (`<vf>`, `<bl>`, `<il>`) and text runs tagged with their element kind. Verify on synthetic discs from `oed2fixtures.h` with elements split by block boundaries, and in the full-disc test that it finds 231,155 main entries, 60,433 cross-reference entries and 318,804 headwords.
- [x] 3.3 Implement the bounded-memory build: parallel block decoding, sorted runs every 256 blocks, a k-way merge, checksum verification and rename, the lock, progress, cancellation, and cleanup of the run files (design decision 4). Verify with synthetic discs that cancellation and failure leave the previous index and no temporary files. On the full disc, record the build time, peak memory and index size in `docs/search-index.md` against the 3-minute and 640 MB targets.
- [x] 3.4 Compute `metadataIdentity` from the source path, size, mtime and extent, and `contentHash` from the `OED2.DAT` bytes. Verify that the image and the extracted file give different metadata identities and the same content hash on the full disc, and the same on synthetic discs.
- [x] 3.5 Run OED2 index builds through `IndexManager` with the existing states, progress and the "previous index stays in use" rule. Add `cald-tool oed-build-index [--force] [--output FILE]`. Verify with `tst_oed2tool` cases for build, an up-to-date index, `--force`, a cancelled build and an output path inside the source (refused with exit 64).

## 4. OED2 lookup and full-text search

- [x] 4.1 Let `QueryEngine` evaluate the `OedForms` and `OedText` collections with the existing normalization, wildcards, alternatives and phrases, with deduplication by entry and sense. Verify with `tst_query` cases on a synthetic OED2 index: variant form, `<il>` phrase, wildcard, a phrase that must be adjacent, and a cancelled query.
- [x] 4.2 Build the OED2 `Lexicon` order from folded keys (case, accents, stress marks, ligatures) with ties in stream order, and spelling suggestions. Verify with `tst_lexicon` cases: "encyclopaedia" positions on "encyclopædia, encyclopedia", homographs of "set" stay separate rows, and a misspelling gets suggestions.
- [x] 4.3 Add `cald-tool oed-search QUERY [--full-text]`, printing headword, part of speech and sense per result. Verify with `tst_oed2tool` cases on a synthetic disc, and in the full-disc test that "deputte" lists "depute", "iterative function" lists "iterative" at its sense, and a full-text search for "Momus" lists senses of other entries.
- [x] 4.4 Document the OED2 index sections, the forms and text collections and the scopes in `docs/search-index.md`. Verify that the documented section list matches `cald-tool oed-build-index` counts on the full disc.

## 5. OED2 entry rendering

- [x] 5.1 Create `src/core/oed2-phonetics.tsv` (symbol, IPA, evidence) for every symbol used in `<ph>`, loaded as a resource and applied only inside `<ph>`. Verify with a test that loads it, rejects duplicates, maps `&k"sEpt@blI` to "ækˈsɛptəblɪ", and in the full-disc test finds no unmapped symbol.
- [x] 5.2 Implement `buildOed2EntryDocument` with the style table for all 88 tag names, sense levels and numbers, status signs, the bracketed etymology, quotations, tables with column tab stops, fractions, sub- and superscripts, verse, anchors per sense and quotation, and highlight ranges (design decision 5). Verify with `tst_oed2entry` golden cases built from synthetic SGML for each element group.
- [x] 5.3 Make the builder a resumable walk that stops after the target sense plus one screen and continues in the `EntryRest` job. Verify with a test that the first part of a synthetic 600 KB entry targeting its last sense builds no paragraphs before that sense, and that first part plus rest equals a full build.
- [x] 5.4 Add `cald-tool oed-entry HEADWORD|ORDINAL` printing the rendered text, plus a full-disc completeness check in `cald-tool oed-validate --render` that compares every entry's rendered text with its mapped source text. Verify that the check passes on the full disc and fails on a synthetic disc with a tag the style table drops.
- [x] 5.5 Describe OED2 rendering and the phonetics table in `docs/entry-rendering.md` and `docs/oed2-format.md`. Verify that the documented sign for each status matches `cald-tool oed-entry` output for "momurdotes" (obsolete) and "Momus" (not naturalized).

## 6. Cross-references

- [x] 6.1 Resolve cross-references at build time into `OedLinks` (prec./next, `<xi>`, `<xd>`, and `<x>` with homograph, part of speech and sense numbers; design decision 7), and render resolved references as links and unresolved ones as plain text. Verify with synthetic cases for each kind, including one with an ambiguous homograph and one with no target.
- [x] 6.2 Add `cald-tool oed-links` reporting resolved, unresolved and ambiguous counts as JSON, with each unresolved reference listed by entry. Verify with `tst_oed2tool`, then run it on the full disc and record the counts in `docs/oed2-format.md`. Under 95% resolved, open a follow-up note listing the largest unresolved groups.

## 7. Application interface

- [x] 7.1 Add the dictionary settings page: CALD3 folder and OED2 source choosers, reachability state, removal, and in-place errors for unusable choices. Verify with the QML tests that an invalid choice keeps the previous configuration and shows its message without a dialog.
- [x] 7.2 Add the switch command to the hamburger menu and the menu bar with a shortcut. Put the active dictionary's name in the window title and the search field placeholder. Restore each dictionary's query, entry and scroll on return, and close CALD-only pages on a switch. Verify with QML tests for switch and return, a switch from the thesaurus page, and the active dictionary restored at launch.
- [x] 7.3 Hide CALD-only commands, pages, shortcuts, entry buttons and settings while OED2 is active, using `Dictionary.capabilities`. Verify with a QML test that lists every menu action with OED2 active and finds no CALD-only command, and that their shortcuts do nothing.
- [x] 7.4 Add the Headwords / Full text scope control for OED2, remembered in the session, with matching words highlighted when a full-text result opens. Verify with a QML test that a full-text search for "Momus" opens a result with the highlight, and that the control is absent with CALD3 active.
- [x] 7.5 Make the launcher lookup and clipboard commands, the compact window and double-click lookup use the active dictionary, and fall back to the other dictionary with a passive message when the active one is unreachable at launch. Verify with launcher tests for clipboard lookup with OED2 active and for an unmounted OED2 source at launch.
- [x] 7.6 Add the OED2 acknowledgment to the About page, and add the settings page, the switch command and the scope control to `docs/hig-conformance.md` and `docs/interface.md`. Verify that the HIG checklist has a reviewed row for each, and that the About page shows the disc version when OED2 is configured.

## 8. Opening items across dictionaries

- [x] 8.1 Make opening a list item, note or history entry from the inactive dictionary switch dictionaries and open it at its sense, and make Back and Forward switch the same way. Verify with QML or controller tests for each item kind and for Back across dictionaries.
- [x] 8.2 Show the inline "source not reachable" message, with a link to the dictionary settings, when an item's dictionary is missing, and keep the item. Verify with a test that moves the synthetic OED2 source away and opens an OED2 list item.

## 9. Benchmark and budgets

- [x] 9.1 Add the `--oed` source and the OED2 workloads to `cald-bench` (design decision 11), with `oed_` budget names and not-comparable marking. Verify with `tst_benchsystem` cases that a missing disc or a stale OED2 index is reported as not comparable.
- [x] 9.2 Run `cald-bench` with OED2 on the reference tier and the minimum-tier profile. Fix what exceeds a budget, using the remedies under Risks / Trade-offs. Relax a budget only with the measurements recorded in the responsiveness spec delta. Verify by committing `docs/benchmark-reference.json` and `docs/benchmark-minimum.json` with every `oed_` budget met or recorded as relaxed.
- [x] 9.3 Measure private memory over 500 OED2 lookups and navigations with both backends open, and record it in `docs/performance.md`. Verify that it stays at or below 200 MB.

## 10. Integration checks

- [x] 10.1 Run the full ctest suite with `CALD_TEST_CORPUS` and `CALD_TEST_OED` set (disc image, extracted folder and `OED2.DAT`), and verify that every test passes.
- [x] 10.2 Walk through the spec scenarios in the running application with both dictionaries configured: switch and return, a mixed list, Back across dictionaries, the largest entries, full text, and an unreachable source. Record the walkthrough in `docs/acceptance.md`.
- [x] 10.3 Run `openspec validate add-oed-dictionary --strict` and verify that it passes.

## Workflow follow-up

- Archive this change after review, then propose `add-oed-field-searches`.
