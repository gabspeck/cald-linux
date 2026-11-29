# Design

## Context

See proposal.md for the motivation. The facts below were established by reading the supplied disc image directly, and the implementation is built on them.

**Disc image.** This is an ISO 9660 image with 2,048-byte sectors and volume label `OED2`. The root directory holds `OED2.DAT;1` (LBA 21, 635,400,192 bytes, one extent) and `SETUP.EXE;1`. SETUP.EXE is a Wise installer containing the 16-bit viewer (OED.EXE 1.13, AND Software B.V., XVT toolkit), its help file and TrueType fonts for special characters. The viewer has no part in reading the data.

**OED2.DAT.** All integers are big-endian.

```
0x00000000  section directory: 67 x u32 file offsets (2 KB-aligned);
            entry 0 = text header page, the rest = original search indexes
0x16701000  text header page (32 KB):
              u32 0x643287ab   (constant; treated as the format signature)
              u32 32768        block size
              u32 7829         block count
              u32 61060280     total words
              u32 7800         nominal words per block
              u32 64           records per block
              u32 32768, 2200, 256   (not yet interpreted; checked as constants)
0x16709000  block 0 ... block 7828, each 32768 bytes, contiguous
0x25bb1000  next section (original indexes) begins
```

Each block:

```
+0x00        u32 first word number   (= previous block's first + count)
+0x04        u32 word count          (7800 nominal; 7254..8502 on the disc)
+0x08        u32 lexicon length L    (bytes, includes 0-3 padding bytes)
+0x0C        u32 token count N       (1014..1028 on the supplied disc)
+0x10        lexicon: N tokens, bytes 7-bit, last byte of each has bit 7 set;
             token 0 is always the word marker (0x0A)
+0x10+L      u32 maximum code length M (13..16 on the disc)
             u32 count[1..M] codes per length, zero-padded to 128 bytes total;
             the counts sum to N
+0x90+L      64 x u32 record start bit offsets, increasing (first is always 2)
+0x190+L     bitstream: canonical Huffman, MSB first, symbols assigned in
             lexicon order within each length
```

The decoded symbols concatenate into OED2 SGML (`<e><hg><hw>A</hw> <pr><ph>eI</ph></pr></hg>, <s0>the first letter ...`). The text runs on across block boundaries: block 0 ends "...in the pronunciation of which each" and block 1 begins "letter is pronounced". Each word is preceded by one word marker, and a block holds exactly its word count of markers. A sampled decode of one block in 26 found 77 tag names and 274 distinct entities in the `&name.` form. Projected over all blocks, the sample contains about 173,000 `<e>` elements.

**The CALD3 reader this builds on.**
- `MappedFile` maps whole files and bounds-checks every range.
- `CorpusError` carries actionable messages.
- `compressedcolumn.cpp` keeps a per-thread LRU cache of decoded blocks (`BlockCache` budget, raised to 16 MiB on the lookup thread).
- `cald-tool` follows sysexits (64 usage, 65 data, 66 no input, 73 cannot create).
- Full-corpus tests skip unless `CALD_TEST_CORPUS` is set.

## Goals / Non-Goals

**Goals:**
- A reader in `caldcore` that is usable from both the tool and the application, with no Gui dependency in the decoding path.
- Opening must stay cheap enough for the later 1 s launch budget: no full scan at open.
- Decoding text by word range, with the decoded block cache shared with CALD3's per-thread cache budget.
- A reviewable entity table with evidence for each entry.

**Non-Goals:**
- Decoding the original search index sections.
- Finding entry boundaries, or any headword or entry model. Those belong to `add-oed-dictionary`, which works from the decoded SGML.
- Reading other OED editions or later CD versions.
- Any UI.

## Decisions

**1. Locate the data file inside the image ourselves.** Read the primary volume descriptor at sector 16 and the root directory, find `OED2.DAT;1`, and require a single extent that lies inside the image. The reader then maps the image and works on the sub-range. A folder or a direct file path skips this step.
*Alternatives:* loop-mounting needs privileges and is not available inside an AppImage; libarchive or 7z would add a dependency and extract to a temporary file, which the spec forbids. About 60 lines of ISO 9660 parsing is enough for one root-level file.

**2. Map the whole image or file read-only through `MappedFile`.** Add a sub-range view so all bounds checks are relative to the data file's extent. Blocks are fixed-size and contiguous, so block *i* starts at `header + 32768 + i × 32768`, with no index to load.
*Alternative:* `pread` per block. Rejected because mapping matches the CALD3 reader, gives zero-copy lexicon access, and keeps memory accounting in one place (`residentmemory`).

**3. Check the layout cheaply at open and fully on validate.** At open: the directory entry 0 offset, the header constants, `header + 32768 × (count + 1) <= file size`, and that the first and last block headers are consistent with their word numbering. Validate walks the whole chain and decodes every block. When the file is shorter than the header describes, opening still succeeds but records the truncation (expected and actual sizes). The reader exposes the truncation as a diagnostic, reading a block past the end throws a `CorpusError` naming that block, and the blocks inside the file stay readable (per spec).
*Alternative:* walking all 7,829 headers at open. Rejected because it touches 7,829 pages (about 32 MB of reads from an optical disc or a cold cache).

**4. Decode with a table-driven canonical Huffman decoder.** Each block builds a first-code / first-symbol table per length (M ≤ 31) and a 2^10-entry fast table for short codes. The decoder rejects a block when the counts do not sum to N, when M is 0 or above 31, or when a code is past the last valid code at length M. Every record holds ceil(words ÷ 64) words (the last one the rest) and ends right after its last marker, exactly where the next record starts. This was verified on the disc, and the decoder checks it for every record. The last record ends after the block's final marker. Text reads decode whole blocks into the cache (decision 5). Record-level decoding is exposed for the tool and needs no earlier record.
*Alternative:* decoding bit by bit. That is simpler, but about 8× slower on 7,829 × ~210 kbit, which matters for validation (target: under a minute) and for index builds in the next change.

**5. Represent decoded blocks as SGML bytes plus word offsets.** A decoded block is its text with markers removed and a `quint32` byte offset per word, about 65–76 KB of SGML plus about 31 KB of offsets. Reads by word range join the decoded blocks. Decoded blocks go in the same per-thread LRU as CALD3's inflated blocks, so the existing budget calls apply to both. The cache moves out of `compressedcolumn.cpp` into its own unit with a key of (source id, block index).
*Alternative:* a separate cache. Rejected because two budgets on one thread make the 200 MB memory ceiling in `responsiveness` harder to reason about.

**6. Keep the entity table as data in the source tree, mapped after decoding.** `src/core/oed2-entities.tsv` holds one row per entity: name, replacement text, kind (`char`, `combining`, `quote`, `spacing`, `editorial`, `described` for a sign Unicode lacks, given as a bracketed description, `marker` for a marker the original viewer drew as nothing, and `unknown`) and evidence (help topic, font glyph, the viewer's special-sign tables, or example context). It is compiled into `caldcore` as a resource. Decoding returns entities as written. A separate mapping function substitutes them, and leaves unmapped names as `&name.` while reporting them. Raw SGML stays available to the tool and to future index builders.
*Alternative:* mapping inside the decoder. Rejected because the next change needs raw entities to distinguish markup (such as `&es.` and `&oq.`/`&cq.`) from characters.

**7. Add tool commands next to the CALD3 ones.** New commands are `oed-validate [--report FILE]` and `oed-decode (--block N [--record R] | --words A:B) [--unicode]`. The source is given by `--oed PATH` or the `CALD_OED` environment variable, and PATH may be an image, a folder or the data file. Exit statuses are the existing ones: 1 for validation errors, 64 usage (including out-of-range numbers), 65 unreadable data, 66 when no OED2 source is found, 73 when the report cannot be written. The report is JSON, structured like `validate`'s: counts, per-block errors and entity statistics.
*Alternative:* a separate `oed-tool` binary. Rejected because it duplicates the option handling and the exit conventions.

**8. Record the baseline and the format next to the CALD3 docs.** `docs/oed2-format.md` holds the layout above, verified by tests. `docs/oed2-validation-baseline.json` holds the supplied disc's report together with the SHA-256 of `OED2.DAT` and of the image. Full-disc tests (`tst_oed2data`) skip unless `CALD_TEST_OED` is set. Unit tests use small synthetic blocks built by the test itself: hand-made lexicons and code tables, including malformed ones.

## Risks / Trade-offs

- [The entity meanings are partly guesswork; non-character entities such as `&dd.`, `&es.` and `&sm.` have no documented meaning] → Each row carries evidence; rows without evidence are kind `unknown` and are passed through visibly. Validation counts them, so progress is measurable.
- [The interpretation of the last record's end, which stops at the block's word count of markers, may not be exact for every block] → Validation checks that SGML tags stay balanced across the whole decoded stream and that every block's final markers line up with the next block's first word number. Any mismatch fails at a named block.
- [Three header constants (32768, 2200, 256) are not understood] → They are checked as constants, so a different disc version fails loudly at open and is not misread.
- [The data is proprietary] → Nothing from the disc is committed. `.gitignore` covers `*.iso` and `OED2.DAT`, and tests use synthetic blocks or `CALD_TEST_OED`.
- [Mapping the whole 607 MB image] → Address space only; pages fault on demand. On 64-bit targets this is the same approach as the CALD3 corpus.
