# Search index and query engine

Lookup runs against a read-only index file built once per corpus and
memory-mapped at launch. The format is in `src/core/indexformat.h`, the builder
in `src/core/indexbuilder.cpp`, the reader in `src/core/searchindex.*`, the
query engine in `src/core/queryengine.*` and the word list and spelling
suggestions in `src/core/lexicon.*`.

## Building

The application builds the index in the background on first launch and when
the corpus changes. From the source tree, inside `nix develop`:

```sh
build/bin/cald-tool build-index --corpus CALD3            # the application's index, if missing or stale
build/bin/cald-tool build-index --corpus CALD3 --force    # rebuild it anyway
build/bin/cald-tool build-index --corpus CALD3 --output /tmp/cald-test.cidx   # a separate, disposable index
```

The application's index is `~/.cache/cald3/index-<identity>.cidx`, where
`<identity>` is the first 16 hex digits of the corpus metadata identity (path,
size and modification time of every original file; see `data-format.md`). A
build of the supplied corpus takes about 3.6 s on the development machine,
peaks at about 610 MB of memory and writes a 129 MB file.

A build holds `<index>.lock`, so a second process building the same index
fails at once with a message rather than waiting. It writes a temporary
`*.building` file beside the destination, re-opens it with every section
checksum verified, and only then renames it over the destination. A failed or
cancelled build leaves the previous index untouched and removes its temporary
file. After a successful build of the application's index, index files of
other corpora in the cache folder are deleted. Index files can be deleted at
any time; they hold no personal data.

## Lifecycle at launch

At launch the corpus identity is computed from `stat` alone (about 2 ms) and the
matching index is opened. Opening checks the magic, format version, byte order,
file size, section table and identity, but not the section checksums, so it
takes about 2 ms. A missing file, another format version, a damaged header or
section table, or an index of another corpus starts a background build with
progress and Cancel; the window stays usable meanwhile. A content change that
keeps every file's size and modification time is not detected at launch:
`cald-tool verify-manifest` finds it, and `build-index --force` rebuilds.

## Contents

| Section | Content |
| --- | --- |
| Strings | UTF-8 pool; every text field is an (offset, length) reference into it |
| Headwords | label, search key and tooltip of all 41,886 headword rows, plus the rows sorted by search key |
| Entries, Anchors, Source URLs | 36,840 entries (id, fs path, title), 767,433 element ids with their entry and tag, 385,176 element URLs |
| Records (fs, as, st) | 134,229 / 201,681 / 80,250 ARL records: source id, display, context, highlight, resource id, class, anchor |
| Vocabulary, Token rows (fs, as, st) | normalized token keys sorted by bytes, each with its source token rows (68,559 / 63,375 / 1,978 tokens) |
| Postings (fs, as, st) | per token, in source order: record, structure and sorted positions, as variable-length integers (200,804 / 2,304,874 / 91,638 occurrences) |
| Path tables | per collection, an open-addressing hash table from virtual path to file row, and the path of every row |

Main, advanced and SMART records keep separate namespaces; rows with the same
spelling are not merged. Picture and SMART pages are small resources read on
demand through the path tables. The full-corpus tests (`tst_searchindex`) check
every count above, that headword order is sorted, that every entry's anchor
resolves to it, that every posting decodes within its record range, and that
every stored path resolves to its own row.

## Query semantics

Lookup searches the original token occurrences, not just entry titles, and
follows `search.js` and `common_search.js`:

- Outside SMART, `.;!()+,[:]<>^_`-{}~` are removed from the query and terms are
  folded: full case folding, compatibility decomposition, combining marks
  removed (`CAFÉ` finds `cafe`). SMART codes are matched as typed, so `"IID*"`
  finds the IID categories and `"iid*"` finds nothing. `/` separates words.
- Whitespace or `&` intersects terms, `|` joins alternatives, and a quoted
  phrase requires the words at adjacent positions in one structure of a record.
- `*` matches any run of characters and `?` one character, within a token.
  Advanced-search filter codes such as `|10|` are single terms.
- Results are the matching records in source order that belong to an entry;
  records with the same source id and the same display (ignoring a leading
  `<span>`) are listed once. A homograph's separately indexed contexts are not
  collapsed.

Examples: `look up`, `"look up"`, `run*`, `r?n`, `dictionary | thesaurus`,
SMART `"IID*"`, advanced `|15| |1|`.

Malformed queries produce these messages: "Unclosed quotation mark or
malformed expression." (`"`, `look/`), "A quoted phrase cannot be empty."
(`""`), "A search operator needs a word on each side." (`dictionary |`,
`cat && dog`) and "The query is too long." (over 1,000 characters).

`tests/data/search-golden.json` holds 2,248 queries in 22 classes (words,
inflections, case and accents, punctuation, intersections, alternatives,
phrases, each wildcard form, malformed expressions, SMART codes and prefixes,
advanced words and filters) with the records the Python prototype returned.
The prototype's semantics had been checked against the original JavaScript;
`tst_query` requires identical records in identical order, or the identical
error, for every query.

## Word list and suggestions

Typing positions the word list on the first headword, in search-key order,
whose key is not before the typed text's key (spaces and the characters
`.*?;!()+,[:]<>^_`-{}~` removed, then folded as above). Past the last key the
last headword is shown. Homographs are separate rows in source order.

Headwords that a typed query cannot reach because the query rule removes their
punctuation ("aide-mémoire", "geddit?", "2:1", "$64000 question") open through
the word list: their dictionary records are found by exact `<hw>` text, with
commas between digits ignored.

When nothing matches, up to eight headwords within a small edit distance (one
edit for up to four characters, two up to eight, three beyond; an adjacent
transposition counts as one) are offered, nearest first. Each suggestion takes
under 5 ms.

## Lookup thread

Queries and entry building run on one lookup thread
(`src/core/lookupthread.*`). Each request belongs to a channel; a new request
on a channel supersedes the previous one, which is skipped if it has not
started, sees its cancellation flag if it is running, and never delivers a
result. The query engine polls that flag during wildcard expansion and posting
merges.

## Performance

On the development machine with the corpus in the page cache, the golden
queries evaluate with a 95th percentile of 0.26 ms without wildcards and 1.8 ms
with them. `cald-bench` measures the same set in each hardware tier
(`performance.md`); on 2026-11-15 the reference tier gave 0.49 ms and 5.3 ms
and the minimum tier 3.2 ms and 13.5 ms, against engine targets of 10 ms and
50 ms (20 ms and 100 ms for the minimum tier).
