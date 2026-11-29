# oed-data Specification

## Purpose

Read the supplied Oxford English Dictionary (Second Edition) CD-ROM data in place and decode it to its original SGML text, with validation and diagnostics, so OED2 can be offered as a dictionary source without Windows software.

## Requirements

### Requirement: Read the OED2 distribution in place
The application SHALL read OED2 from a disc image (`.iso`), a folder holding `OED2.DAT` (such as a mounted disc), or the `OED2.DAT` file itself, without Windows executables, DLLs or Wine. It MUST NOT write to, extract or copy the distribution, and read-only media SHALL work.

#### Scenario: Disc image
- **WHEN** the user supplies the OED2 disc image
- **THEN** the data file inside it is read directly from the image without mounting or extracting it

#### Scenario: Mounted disc or data file
- **WHEN** the user supplies a folder containing `OED2.DAT`, or the file itself, on read-only storage
- **THEN** the data is read and the original bytes and timestamps remain unchanged

#### Scenario: Not an OED2 distribution
- **WHEN** the supplied path is an image without `OED2.DAT`, a folder without it, or a file whose header does not describe OED2 text
- **THEN** the reader reports what is missing or unrecognized and reads nothing further

### Requirement: Verify the data layout before decoding
The reader SHALL check the text header (block size, block count, total word count) against the size of the data file before decoding text. Every read MUST stay inside the data file and inside the block it addresses.

#### Scenario: Supplied disc
- **WHEN** the supplied OED2 data file is opened
- **THEN** the header describes 7,829 text blocks of 32,768 bytes holding 61,060,280 words, and opening succeeds

#### Scenario: Truncated image
- **WHEN** the image or data file ends before the last text block the header describes
- **THEN** opening reports the expected and actual sizes, and blocks that lie entirely inside the file remain readable

### Requirement: Decode text to the original SGML
The reader SHALL decode text into the original OED2 SGML as one continuous stream across block boundaries, positioned by word number. Word markers SHALL be exposed as positions and MUST NOT appear in the decoded text.

#### Scenario: Start of the text
- **WHEN** the first block is decoded
- **THEN** the text begins with the entry for the letter A (`<e><hg><hw>A</hw>`)

#### Scenario: Text crossing a block boundary
- **WHEN** a quotation starts in one block and ends in the next
- **THEN** decoding the word range that spans both blocks yields the quotation without lost, repeated or extra characters

#### Scenario: Random access
- **WHEN** text at a given word number is requested
- **THEN** only the block holding that word, and the next block where the text continues, are decoded

### Requirement: Map SGML entities to Unicode
The reader SHALL provide a Unicode mapping, or a documented non-character meaning, for each entity used in the OED2 text. An entity whose meaning the available evidence does not establish MAY stay unmapped only when the entity table lists it as unknown with the evidence examined; the supplied disc has one such entity (`&1on4th.`, once). An entity without a mapping MUST be kept visible and reported, never silently dropped.

#### Scenario: Mapped entity
- **WHEN** decoded text contains `&ae.` or `&kappa.`
- **THEN** the mapped text contains the corresponding Unicode characters

#### Scenario: Unmapped entity
- **WHEN** decoded text contains an entity that has no mapping
- **THEN** the entity is shown as written and counted as unmapped in validation

### Requirement: Validate the whole disc
The maintenance tool SHALL decode every block and report the number of blocks, words, entries and entity occurrences, the unmapped entities, and every failing block with its index, file offset and reason. A failure in one block MUST NOT stop the others from being checked, and the tool MUST exit with a failure status when any error is found.

#### Scenario: Supplied disc baseline
- **WHEN** the supplied disc is validated
- **THEN** the report matches the recorded baseline for the supplied distribution and lists no decoding errors

#### Scenario: Damaged block
- **WHEN** one block has an invalid code table or a bitstream that does not decode
- **THEN** that block is reported with its index, offset and reason, the other blocks are still checked, and the tool exits with failure

### Requirement: Inspect decoded text
The maintenance tool SHALL print the decoded SGML for a requested block, record or word range, either with entities as written or mapped to Unicode.

#### Scenario: Print a block
- **WHEN** the user asks for block 0
- **THEN** the tool prints its decoded SGML, starting with the entry for A

#### Scenario: Out-of-range request
- **WHEN** the user asks for a block or word number beyond the last one
- **THEN** the tool reports the valid range and exits with a usage error
