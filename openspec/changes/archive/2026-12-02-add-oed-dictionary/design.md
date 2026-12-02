# Design

## Context

See proposal.md for motivation. The state this design starts from:

- `Dictionary` (`src/app/services/dictionary.*`) owns one `cald::Corpus`, one `SearchIndex`, a `Lexicon` and the `LookupThread`. `IndexManager` keeps one index file per corpus identity in `~/.cache/cald3`. Eleven services call `corpus()` or `sharedCorpus()` directly. `EntryController`, `SearchModel` and `WordListModel` go through `index()`, `lexicon()` and `cald::QueryEngine`.
- `EntryDocument` (paragraphs laid out front to back on the lookup thread: first part, then the rest) is built only from CALD XML by `buildEntryDocument(const Corpus &, …)`.
- `.cidx` is a section container (header, section table, StrRef string pool, fixed-size record arrays, varint postings). `QueryEngine` works on one search collection of `ArlRecord`s with postings of (record, structure, positions).
- Personal data (SQLite, `SchemaVersion = 1`) scopes lists, notes and history by a `corpus` row keyed by the index content hash. Lists from one dictionary cannot hold items from another.
- `add-oed2-reader` provides `Oed2Data` (block decode, word ranges, about 1.5 ms per block), `discoverOed2()`, the entity table and `mapOed2Entities()`.

Measured on the disc, from the decoded SGML:

- 231,155 `<e>` main entries and 60,433 `<ve>` cross-reference entries, which sit between `<e>` elements. That gives 291,588 headword groups and 318,804 `<hw>`.
- Median entry 992 bytes, 99th percentile 24.7 KB. The largest entries are "set" (543 KB), "run" (443 KB), "take" (426 KB), "go" (386 KB) and "stand" (371 KB).
- 88 tag names. Senses are `s0`–`s7a/s7n` and `sn`, with `num=` attributes. Status is `st=obs|ali|err|spu` on `e`, sense and lemma elements. Cross-references are `<xr>` with `<x>` (headword, optional `<hm>` homograph), `<ps>`, `<xs>` (sense numbers), `<rx>` (prec./next), `<xi>` (lemma in the same entry) and `<xd>` (quotation date).
- Lemmas inside entries: `<bl>` (154K, bold derivatives and compounds), `<il>` (169K, italic phrases) and `<vf>` (247K variant forms).
- Pronunciations use 60 ASCII symbols (`"` and `%` for stress, `@` ə, `&` æ, `E` ɛ, `I` ɪ, `Q` ɒ, `V` ʌ, `U` ʊ, `S` ʃ, `Z` ʒ, `N` ŋ, `T` θ, `D` ð, `:` ː, …).
- The CALD3 index build peaks at about 610 MB and writes 129 MB. OED2 has 61 M words, roughly 30 times the CALD3 text.

## Goals / Non-Goals

**Goals:**
- One `Dictionary` front with two backends, so the services that are not CALD-specific stop depending on `cald::Corpus`.
- An OED2 index that the existing `QueryEngine` can evaluate, so query syntax and normalization stay the same code.
- The same latency budgets for OED2 entries that are 10 times larger than CALD's largest.
- One personal database whose items carry their dictionary.

**Non-Goals:**
- Field-restricted searches, date filters, value lists and keyword-in-context results (`add-oed-field-searches`). This design records the field of every posting so that change does not need to re-tokenize.
- Display options that hide quotations or etymologies. Possible later; nothing here prevents it.
- More than one OED2 source, or more than two dictionaries in the UI. The backend interface does not limit the count. The settings and menus show two.

## Decisions

### 1. Backend interface behind `Dictionary`

Add `cald::DictionaryBackend` (in `src/core`), with `kind()` (Cald3, Oed2), `identity()` (the index content hash, as now), `index()`, `lexicon()`, `buildEntry(id, style, options)`, `resolveLink(href)`, `entryLabel(id)` and `capabilities()` (a flag set: thesaurus, advanced filters, pictures, study, exercises, audio, practice). `Cald3Backend` wraps `Corpus`. `Oed2Backend` wraps `Oed2Data` and its index. `Dictionary` holds `std::shared_ptr<DictionaryBackend>` for each configured source and exposes the active one. `corpus()` stays for the CALD-only services and returns null while OED2 is active.

The inactive backend stays open once it has been opened. Opening OED2 takes about 22 µs and maps the index, so keeping it costs no private memory, and switching back does not reopen or re-check. That is what makes the cross-dictionary navigation budget reachable. "One active backend" therefore means one is shown and used for lookup. Lookup jobs capture the backend `shared_ptr` they started with, as they now capture `Corpus`, and a switch cancels the lookup channels as `openCorpus` does today.

*Alternative:* replace the backend on every switch, as the proposal first described. Rejected: a switch would reopen the index and rebuild the lexicon keys (tens of milliseconds for 291K headwords), and Back across dictionaries would miss the 100 ms budget.

*Alternative:* make `Corpus` polymorphic. Rejected: `Corpus` is the CALD virtual file system. Its users (pictures, study, exercises, thesaurus) are exactly the CALD-only features, and they keep using it unchanged.

### 2. Each service is either shared or CALD-only

Shared (move to the backend): `EntryController`, `SearchModel`, `WordListModel`, `PersonalLibrary`, `SessionState`, `OutputControl` (print and copy), `EntryView` and `EntryAccessible` (they use `EntryDocument` only), and `DesktopControl` (lookup commands).

CALD-only (keep `corpus()`, disabled when it is null): `ThesaurusBrowser`, `AdvancedFilters`, `PictureBrowser`, `CorpusImageProvider`, `StudyBrowser`, `ExerciseBrowser`, `AudioPlayer`, `PracticeSession`, and the CALD parts of `HelpBrowser` and `WebContent`. QML reads `Dictionary.capabilities` to show actions, pages and settings.

### 3. OED2 index: the `.cidx` container with its own sections

The container, header, string pool, section checksums, lock, temporary file and rename steps are reused. Header `metadataIdentity` = SHA-256 of the source path, size and mtime, plus the `OED2.DAT` extent offset and size. It is checked at launch without reading the data. `contentHash` = SHA-256 of the `OED2.DAT` bytes, computed during the build. It is the same for the image, the extracted folder and the bare file, so personal data survives a change of form. A different form or path only rebuilds the index.

A new header magic `OEDIDX1\0`, or a kind field in `reserved`, stops `SearchIndex::open` from mistaking one dictionary's index for the other's. The format version starts at 1 for OED2 and is independent of CALD's.

Sections:
- `OedEntries`: one record per `<e>` and `<ve>` in stream order, holding the first word, the word count, the kind (main or cross-reference), the status, a label StrRef (headwords joined by ", " with the homograph number) and a part-of-speech StrRef.
- `OedSenses`: one record per sense element, holding the entry, the level, the number label (for example "A.II.3.b"), the status and the word offset in the entry. The sense id is the sense's ordinal in its entry, so `<entry ordinal>.<sense ordinal>`. These ids are stable for a given disc, and the disc never changes.
- `Headwords` and `HeadwordOrder`: the existing layout, one row per `<hw>`, sorted by folded key. Ties keep stream order. `Lexicon` works on them unchanged.
- Two search collections in the existing layout (records, vocabulary, token rows, posting offsets, postings): `OedForms` (headwords, variant forms, `<bl>`, `<il>`; one record per form, linked to entry and sense) and `OedText` (one record per sense or entry section: head, variant forms, etymology, each sense's definition and its quotations). The posting's `structure` field records the element kind: definition, etymology, quotation text, author, work, cited form and so on. Lookup and full-text search ignore it. `add-oed-field-searches` filters on it.
- `OedLinks`: resolved cross-references. For each `<xr>` in stream order, the target entry and sense, or `NoEntry`. The renderer reads it instead of resolving at display time.

`SearchCollection` gains `OedForms` and `OedText` values. `QueryEngine` gets the collection's records through `SearchIndex` as now. Its deduplication of CALD display spans does not apply, and the OED2 records leave `displayBody` at 0.

*Alternative:* a separate format and engine for OED2. Rejected: it would duplicate wildcard, phrase and cancellation code that is already tested against the CALD golden results.

*As built (2026-11-29):* an entry is located by its first word, word count, the byte offset of `<e>` in that text and its byte length, since entries start inside words; a sense by its byte offset in the entry. `Entries` and `Anchors` hold one row per OED2 entry and sense, so `QueryEngine` and the services read both kinds alike, and `OedHeadwordEntries` gives each word-list row its entry. A later headword written with a leading hyphen ("avocet, -set") is a variant form, not a word-list row. Form records store their folded key, and lookup lists forms that equal the whole query first, headwords before forms inside other entries. Greek inside `<gk>` is indexed and shown as Greek, from the OED's ASCII key. See `docs/search-index.md`.

### 4. Bounded-memory index build

Building the CALD3 way would hold every posting in memory, and 61 M positions with their records would exceed 2 GB. The OED2 builder instead:

1. Decodes blocks in parallel on a `QThreadPool` (a fixed worker count, at most 4 threads), maps entities, and tokenizes with the shared `normalize` folding. A small SGML scanner keeps a stack of elements across block boundaries.
2. Writes postings for every 256 blocks as a sorted run (token id, record, structure, positions) into a temporary file beside the output.
3. K-way merges the runs into the posting sections, then writes the vocabulary, headword and link sections and verifies every checksum, as CALD does.

Target: a peak below 640 MB, the CALD3 build's level, and a build of no more than 3 minutes on reference-tier hardware. Progress is reported per block during decoding and per run during the merge. Cancellation is checked between blocks and between merge steps. Run files are deleted on success, on failure and on cancellation.

Cross-reference resolution runs after the entry and sense tables exist (decision 7).

*As built:* 33 to 46 s, a peak of 623 to 628 MB private memory and a 572 MB index on the development machine; 31 run files of 297 MB in all.

### 5. OED2 entry rendering into `EntryDocument`

`buildOed2EntryDocument(data, index, entry, style, options)` decodes the word range of the entry, at most 8 blocks for "set", which takes about 12 ms. Decoded blocks are already cached. It maps entities and walks the SGML with a stack-based scanner. It produces `EntryParagraph`s, anchors (entry and each sense, named by sense id), links (resolved through `OedLinks`) and highlight ranges.

Layout follows the existing split. The first part goes through the target sense plus one screen. The rest is laid out after the entry is shown. For the 543 KB entry, the scanner must not build paragraphs past the first part before the entry is shown. So the builder runs as a resumable walk that stops after the first part, and the `EntryRest` job continues from the saved stack. This is the one structural change to `EntryDocument` building, and the entry-largest benchmark checks it.

The element styles are a table in `oed2render.cpp`, with one row per tag name. Every one of the 88 tags has a row, and an unknown tag renders its text plainly. Inline elements (`hw`, `qd`, `a`, `w`, `i`, `b`, `sc`, `su`, `in`, …) set formats. Block elements (`s0`–`s7n`, `sn`, `qp`, `pqp`, `q`, `n`, `p`, `l`, `table`, `verse`, `etym`, `vfl`) start paragraphs with an indent by level. `etym` is wrapped in brackets as in print. Status signs: `obs` †, `ali` ‖, `err` ¶, `spu` with the label "spurious". `&tab.` inside `<table cols=N>` becomes tab stops computed from the column count.

The full-disc completeness check (spec "Text completeness") renders every entry. It compares the paragraph text, with layout-only control slots removed, against the mapped source text with tags removed and whitespace collapsed.

*As built:* the first part is the target sense and about a screen beyond it (6,000 characters, at most 30,000), built after a tag-only skip to the sense's offset. Rather than continuing a saved walk, the `EntryRest` job builds and lays out the whole entry, which then replaces the first part with the same paragraph at the same place on screen. A first part is always marked partial (even when it reaches the end), so it is never cached as the entry. "set v.¹" opened at its last sense shows in about 1 ms of building. A long entry opened at its head is built the same way, through about a screen from its start, stopping only at a paragraph boundary: built whole, the five largest entries took up to 180 ms at the reference tier before their first frame, and now take under 20 ms (95th percentile). A relayout while a first part is shown (the scroll bar appearing changes the width) counts the paragraph it keeps from the first part's sense, since it builds the whole entry.

### 6. Pronunciation table

`src/core/oed2-phonetics.tsv` (symbol, IPA, evidence) is loaded like the entity table, from a Qt resource. It is applied only inside `<ph>`, after entity mapping. Multi-character symbols such as `eI` stay as their two IPA letters. Only single ASCII symbols are mapped, which keeps the table at the 60 symbols the disc uses. The full-disc check fails on a symbol outside the table.

*As built:* the table has the 62 symbols the disc uses. `+` (only before `~`) draws nothing and `~` is a combining tilde over the letter before; `:` is the length mark ː.

### 7. Cross-reference resolution

Done at build time, in this order:
1. `<rx>prec.|next` → the previous or next `<e>`/`<ve>` in stream order.
2. `<xi>` → the `<bl>`/`<il>` in the same entry with the same folded text, otherwise unresolved.
3. `<xd>` → the quotation in the same entry with that date (`<qd>`). The link targets the quotation's sense, and the sense table carries quotation anchors for this.
4. `<x>` → headword candidates by folded text. These are narrowed by `<hm>` when present, then by `<ps>` (matching the part-of-speech label prefix), and then `<xs>` selects the sense whose number path ends with the given labels. With several candidates left, the first in stream order is used, as the printed dictionary orders homographs.

`cald-tool oed-links` reports the counts and the unresolved list. The resolution rate is recorded in `docs/oed2-format.md`. The spec only requires that unresolved references show as plain text. A rate under 95% is treated as a defect to investigate, but it does not block the change.

*As built:* headwords are compared with a leading or trailing hyphen kept, so affixes find affixes; with sense numbers, a candidate that has that sense is preferred, then one whose first headword it is. Sense numbers alone (`<xr><xs>2</xs></xr>`) refer to this entry, "quot." alone to the next quotation when it is in the same sense, and a lemma missing from the entry is looked for in every entry. 98.0 % of the 577,343 references resolve; the counts are in `docs/oed2-format.md`.

### 8. Lookup and full-text scopes

In OED2, Enter searches `OedForms`. A scope control next to the search field ("Headwords" / "Full text") switches to `OedText`, is shown only for OED2 and is remembered in the session. Results are listed in index order: forms by folded key, full text in stream order. The result model is the existing virtual one, so a full-text search for "the" (hundreds of thousands of senses) loads rows on demand. Spelling suggestions come from `Lexicon::suggestions` over the OED2 headwords.

### 9. Personal data schema 2

Schema 2 (`SchemaVersion = 2`) is the only personal-data format. It is created in an empty database; a schema 2 database opens; any other version is refused with "not recognized", and the file is left as it is. There is no conversion from an earlier format and no backup step before one.
- `list` has no `corpus_id`; `name_key` is unique across dictionaries.
- `list_item` carries `corpus_id` in its primary key.
- `note` is keyed by corpus. The notes view lists all corpora.
- `history` is keyed by `(position)` with a `corpus_id` column: one sequence across dictionaries.
- `corpus` has `kind` (cald3/oed2) and `label` (shown next to items).

Items whose corpus is not configured stay in the database and show the inline "source not reachable" message from the spec.

*As built:* `history` keeps one row per page with its corpus, and the rows of a dictionary that is not open are kept by their corpus id. The history position, the selected list and the search scope are saved once (`Session`); each dictionary's last query, entry, sense and reading position are saved under its content hash and shown again on a switch, also after a restart. The page a switch shows again becomes the current page of the history, so Back from the next page returns to it (the walkthrough found Back going to an earlier page of the same dictionary). Each history page records the identity of the source it was opened from. Replacing or removing a source keeps the history, in memory and saved (the code review found it cleared and saved empty, losing both dictionaries' rows): only that source's documents, reading and page on screen are dropped, its jobs are cancelled, and a page of a source no longer configured does not open. Back and Forward move the history position only once the page can open, and keep the reading of the dictionary being left.

### 10. Settings and discovery

kcfg gains `OedSource` (Path) and `ActiveDictionary` (Enum: Cald3, Oed2). `main.cpp` adds `--oed PATH` next to `--corpus`, and uses `discoverOed2(explicit, Settings::oedSource())`, which honours `CALD_OED`. An OED2 source given on the command line becomes active for that run. Per-dictionary session state (query, entry, scroll, scope) is stored under a group per dictionary kind in the existing state file.

### 11. Benchmark

`bench/` gains an `--oed` source and OED2 workloads: typing, lookup ("set", "run", "take", "go", "stand" and a fixed sample of 200 headwords), wildcard ("*ometer", "un*ness"), full text ("Momus", "\"land speculations\""), navigation (links, Back, Forward, cross-dictionary Back), launch with OED2 active, largest-entry build and scroll. Each budget is reported per dictionary as `<budget>` and `oed_<budget>`. The OED2 results are marked not comparable when the disc or its current index is missing.

*As built:* the OED2 workloads run in one benchmark child with OED2 active and CALD3 open beside it, plus a launch child with `--oed`. Scrolling "set v.¹" steps the content on each presented frame. Without the disc or its current, complete index every `oed_` result is reported as not measured and the run as not comparable (exit status 2), never as failed. The largest-entry budget for OED2 times both the last sense (first part) and the head of each entry. The memory child replays 400 lookups (the five largest entries among them) and 50 cross-references each followed by Back, 500 in all, with both dictionaries open. `oed_lookup_paused` submits the largest words 130 to 300 ms after typing, while the word list's prefetch runs (added after the code review found lookups waiting up to 455 ms behind it at the minimum tier). The prefetch is background work on the lookup thread: it reads as cancelled whenever another request waits, the OED2 renderer checks every 512 tokens, and it lays out a few screens at a time.

## Risks / Trade-offs

- [Wildcard queries over a vocabulary of more than 1 M tokens, many of them old spellings, could exceed 150 ms for the first results and 500 ms for the complete list] → Measure first with the CALD `matchingTokens` linear scan. If it is too slow, add a suffix-sorted token array for leading `*`. Only if that still fails, relax the budget, with the evidence recorded as the responsiveness spec requires.
- [The first part of "set" may not fit the 100 ms lookup budget if the scanner must parse from the entry start to a late target sense] → The scanner skips quickly (no paragraphs built) up to the target sense's word offset from `OedSenses`, then builds. Decoding 8 blocks is about 12 ms.
- [Index build time and disk use: an estimated 300–450 MB index] → Delta-encode record rows in OED2 postings (a flag in the section, readers branch once per token). Report the size in the docs. The cache folder can be cleared from the settings as today.
- [Heuristic cross-reference resolution can link to the wrong homograph] → Homograph number and part of speech are used whenever present. The tool report lists ambiguous resolutions as well as unresolved ones, for review.
- [Keeping both backends open doubles mapped address space] → File-backed and shared, so it does not count against the 200 MB private-memory ceiling. The memory benchmark measures with both open.
  *As found:* mapped index pages do count. A clean page of a file that no other process maps is private, and on this host each fault maps a whole page-cache folio (about 95 KiB; `MADV_RANDOM` does not change it). A lookup of "set" read one anchor row, one record and its strings for each of 618 results and mapped 17 MB of the anchor table alone; the first measurement peaked at 305 MB. Remedies: the lookup thread now releases the registered mappings after every request, once its result is queued (about 1 ms with 50 MB mapped), and trims the heap at most once a second; an OED2 search reads each result's entry from its source id instead of the anchor table; the entry cache holds one document per entry and at most 200,000 characters besides the current one (a laid-out document costs about 140 bytes per character); and the spelling-suggestion keys share one buffer (15 MB for OED2 before). The peak is now 150 to 190 MB on both tiers, against 200 MB (`docs/performance.md`).
- [The `spu` sign and some phonetic symbols rest on reading the text, not on the original viewer] → Each table row records its evidence, as the entity table does.

## Rollout

1. Personal data written before this change is not converted. The application reports its format as not recognized and leaves the file; moving the file away starts with empty personal data.
2. The CALD3 index format is unchanged, so no CALD rebuild is needed.
3. Users without an OED2 source see no change apart from the dictionary settings and the source names next to their items.

## Open Questions

- Settled: the IPA of every pronunciation symbol, from the glyphs of Times New Roman Phonetics (see decision 6, as built).
- Whether the full-text scope should rank headword-field matches first. Stream order is the default. Ranking belongs with the field searches change if it is wanted.
