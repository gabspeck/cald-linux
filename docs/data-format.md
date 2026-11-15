# Confirmed CALD3 resource layout

`config.cft` defines little-endian, densely packed records. `UBYTE`, `USHORT`,
`U24`, and `ULONG` occupy 1, 2, 3, and 4 bytes. `DATA` and `LINK` fields store
an offset using their declared `,OFFSET` width. `PAGESIZE = 256` does not insert
headers or padding into the supplied `.dat` records. Records at 255/256 and the
last record are checked by the source-corpus tests. Row zero is a valid record,
including the filesystem root and the first headword; it is not discarded as
a sentinel.

Uncompressed textual `.tda` columns contain UTF-8 strings with a trailing zero;
offsets are byte offsets. `LINK` fields index records in the configured child
table; the next parent offset ends the range, with the child table size ending
the last range. Empty ranges are valid. References must remain in bounds.

The `CONTENT.tda.tdz` catalog is a sequence of little-endian `(uint32 uncompressed
length, uint32 compressed length)` pairs. Compressed lengths index consecutive
zlib streams in `CONTENT.tda`. Uncompressed lengths define the virtual byte
stream. Most blocks are around 64 KiB; some documents use larger blocks (the
largest supplied block is below 16 MiB). Content is read in bounded slices with
an LRU byte budget. Truncation, trailing compressed data, invalid lengths, and
unexpected decompressed sizes are errors.

Filesystem content offsets delimit file payloads. Each payload has one trailing
zero separator, including binary files; remove exactly that separator, never
split a binary payload at its first zero. Directory names and parent IDs join
file names into virtual paths. `config.cff` identifies the directory/file tables
and the relevant name, parent, and content fields. A corpus path must stay under
the selected root after symlink resolution; a virtual path cannot traverse up.

Collections include `fs`, `popup_fs`, `fs/include`, `sound`, `pict`, `thumb`,
`study_pages`, `exercises`, `help`, `st`, `as`, `extra/wordbuild`, and
`extra/vending`. The latter two contain supplemental word-building and verb-form
HTML. Help also contains a nested ZIP. Tests cover every compressed block in all
13 collections and first/last resources, plus malformed synthetic archives.

## Validation and recovery

```sh
cald-native --corpus /path/to/CALD3 --validate \
  --resource-manifest /tmp/cald-resources.jsonl > /tmp/cald-validation.json
```

The command reports collection counts, byte totals, block counts, errors, and
known XML cross-reference counts; the optional streamed manifest records a
checksum and size for each readable resource. Exit status is nonzero when
validation finds errors. Collection failures do not hide other collections.
Errors identify the collection/resource and a recovery action. Restore missing
files from the original distribution or select a complete source directory;
the validator never repairs or writes source content. HTML/script interactions
and application-specific links still require the rendering/feature checks;
a clean byte/reference report alone is not evidence of full application parity.

The supplied-source baseline is recorded in `validation-baseline.json`:
443,494 resources, 838,108,601 decoded payload bytes, and 12,556 compressed
blocks across 13 collections. There are 34 affected resources with unresolved
SMART category references to `IID`, `KJAA`, and `F+B`. The original SMART
`DisplayXmlTree` handler derives the same missing paths as the validator;
the original token dictionary still contains all three codes. Their category
XML documents and hierarchy references are absent from the supplied SMART
collection. These are source-content gaps, not decompression failures.
The user authorized reconstruction from the available labels and index. The
native reader now supplies derived pages for those three codes, retaining
source associations and explicitly marking unavailable hierarchy details.
See `thesaurus-reconstruction.md`. The baseline remains an unchanged record of
the original source gaps, and source files are never modified.
