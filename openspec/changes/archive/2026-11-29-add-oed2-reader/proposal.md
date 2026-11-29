# Proposal

## Why

The application should be able to offer a second dictionary, the Oxford English Dictionary (Second Edition) as shipped on the 1994 CD-ROM (viewer version 1.13). Its data is one undocumented file, `OED2.DAT`, so before any interface work can begin we need a reader that decodes it reliably and can be tested against the full disc on its own.

## What Changes

- Add a read-only reader for the OED2 distribution. It reads either `OED2.DAT` directly, or the disc image (`.iso`) by locating the `OED2.DAT` extent in its ISO 9660 directory, and never writes to either.
- Decode the text region. It consists of self-contained blocks, each with a header (first word number, word count, lexicon length, token count), a token lexicon whose last byte has the high bit set, a canonical Huffman code-length table, 64 record bit offsets and a bitstream. The output is the original OED2 SGML.
- Document the layout. The text is a header page followed by 7,829 contiguous 32 KB blocks, holding 61,060,280 words in total. Both counts are recorded in the header page and agree with the chain of block headers, so no separate block directory is needed. The other sections (the original search indexes) are documented only by offset and size.
- Map the OED2 SGML entities (such as `&kappa.`, `&phi.`, `&dd.`) to Unicode, and report any entity that has no mapping.
- Add `cald-tool` commands to validate the whole disc (decode every block, check the counts, report errors per block) and to print the decoded SGML for a block or record.
- Document the format in `docs/oed2-format.md`, matching the existing `docs/data-format.md` for CALD3.
- The on-disc search indexes are not decoded. The application builds its own index in a later change.

No application or interface behaviour changes in this change.

## Capabilities

### New Capabilities
- `oed-data`: reading the supplied OED2 distribution in place (disc image or data file), decoding its text to SGML, mapping entities to Unicode, validating the disc, and reporting malformed data with the affected block.

### Modified Capabilities
(none)

## Impact

- New reader in `src/core` beside the CALD3 reader. It reuses the existing patterns for bounds-checked reads, a per-thread LRU block cache and `CorpusError`-style diagnostics.
- New `cald-tool` subcommands in `src/tool`.
- New full-disc tests that run when an OED2 disc image or data file is available, in the same way as the existing full-corpus tests.
- New `docs/oed2-format.md`.
- No new runtime dependencies. Huffman decoding and ISO 9660 extent lookup are small enough to implement directly.
- Follow-up changes: `add-oed-dictionary` (switching the application to OED, with lookup and entry reading) and `add-oed-field-searches` (the OED's own field searches).
