# oed-lookup Specification

## Purpose

Let users look words up in the Oxford English Dictionary, Second Edition, read its entries in full and follow their cross-references, with OED2 as a dictionary the application can switch to.

## Requirements

### Requirement: OED2 search index lifecycle
The application SHALL keep a search index for the configured OED2 data in its cache folder, never inside the OED2 source. When the index is missing, damaged, from another format version or built for other data, the application SHALL build it in the background with progress and cancellation. During a rebuild the previous index SHALL stay in use until the new one is complete.

#### Scenario: First use of the OED2 disc
- **WHEN** the user selects an OED2 disc image for the first time
- **THEN** the index build starts in the background with visible progress and a cancel action, menus and window resizing stay responsive, and lookup becomes available when the build finishes

#### Scenario: Cancelled first build
- **WHEN** the user cancels the first OED2 index build
- **THEN** no partial index is used, the application says that OED2 lookup needs the index, and the user can start the build again

#### Scenario: Rebuild with a current index
- **WHEN** the user rebuilds the OED2 index from the settings while an index is in use
- **THEN** lookups keep using the current index until the new one replaces it, and a failed or cancelled rebuild leaves the current index in use

#### Scenario: Read-only source
- **WHEN** the OED2 source is a read-only mounted disc or a disc image on read-only storage
- **THEN** the index is built and used without writing to the source

### Requirement: OED2 headword list
The application SHALL list every OED2 main entry and cross-reference entry in the alphabetical word list, ordered by case-, accent- and ligature-folded headword, with ties kept in the dictionary's own order. Each row SHALL show the headwords of its entry, its homograph number and its part of speech, so entries with the same spelling stay distinguishable.

#### Scenario: Homographs
- **WHEN** the user scrolls the word list to "set"
- **THEN** each "set" entry is a separate row, distinguished by its homograph number and part of speech, and activating a row opens that entry

#### Scenario: Cross-reference entry
- **WHEN** the user activates a row for a cross-reference entry such as "arrend"
- **THEN** its short text is shown with a working link to the entry it refers to

### Requirement: OED2 incremental positioning
While OED2 is active, each keystroke in the search field SHALL position the word list on the first headword whose folded form is not before the folded typed text. Folding SHALL ignore case, accents, stress marks and ligatures, so "aeon", "æon" and "AEON" reach the same row.

#### Scenario: Typing a ligature
- **WHEN** the user types "encyclopaedia"
- **THEN** the word list is positioned on the entry whose headwords are "encyclopædia, encyclopedia"

### Requirement: OED2 lookup
Submitting a query while OED2 is active SHALL search headwords, variant forms, and the bold and italic lemmas that entries define inside their senses. It SHALL use the application's query syntax and normalization for wildcards, alternatives and quoted phrases. Results SHALL list each match with its headword, part of speech and sense number, and opening one SHALL show its entry at the matching sense.

#### Scenario: Variant spelling
- **WHEN** the user submits "deputte", a variant form recorded in the entry "depute"
- **THEN** the results include "depute", and opening it shows the entry at the start of the entry

#### Scenario: Lemma inside an entry
- **WHEN** the user submits "iterative function", a phrase defined inside the entry "iterative"
- **THEN** the results include "iterative" at the sense that defines the phrase, and opening it scrolls to that sense

#### Scenario: No matches
- **WHEN** no headword, variant form or lemma matches the submitted query
- **THEN** the interface shows that there are no matches and offers selectable spelling suggestions from the OED2 headwords

#### Scenario: Wildcard
- **WHEN** the user submits "*ometer"
- **THEN** every headword, variant form and lemma ending in "ometer" is listed, and a newer query cancels the wildcard query

### Requirement: OED2 full-text search
While OED2 is active, the search field SHALL offer a full-text scope that matches the query against the whole entry text, including definitions, etymologies and quotations, with the same query syntax. Each result SHALL be a sense or entry section that contains the match. Opening a result SHALL show it with the matching words highlighted.

#### Scenario: Word in a quotation
- **WHEN** the user searches the full text for "Momus"
- **THEN** the results include senses of other entries whose quotations contain "Momus", and opening one shows that sense with "Momus" highlighted

#### Scenario: Quoted phrase
- **WHEN** the user searches the full text for "\"land speculations\""
- **THEN** only senses in which those words are adjacent are listed

#### Scenario: Very common word
- **WHEN** the user searches the full text for "the"
- **THEN** the first results are shown and the result list can be scrolled to the end without blocking input

### Requirement: Complete OED2 entry rendering
The application SHALL render every OED2 entry from its SGML with all of its text: headword group, pronunciation, part of speech, status signs, variant forms with their dates, etymology, numbered senses at every level, notes, quotations, tables, formulas and verse. Entities SHALL appear as their Unicode characters, and an entity without a mapping SHALL appear as written. No element's text SHALL be dropped.

#### Scenario: Nested senses
- **WHEN** the user opens an entry with branches (A, B), sections (I, II), senses (1, 2) and sub-senses (a, b)
- **THEN** each level shows its number and its indentation, and the numbers follow the source

#### Scenario: Quotations
- **WHEN** the user opens the entry "acceptably"
- **THEN** each quotation shows its date, author, work, location and text in a distinct style, in source order

#### Scenario: Status signs
- **WHEN** the user opens an entry or sense marked obsolete, not naturalized, erroneous or spurious
- **THEN** it shows the corresponding OED2 sign or label before its headword or sense

#### Scenario: Text completeness
- **WHEN** the full-disc check renders every entry
- **THEN** the text of each rendered entry contains every character of the entry's mapped source text outside markup, in order

### Requirement: OED2 pronunciation in IPA
The application SHALL show OED2 pronunciations in the International Phonetic Alphabet. The disc writes them in an ASCII transcription, and every symbol of that transcription SHALL map to its IPA form through a documented table that the full-disc check covers.

#### Scenario: Pronunciation of "acceptably"
- **WHEN** the user opens the entry "acceptably"
- **THEN** its pronunciation reads "ækˈsɛptəblɪ"

#### Scenario: Unmapped symbol
- **WHEN** the full-disc check finds a pronunciation symbol that the table does not map
- **THEN** the check fails and names the symbol and an entry that uses it

### Requirement: OED2 cross-reference navigation
Each OED2 cross-reference SHALL link to its target entry, and to the target sense when it names one. This includes references by headword, homograph number and part of speech, to the previous or next entry, to a lemma elsewhere in the same entry and to a quotation by its date. A reference that cannot be resolved SHALL show as plain text, not as a link.

#### Scenario: Reference to a numbered sense
- **WHEN** the user follows a reference to "dis-" sense 9
- **THEN** the entry "dis-" opens with sense 9 brought into view

#### Scenario: Reference to the previous entry
- **WHEN** the user follows a "prec." reference
- **THEN** the entry before the current one opens

#### Scenario: Unresolvable reference
- **WHEN** a reference names a headword that no entry has
- **THEN** its text is shown without link styling, and activating it does nothing

### Requirement: OED2 entry interaction
While OED2 is active, the entry view SHALL support the same reading actions as for CALD3: find in entry, copy, select all, print, text size, back and forward, and lookup of selected or double-clicked text. A lookup from OED2 text SHALL search OED2.

#### Scenario: Double-click lookup in a quotation
- **WHEN** the user double-clicks "Lorde" in the Coverdale quotation of "acceptably"
- **THEN** OED2 is searched for "Lorde", and Back returns to the earlier entry at its reading position

### Requirement: OED2 maintenance commands
`cald-tool` SHALL build the OED2 index, run an OED2 query and print the results, print the text of an entry as the application renders it, and report how many cross-references resolve, with each unresolved one listed by entry. These commands SHALL take the OED2 source as `--oed` or `CALD_OED` and exit with the project's status codes for usage, input and data errors.

#### Scenario: Cross-reference report
- **WHEN** a maintainer runs the cross-reference report on the full disc
- **THEN** it prints the resolved and unresolved counts as JSON, lists each unresolved reference with its entry, and exits 0

#### Scenario: Query from the command line
- **WHEN** a maintainer runs an OED2 query for "set" with a current index
- **THEN** the matching entries are printed with headword, part of speech and sense, in the order the application lists them
