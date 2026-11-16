# CALD3 resource layout and corpus reader

The application reads the original CALD3 folder in place and never writes to
it. The reader is in `src/core` (`table`, `compressedcolumn`, `virtualfiles`,
`corpus`, `ziparchive`, `corpuslocation`, `validation`); every read is bounds
checked, and malformed data raises `cald::CorpusError` with a message naming
the collection or file.

## The CALD3 folder

A folder is a CALD3 folder when `cald3.data/headwd.skn/config.cft` and
`chrome/cald3.jar` exist inside it after symlink resolution. The application
uses, in order: `--corpus DIR`, the `CALD_CORPUS` environment variable, the
folder chosen before. An unusable `--corpus` or `CALD_CORPUS` folder is an
error. A saved folder that has moved or is unmounted is skipped, and the
window asks for a folder again. The folder may be read-only. Every file the
reader opens must resolve inside the folder; a symlink out of it is refused.

At launch the corpus is identified by a SHA-256 over the sorted relative path,
size and modification time (nanoseconds) of every regular file. Computing it
uses directory listings and `stat` only; for the supplied distribution (1,024
files) it takes about 2 ms. A symbolic link inside the folder is an error, so
the identity cannot depend on files outside it. Content hashes are computed
only by `cald-tool manifest` and `verify-manifest` (below) and by index builds.

## Tables

`config.cft` defines little-endian, densely packed records. It is an INI file
(UTF-8, optional BOM, case-sensitive keys; duplicate sections or keys are
errors). The `[DAT]` section's `$field` keys, in file order, are the record
layout:

- `UBYTE`, `USHORT`, `U24` and `ULONG` are integers of 1, 2, 3 and 4 bytes.
- `DATA` and `LINK` store an offset whose width is given by `$field,OFFSET`.
- `PAGESIZE = 256` does not insert headers or padding. Records 255, 256 and the
  last record are covered by tests. Row zero is a valid record, including the
  file-system root and the first headword.

A `DATA` field's `[$field]` section names its `.tda` column (`PATH`). Plain
columns hold UTF-8 strings each followed by one zero; offsets are byte offsets.
A `DATA` value's range ends at the next record's offset, or at the column size
for the last record.

A `LINK` field's `[$field] RSURL = native:NAME` names the child table
`NAME.skn` inside the table folder. The field holds the first child row; the
next record's value ends the range, and the child table size ends the last
range. Empty ranges are valid; ranges past the child table are errors.

Columns and linked tables open on first use. A table may be read from several
threads.

## Compressed columns

A column with `COMPRESSION = ZIP` is a sequence of zlib streams with a `.tdz`
catalog of little-endian `(uint32 uncompressed length, uint32 compressed
length)` pairs. Compressed lengths index consecutive streams in the `.tda`
file; uncompressed lengths define the virtual byte stream that offsets
address. Most blocks are around 64 KiB; the largest supplied block is below
16 MiB, which is the limit. A catalog whose size is not a multiple of eight, a
zero or oversized length, an archive shorter or longer than the catalog
describes, a stream that ends before or after its declared length, and trailing
compressed bytes after a stream are all errors. A single read is limited to
64 MiB.

Inflated blocks are kept in a per-thread LRU cache (4 MiB by default, set per
thread with `cald::BlockCache::setThreadBudget`), so threads never wait on each
other. A read inside one block returns a slice of the cached block.

## Virtual file systems

`config.cff` names a directory table and a file table (`RSURL`) and their name,
parent and content fields. Directory row 0 is the root; its own name, if any,
is the first path segment. A path is each directory name joined to its
parent's path, and an empty name adds no segment. Directory cycles, names
containing `/` or equal to `.` or `..`, and duplicate file paths are errors.

Each file payload in the content column ends with one zero separator. Exactly
that separator is removed; binary payloads (MP3, JPEG, PDF) are not split at an
earlier zero.

Virtual resource paths are relative and `/`-separated; empty, `.` and `..`
segments, backslashes and NUL are refused.

The 13 collections and where they live under `cald3.data`:

| Collection | Folder | Files | Blocks |
| --- | --- | --- | --- |
| `fs` | `fs.skn` | 36,840 | 1,631 |
| `popup_fs` | `popup_fs.skn` | 108,004 | 2,847 |
| `fs/include` | `fs.skn/include.skn` | 128,401 | 1,667 |
| `as` | `as.skn` | 75,478 | 741 |
| `st` | `st.skn` | 2,174 | 53 |
| `pict` | `pict.skn` | 1,354 | 765 |
| `thumb` | `thumb.skn` | 936 | 636 |
| `sound` | `sound.skn` | 83,252 | 3,890 |
| `study_pages` | `study_pages.skn` | 32 | 32 |
| `exercises` | `exercises.skn` | 564 | 135 |
| `help` | `help.skn` | 350 | 41 |
| `extra/wordbuild` | `extra.skn/wordbuild.skn` | 672 | 9 |
| `extra/vending` | `extra.skn/vending.skn` | 5,437 | 109 |

`extra/wordbuild` and `extra/vending` hold the word-building and verb-form
HTML. The help collection also contains a ZIP (`CALD help centre 170108.zip`,
353 members), read with `Corpus::zipMember`. Original chrome packages
(`chrome/cald3.jar`, `chrome/plugs.jar`) are read with `Corpus::chromeMember`,
limited to style, script, image, markup and XUL members. ZIP members may be
stored or deflated and are checked against their size and CRC-32.

The full-corpus tests (`tst_corpus`) check the first and last resource of every
collection by path, size and SHA-256 and inflate all 12,556 blocks (838 MB,
about 1.7 s on the development machine).

## Validation and manifests

`cald-tool` runs these checks. It finds the corpus like the application
(`--corpus DIR` or `CALD_CORPUS`). From the source tree, inside `nix develop`:

```sh
build/bin/cald-tool validate --corpus CALD3 --resource-manifest /tmp/cald-resources.jsonl > /tmp/cald-validation.json
build/bin/cald-tool manifest --corpus CALD3 > /tmp/cald-original.json
build/bin/cald-tool verify-manifest /tmp/cald-original.json --corpus CALD3
```

`validate` reads every resource of every collection, inflates every block, and
checks the cross-references in the `fs`, `popup_fs`, `fs/include`, `as` and `st`
XML: includes, entry references, pronunciations, SMART categories, word
building and verb endings (entries spell verb-ending icons `vendings/V…`; the
collection is `extra/vending`). XML document types and entities are refused.
The JSON report has counts per collection (resources, bytes, compressed
blocks, errors), every failing resource with its message and recovery action,
and reference counts. A failure in one collection does not hide the others.
`--resource-manifest FILE` also writes one JSON line per readable resource
(collection, path, size, SHA-256); the file must be outside the corpus.
`validate` exits 1 when there are errors. On the supplied distribution it takes
about 20 s.

`manifest` prints the size and SHA-256 of every original file;
`verify-manifest FILE` compares the folder with such a manifest, prints the
added, missing and changed files, and exits 1 when there are any.
`docs/original-manifest.json` is the manifest of the supplied distribution.

Other exit statuses: 64 for a usage error (including a resource manifest inside
the corpus), 65 for unreadable corpus data, 66 when no CALD3 folder is found,
73 when an output file cannot be created.

## Supplied-source baseline

`docs/validation-baseline.json` records the supplied distribution: 443,494
resources, 838,108,601 decoded payload bytes and 12,556 compressed blocks
across 13 collections. `cald-tool validate` reproduces those counts and the
same 34 errors: resources whose SMART category references to `IID`, `KJAA` and
`F+B` have no category page in the `st` collection. The original SMART
`DisplayXmlTree` handler derives the same missing paths, and the original token
dictionary still contains all three codes. These are source-content gaps, not
decompression failures. The application reconstructs the three pages from the
surviving labels and index (see `thesaurus-reconstruction.md`); the baseline
remains the record of the original gaps, and source files are never modified.

The new validator also counts 23,658 verb-ending references, which all
resolve; the baseline predates that check.
