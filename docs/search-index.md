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

## OED2 index

OED2 has its own index, built from the decoded disc text by
`src/core/oed2index.cpp` into the same container with its own magic
(`OEDIDX1`) and format version, so neither dictionary opens the other's
index. From the source tree:

```sh
build/bin/cald-tool oed-build-index --oed DISC.iso            # the application's index, if missing or stale
build/bin/cald-tool oed-build-index --oed DISC.iso --force    # rebuild it anyway
build/bin/cald-tool oed-build-index --oed DISC.iso --output /tmp/oed2.cidx   # a separate, disposable index
```

The application's index is `~/.cache/cald3/oed2-<identity>.cidx`. The
identity is the SHA-256 of the source's canonical path, size and modification
time and of the data file's offset and size inside it, so it is computed from
`stat` alone. The header's content hash is the SHA-256 of the `OED2.DAT`
bytes, computed during the build: the disc image and the same `OED2.DAT`
copied out of it give different identities (and so separate index files) and
the same content hash, `9fc25508…` for the supplied disc. Rebuilding one
dictionary's index deletes only that dictionary's older index files.

The text is 61 million words, about 30 times the CALD3 text, so the build
keeps memory bounded. Blocks are decoded ahead on up to four threads and the
SGML is read in order on one, keeping the element stack across block
boundaries. Full-text postings (token, record, field, position) are sorted and
written as a run file beside the output every 256 blocks (31 runs on the
supplied disc), then merged token by token into the posting section, which is
written to the output as it is produced. Every other table is held in memory
and written once the text has been read. The run files are deleted on
success, failure and cancellation. Cancellation is checked between blocks and
during the merge; the lock, the temporary `*.building` file, the checksum
verification and the rename work as for CALD3.

Measured on 2026-11-29 on the development machine (Intel Core Ultra 7 356H,
16 threads, disc image on an SSD), against the targets of 3 minutes and
640 MB:

| Build of the supplied disc | Measured |
| --- | --- |
| Time | 33 to 46 s |
| Peak private memory (anonymous resident) | 623 to 628 MB |
| Index size | 572 MB |
| Temporary run files | 31, 297 MB in all, deleted after the merge |

Peak memory is close to the target. It comes mostly from the full-text token
map (1.45 million tokens), the 889,034 form records and the tables written at
the end; the posting data itself never needs to be held.

### OED2 contents

Entry ordinals count `<e>` and `<ve>` elements in stream order. An entry's id
is `e<ordinal>`, a sense's `e<ordinal>.<sense>` (1-based in its entry) and a
quotation's `e<ordinal>.q<quotation>`. The disc never changes, so these ids are
stable and are what lists, notes and history store.

| Section | Content (supplied disc) |
| --- | --- |
| Strings | UTF-8 pool, as for CALD3 |
| Entries, Anchors | 291,588 entries (231,155 main, 60,433 cross-reference) with id and label; 915,007 anchors, one per entry and per sense, sorted by id |
| OedEntries | per entry: first word and word count on the disc, the entry's byte offset and length in that text, label (headwords joined by ", "), part of speech with the homograph number as a superscript, homograph number, kind, status, and its first sense and link |
| OedSenses | 623,419 senses: entry, level (0–7 for `s0`–`s7a`/`s7n` and `sgk`, 8 for `sn`), number path of the open senses ("A.II.3.b"), status and byte offset in the entry |
| Headwords, HeadwordOrder, OedHeadwordEntries | 307,440 word-list rows, one per `<hw>` (of 318,804) except a later headword written with a leading hyphen ("avocet, -set"), which is a variant spelling; each row's label is its entry's label and part of speech, its key the folded headword; rows sorted by key with ties in stream order; and the entry of each row |
| Records, vocabulary, postings (OedForms) | 889,034 form records (headwords, `<vf>`, `<bl>`, `<il>`), sorted by folded form with ties in stream order; 502,087 tokens |
| Records, vocabulary, postings (OedText) | 915,007 records, one per entry head and per sense, in stream order; 1,447,969 tokens; 62,567,298 positions in 253 MB of postings |
| OedLinks | 577,343 cross-references in stream order, each with its target entry, sense and quotation, or no target |

A record's source id is its anchor (the entry, or the sense it is in) and its
display is what the result list shows: headwords, part of speech and sense
number, and for a form other than a headword the form ("depute ppl. a. & n. —
deputte"). Postings record the element kind of each word in their
`structure` field (definition, etymology, quotation text, author, work, date,
location, cited form, label, note; see `OedField` in `indexformat.h`).
Lookup and full-text search ignore it; field searches will filter on it. In
OED2 postings the record of each occurrence is stored as the difference from
the previous one.

Words are runs of letters, digits and combining marks, with apostrophes,
hyphens and stress marks inside them. A word's key is folded like a CALD3 term
and further: hyphens and stress marks are removed and æ and œ written out, so
"Æon", "aeon" and "æon" have one key. In the full text a hyphenated word is
also indexed by its parts at the same position. Greek, which the disc writes
in an ASCII key inside `<gk>` (see `oed2-format.md`), is indexed as Greek.
Pronunciations (`<pr>`, `<ph>`) are not indexed. Phrase positions do not run
on across quotations, senses or other separate elements.

### OED2 scopes

Lookup searches OedForms. Results are listed with forms that equal the whole
query first, headwords before forms inside other entries ("set" lists the six
"set" entries and the prefix "set-", then "set" as a form elsewhere, then "set
piece" and the other forms containing the word), each group in folded order. Full text searches
OedText; results are senses and entry heads in stream order, and a quoted
phrase must be adjacent within one element. Both use the CALD3 query syntax
and normalization above. On the supplied disc a full-text search for "the"
returns its 483,747 records in about 0.2 s, and the result list loads rows on
demand. `cald-tool oed-search QUERY [--full-text]` prints the results
(anchor id and display), in the order the application lists them.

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
