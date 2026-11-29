# Tasks

## 1. Shared decoded-block cache

- [x] 1.1 Move the per-thread LRU cache out of `src/core/compressedcolumn.cpp` into its own unit keyed by (source id, block index), keeping the `BlockCache::setThreadBudget`/`threadBudget`/`clearThread` API. Verify that `tst_compressedcolumn`, `tst_corpus` and `tst_residentmemory` pass unchanged.

## 2. Locating the OED2 data

- [x] 2.1 Add a sub-range view to `MappedFile` (bounds checks relative to the sub-range) and verify with a new `tst_mappedfile` case that reads outside the sub-range throw `CorpusError`.
- [x] 2.2 Implement ISO 9660 lookup of `OED2.DAT;1` in the root directory (primary volume descriptor at sector 16, single extent inside the image), plus the folder and direct-file forms. Verify with synthetic images built in `tst_oed2data`: found, missing file, multi-extent or out-of-range extent refused, non-ISO input refused with a message naming what is missing.
- [x] 2.3 Implement OED2 source discovery from `--oed PATH` then `CALD_OED`, refusing symlinks that leave a supplied folder as the CALD3 reader does. Verify with `tst_oed2data` cases for each form and for an unusable path.
- [x] 2.4 Add `*.iso` and `OED2.DAT` to `.gitignore` and verify that `git status` stays clean with a disc image copied into the source tree.
- [x] 2.5 Start `docs/oed2-format.md` with the accepted inputs and the ISO 9660 lookup, and verify that its described image layout matches the supplied disc (`OED2.DAT;1` at LBA 21, 635,400,192 bytes).

## 3. Layout checks at open

- [x] 3.1 Parse the section directory and the text header page (signature 0x643287ab, block size, block count, total words, words per block, records per block and the three uninterpreted constants). Check them and the first and last block headers at open, as in design decision 3. Verify with synthetic files: valid, wrong signature, changed constant, inconsistent first or last block.
- [x] 3.2 Record truncation at open (expected and actual sizes) and throw a `CorpusError` naming the block for reads past the end. Verify with a synthetic file cut inside its last block: open succeeds, the diagnostic names both sizes, earlier blocks decode, the last block throws.
- [x] 3.3 Add the directory and header-page layout to `docs/oed2-format.md`, and verify in the full-disc test (`CALD_TEST_OED`) that the documented values are the ones read: 7,829 blocks, 61,060,280 words, header at 0x16701000.

## 4. Block decoding

- [x] 4.1 Parse a block: header, high-bit-terminated lexicon with token 0 as the word marker, maximum code length and counts in the 128-byte table, and 64 increasing record offsets. Reject a block whose counts do not sum to its token count, whose maximum length is 0 or above 31, or whose lexicon overruns its length. Verify with synthetic malformed blocks in `tst_oed2data`.
- [x] 4.2 Implement the table-driven canonical Huffman decoder (design decision 4), producing SGML bytes without markers plus one byte offset per word, and stopping after the block's word count of markers. Verify that synthetic blocks round-trip, and that an invalid code fails with the block index and bit offset.
- [x] 4.3 Implement decoding by word range across block boundaries using the shared cache of decoded blocks, plus record-level decoding that needs no earlier record. Verify with synthetic two-block streams, and in the full-disc test that block 0 begins `<e><hg><hw>A</hw>` and that words around the 0/1 boundary read "each letter is pronounced".
- [x] 4.4 Add the block layout and decoding rules to `docs/oed2-format.md`. Verify in the full-disc test that every block's first word number equals the previous block's first word number plus its count, and that the counts sum to the header total.

## 5. Entities

- [x] 5.1 Create `src/core/oed2-entities.tsv` (name, replacement, kind, evidence) and compile it into `caldcore` as a resource. Fill it from the help file's special-character topics, the installer's fonts and quotation context, and mark rows without evidence as `unknown`. Verify that a test loads the table and rejects duplicate names and unknown kinds.
- [x] 5.2 Implement entity mapping after decoding, which keeps unmapped names visible as `&name.` and reports them. Verify `&ae.` and `&kappa.` in a unit test, an unmapped name passing through and being counted, and that entities split across a block boundary map correctly.
- [x] 5.3 Add an entity section to `docs/oed2-format.md` explaining the kinds and how to add evidence. Verify that the full-disc test lists every entity name found on the disc and that each one is present in the table, as mapped or as `unknown`.

## 6. Tool commands

- [x] 6.1 Add `cald-tool oed-decode (--block N [--record R] | --words A:B) [--unicode]` with `--oed`/`CALD_OED`. Verify through a `tst_oed2tool` test that runs the built tool on synthetic data: correct output, out-of-range requests exit 64 and name the valid range, a missing source exits 66.
- [x] 6.2 Add `cald-tool oed-validate [--report FILE]` that decodes every block, checks SGML tag balance across the whole stream, and reports blocks, words, `<e>` count, entity occurrences, unmapped and `unknown` entities, and per-block errors. A failing block must not stop the rest. Verify in `tst_oed2tool` that a synthetic disc with one corrupted block reports exactly that block and exits 1, that a report path that cannot be written exits 73, and that a report inside the supplied folder is refused with 64.
- [x] 6.3 Update `cald-tool --help` and document both commands in `docs/oed2-format.md`. Verify that the documented commands run as written.

## 7. Full-disc integration

- [x] 7.1 Run `oed-validate` on the supplied disc image and record the report, with the SHA-256 of the image and of `OED2.DAT`, in `docs/oed2-validation-baseline.json`. Verify that a second run with `OED2.DAT` given directly produces the same counts and no decoding or tag-balance errors.
- [x] 7.2 Add a `tst_oed2data` full-disc case comparing against the baseline counts, and verify that it passes with `CALD_TEST_OED` set and skips without it.
- [x] 7.3 Measure `oed-validate` on the development machine and record the time and peak memory in `docs/oed2-format.md`. Verify that it finishes in under a minute and that opening the source with no decoding takes under 10 ms.

## Workflow follow-up

- Archive the change after review and sync `oed-data` into `openspec/specs/`.
- Continue with `/opsx:propose` on `add-oed-dictionary`, using the baseline counts and entity table from this change.
