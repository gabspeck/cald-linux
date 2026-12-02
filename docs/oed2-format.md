# OED2 CD-ROM data and reader

The Oxford English Dictionary (Second Edition) on CD-ROM, version 1.13
(Oxford University Press, software by AND Software B.V., 1994), keeps the
whole dictionary in one file, `OED2.DAT`. The reader in `src/core` (`oed2source`
and the OED2 data and text units) reads it in place and never writes to it. It
needs no Windows software. Malformed data raises `cald::CorpusError` with a
message naming the file and, for text, the block.

## Accepted inputs

Any of these can be given as the OED2 source:

- **The disc image** (`.iso`). `OED2.DAT` is read straight from the image:
  nothing is mounted, extracted or copied.
- **A folder holding `OED2.DAT`**, such as the mounted disc. Linux mounts the
  disc with lower-case names, so the name is matched in any case. The file
  must resolve inside the folder; a symbolic link out of it is refused.
- **`OED2.DAT` itself.** Any regular file that is not an ISO 9660 image is
  taken as the data file. Whether it really is OED2 data is decided by its
  header when it is opened.

The maintenance tool and the application find the source in this order:
`--oed PATH`, the `CALD_OED` environment variable, then the saved choice. An
unusable `--oed` or `CALD_OED` path is an error; an unusable saved path (moved,
unmounted) is skipped.

## Finding OED2.DAT in the disc image

A file is a disc image when sector 16 (2,048-byte sectors) starts a volume
descriptor (`CD001` at byte 1). The reader takes the first primary volume
descriptor (type 1) of the set, which ends at a type 255 terminator. It reads
the logical block size (byte 128, 512, 1,024 or 2,048) and the root directory
record (byte 156). In the root directory it looks for a file whose identifier,
without any `;1` version or trailing `.`, is `OED2.DAT` in any case. The file
must be recorded as one extent (no multi-extent flag, no interleaving), and
the extent must lie inside the image. A missing file, a missing primary
descriptor, a multi-extent or interleaved file, or an extent past the end of
the image is reported with the image path.

The supplied image (volume `OED2`, 636,436,480 bytes) holds two files:

| File | Start sector | Size |
| --- | --- | --- |
| `OED2.DAT;1` | 21 | 635,400,192 |
| `SETUP.EXE;1` | 310,275 | 991,265 |

`SETUP.EXE` is a Windows 3.1 installer for the original viewer. Nothing in it
is needed to read the data.

## OED2.DAT layout

All integers are big-endian.

| Offset | Content |
| --- | --- |
| `0x00000000` | Section directory: 67 × u32 file offsets, 2 KB-aligned. Entry 0 is the text header page; the others are the original viewer's search indexes, which this reader does not use. |
| `0x16701000` | Text header page (32 KB). |
| `0x16709000` | Text blocks 0 to 7,828, 32,768 bytes each, contiguous. |
| `0x25bb1000` | The original search indexes continue. |

The text header page starts with nine u32 values:

| Word | Value on the disc | Meaning |
| --- | --- | --- |
| 0 | `0x643287ab` | Signature |
| 1 | 32,768 | Block size |
| 2 | 7,829 | Block count |
| 3 | 61,060,280 | Total words |
| 4 | 7,800 | Nominal words per block |
| 5 | 64 | Records per block |
| 6, 7, 8 | `0x8000`, `0x898`, `0x100` | Not interpreted |

Opening checks the signature, the block size, the record count and words 6 to
8. Any other value is reported as unsupported, so a different version of the
data fails at open instead of being misread. Opening also checks that block 0
starts at word 0. When the file holds every block, it checks that the last
block ends at the total word count.

Block *i* starts at the header page offset + 32,768 × (*i* + 1). A file
shorter than the header describes still opens. The reader reports the
expected and actual sizes, and blocks that lie wholly inside the file stay
readable. Reading a later block raises an error naming it.

## Text blocks

```
+0x00         u32 first word number
+0x04         u32 words in the block (7,254 to 8,502; 6,662 blocks have the
              nominal 7,800; the last block has 2,270)
+0x08         u32 lexicon length L in bytes, a multiple of 4
+0x0C         u32 token count N (1,014 to 1,028 on the disc)
+0x10         lexicon: N tokens of 7-bit bytes; the last byte of each has bit 7
              set; zero padding to L bytes
+0x10+L       code table, 128 bytes: u32 maximum code length M (13 to 16 on the
              disc), u32 count of codes of each length 1..M, zeros
+0x90+L       record table: 64 × u32 bit offsets into the bitstream, increasing
+0x190+L      bitstream, to the end of the block
```

Each block is self-contained, and its first word number is the previous
block's first word number plus its word count. The validator checks this
chain over every block.

**Code.** The bitstream is a canonical Huffman code read most significant bit
first. Codes are assigned in order of increasing length, and within a length
in lexicon order, so the lexicon is ordered by code length. Each decoded
symbol stands for its token's bytes.

**Word markers.** Token 0 of every lexicon is the single byte `0x0A`. It is
not text: it marks the start of a word, and the original viewer's indexes
count positions by these markers. The decoder removes the markers and keeps
the byte offset of each one. Word *w* is the text from marker *w* to marker
*w* + 1. The text before the first marker (`<e><hg><hw>` at the start of the
dictionary) belongs to word 0.

**Records.** A block's words are split into 64 records of ceil(words ÷ 64)
words each; the last record holds the rest (122 and 114 in a block of
7,800 words). Each
record ends right after its last marker, and the next record's bit offset
is exactly where that marker's code ends. The first record starts at bit 2.
A record can be decoded on its own. It begins with the rest of the previous
record's last word.

**Blocks join seamlessly.** A block also ends right after its last marker,
so the next block begins with the rest of that word. Block 0 ends "...of
which each" and block 1 begins "letter is pronounced". The final block ends
with a marker after the last entry (`zyxt`, closing `</ve>`); the bits after
it are zero padding.

The decoder checks, and reports with the block's index and file offset:
- that the lexicon holds N tokens within L bytes, with at most 3 bytes of
  padding, and that token 0 is the marker;
- that the maximum code length is between 1 and 31, the code lengths are
  consistent (no length has more codes than it can hold), the counts sum to
  N, and the table is zero after them;
- that the record offsets increase and lie inside the bitstream;
- that every code is valid, and every record holds its number of words and
  ends where the next one starts.

Decoded blocks are kept in the per-thread block cache shared with the CALD3
compressed columns (`BlockCache`, 4 MiB by default per thread). A decoded
block is 65 to 76 KB of SGML plus 4 bytes per word for the word offsets,
about 100 KB in all.

## Entities

The SGML writes special characters as entities of the form `&name.` (with a
full stop, not a semicolon). The supplied disc uses 740 different entities,
3,559,404 times in all. `src/core/oed2-entities.tsv` lists each one with its
replacement, its kind, and the evidence for the mapping. The table is
compiled into the core library. `cald::mapOed2Entities` replaces the
entities in decoded text and returns it in Unicode normalization form C.

| Kind | Meaning | Rows |
| --- | --- | --- |
| `char` | Replacement characters | 686 |
| `combining` | A combining mark for the preceding letter: `e&acu.` is é, `&alenis.&acu.` is ἄ | 28 |
| `quote` | Quotation marks `&oq.` ‘ `&cq.` ’ `&oqq.` “ `&cqq.` ” | 4 |
| `spacing` | `&es.` between sentences, `&ts.` thin space, `&tab.` | 3 |
| `editorial` | `&c.`, `&a.` and `&q.` before quotation dates (c, a, ?), and `or` | 4 |
| `described` | A sign Unicode lacks, replaced by a short description in brackets: `&egiota.` is `[early Greek iota]`, `&mord.` is `[mordent]` | 30 |
| `marker` | A marker the original viewer drew as nothing; replaced by nothing | 1 |
| `unknown` | Not established; kept as `&name.` and counted | 1 |

`&fs.` is the one marker. It comes before words in a non-Latin script
(`Chald. &fs.<cf>'bb</cf>`) and occurs 2,021 times. The viewer writes a
backspace and a space for it, which overstrikes the previous character with
a blank, so nothing shows. `&1on4th.` is the one unknown: it occurs once
(`A tolerance of .00025 = &1on4th. of an inch`), the viewer does not know it,
and the text does not settle it.

**Evidence.** Each row says where its mapping comes from:

- **Font slots.** The original viewer (`OED.EXE`, in the disc's installer)
  names the characters 0x80 to 0xFF of its Plantin and Arial OUP fonts,
  for example `Aacu` at 0xC1, `ddd` at 0x85 and `pstlg` at 0xA3. The fonts'
  glyph names (`Aacute`, `ellipsis`, `sterling`) confirm the slots that keep
  their Latin-1 use. Slots OUP reused still carry the old glyph name (`dotbl`
  is drawn by the glyph called `scaron`); these rows rest on the entity name
  and the text instead.
- **Composition.** Letters with accents are named letter + accent:
  `amac` ā, `cced` ç, `aeacu` ǽ. Greek follows the viewer's composition
  list. A `g` prefix marks a Greek letter with an accent (`goacu` ό,
  `gwfrown` ῶ). A breathing needs no prefix (`alenis` ἀ, `hasper` ἡ). Accent
  entities may follow (`&alenis.&grave.`). The Greek letter keys are the
  OED's: h is eta, q theta, c xi, f phi, x chi, y psi, w omega.
- **Special-sign tables.** The viewer turns every other name into a glyph
  with a chain of comparisons in its first code segment: each name sets a
  glyph number and a font class. For class `0xf0`, the number indexes a
  table of 16-bit words at offset 0x10 of the data segment; for class
  `0x90`, a table at 0x210. The low byte of the word is the character code
  and the high byte picks the font: Pi6OUP, Pi7OUP, Pi8OUP or Pi9OUP for
  `0xf0`, and Symbol, Monotype Hadassah, Pi7OUP or Pi8OUP for `0x90`. A
  second chain writes short strings in which 0x08 overstrikes the previous
  character (`&Tbarab.` is T, 0x08, macron) and font byte `0x70` selects
  Times New Roman Phonetics. Drawing each slot from the installer's fonts
  identifies the sign; these rows say `viewer glyph` and name the font and
  slot. Twenty-seven names are not in the viewer at all. Twenty-six of
  those rows say so and rest on the name and the text; the last is the
  unknown `&1on4th.`.
- **Context.** For the rest, the row quotes the text that shows the meaning,
  such as `&dd.` for an omission in a quotation (‥), `&sm.` for the stress
  before a syllable in a headword (ˈ), and `&ia.`, `&ib.` for the α, β
  labels of quotation groups.

To change or add a mapping, edit the row and put the evidence in its fourth
column. `tst_oed2data` checks the table's format and, with the disc, that
every entity on it is listed.

**Phonetic transcriptions.** Inside `<ph>`, the text writes IPA in an ASCII
transliteration: `&` for æ, `@` for ə, `I` for ɪ, `S` for ʃ, `N` for ŋ. A
bare `&` there is text, not an entity; no `<ph>` on the disc contains an
entity or a tag. The viewer draws `<ph>` text in the installer's Times New
Roman Phonetics font, whose glyph at each ASCII code is the IPA symbol the
transliteration stands for. `src/core/oed2-phonetics.tsv` maps the 62
symbols the disc uses (symbol, IPA, evidence), and the entry renderer
applies it inside `<ph>` only:

- From the font's glyphs: `"` ˈ, `%` ˌ, `&` æ, `@` ə, `3` ɜ, `6` ɐ, `9` œ, `A`
  ɑ, `C` ç, `D` ð, `E` ɛ, `F` ʎ, `G` ɣ, `H` ɥ, `I` ɪ, `J` ɲ, `K` ʁ, `N` ŋ,
  `O` ɔ, `Q` ɒ, `R` ɹ, `S` ʃ, `T` θ, `U` ʊ, `V` ʌ, `Y` ʏ, `Z` ʒ, `g` ɡ
  (single-storey), `{` ø, `;` ː; the other lower-case letters are
  themselves.
- `:` (48,766 times) is drawn as a colon by the font but stands after vowels
  as the length mark ː.
- `+` has no glyph and occurs only before `~` (1,194 times, as in `A+~`):
  the viewer draws the tilde over the letter before, so `+` maps to nothing
  and `~` to a combining tilde (ɑ̃).
- Space, `(`, `)`, `-` and `/` are themselves: words of a phrase, an
  optional sound ("@(r)"), an omitted part ("-"drQmIk") and an alternative.

The rendering check (`cald-tool oed-validate --render`) fails on any symbol
the table lacks, naming it and an entry that uses it.

**Greek.** Text inside `<gk>` is Greek in the OED's ASCII key (above, under
Composition): the renderer and the full-text index write each ASCII letter
as its Greek letter, `j` as final ς. Accented Greek letters are entities and
map through the table.

## Cross-references

A cross-reference is an `<xr>` element. Its parts say what it points to:
`<x>` a headword (with `<hm>` its homograph number and a following `<ps>` its
part of speech), `<xs>` sense numbers ("B", "II", "2", "b", "(vi)"), `<rx>`
"prec." or "next", `<xi>` a lemma (a `<bl>` or `<il>`), and `<xd>` the date of a
quotation. The index resolves every one when it is built
(`src/core/oed2index.cpp`) and the renderer turns resolved ones into links:

- `<rx>`: the entry before or after, in stream order.
- `<x>`: entries with that headword, compared folded but with a leading or
  trailing hyphen kept, so "-logy" and "dis-" find the suffix and the prefix.
  The homograph number and then the part of speech narrow them; with sense
  numbers, an entry that has that sense is preferred; then an entry whose
  first headword it is; then the first in the dictionary's order (an
  unnumbered reference to a word with several homographs is "ambiguous").
- `<xs>`: the first sense whose number path ends with the given numbers, in
  the target entry, or in this entry when there is no `<x>`.
- `<xi>`: the lemma in the target entry, else a lemma or headword elsewhere.
- `<xd>`: the quotation of the target entry with that date.
- "quot." alone: the next quotation, when it belongs to the same sense
  ("see quot."); "(no quot.)" stays unresolved.

`cald-tool oed-links` reports the counts as JSON and lists each unresolved and
each ambiguous reference with its entry. On the supplied disc:

| Kind | Resolved | Unresolved |
| --- | --- | --- |
| Headword (`<x>`, or sense numbers alone) | 490,484 | 5,331 |
| Previous or next | 30,711 | 6 |
| Lemma | 18,291 | 3,298 |
| Quotation (by date, or "quot.") | 26,580 | 2,642 |
| All | 566,066 (98.0 %) | 11,277 |

89,616 of the resolved references are ambiguous, nearly all unnumbered
references to words with several homographs, which go to the first. The
largest unresolved groups are "quot." in "no quot." and similar statements
(2,029), suffix forms with an optional letter written in parentheses
("-(i)form", 141), and "quots." (63). Unresolved references show as plain
text.

## Maintenance commands

`cald-tool` reads the OED2 source from `--oed PATH` or the `CALD_OED`
environment variable. PATH is the disc image, the mounted disc or
`OED2.DAT`. From the source tree, inside `nix develop`:

```sh
export CALD_OED="$HOME/oed/OED2.iso"
build/bin/cald-tool oed-decode --block 0 | head -c 200        # SGML of block 0
build/bin/cald-tool oed-decode --block 0 --record 5           # one record
build/bin/cald-tool oed-decode --words 7790:7810 --unicode    # a word range, entities mapped (UTF-8)
build/bin/cald-tool oed-validate --report /tmp/oed2-validation.json
```

`oed-decode` prints decoded SGML, entities as written unless `--unicode` is
given. A word range is printed one block at a time, so even the whole text
(`--words 0:61060280`, 545 MB) needs little memory.

`oed-validate` decodes every block and checks:
- the chain of word numbers;
- each block's lexicon, code table and records;
- that SGML tags open and close in order across the whole text.

It reports counts of blocks, words, decoded bytes, entries (`<e>`), blocks
whose bitstream fills them (`full_blocks`), entity occurrences and names, the
unmapped entities with their counts, and every failing block with its index,
file offset and reason. A failing block does not stop the others from being
checked. The report is printed, and also written to `--report FILE`, which
must lie outside the OED2 source.

Exit statuses: 0 for success, 1 when validation finds errors, 64 for a usage
error (including a block, record or word range out of range, which names the
valid range), 65 for unreadable OED2 data, 66 when no OED2 source is found,
73 when the report cannot be written.

## Baseline and measurements

`docs/oed2-validation-baseline.json` is the `oed-validate` report for the
supplied disc, together with the SHA-256 of the disc image and of `OED2.DAT`.
The image and the data file on their own give the same report: 7,829 blocks,
61,060,280 words, 545,293,803 bytes of SGML, 231,155 entries, 3,559,404
entity occurrences of 740 entities, of which one (`&1on4th.`) is unmapped. Two blocks
fill their 32 KB completely, and there are no decoding or tag errors.

`tst_oed2data` compares a fresh validation with the baseline when
`CALD_TEST_OED` names the disc image, a folder holding `OED2.DAT`, or the file
itself. Configure with `-DCALD_TEST_OED=PATH` to have CTest pass it. Without
it, the full-disc cases are skipped.

On the development machine (Intel Core Ultra 7 356H, 16 threads, warm page
cache):

| Operation | Time | Peak resident memory |
| --- | --- | --- |
| Opening the image or `OED2.DAT` (header page, first and last block) | 22 µs | — |
| `cald-tool oed-validate` (every block decoded and checked) | 5.2 s | 286 MB, mostly mapped file pages |
| `cald-tool oed-decode --words 0:61060280` | 11.5 s | bounded by one block |
