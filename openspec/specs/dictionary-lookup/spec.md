# dictionary-lookup Specification

## Purpose

Provide complete offline dictionary lookup and readable linked entries while preserving the original dictionary's distinctions, search behavior, and navigation context.

## Requirements

### Requirement: Alphabetical incremental browsing
The application SHALL expose the complete headword list, support keyboard navigation and incremental positioning as text is typed, and preserve separate entries sharing the same spelling.

#### Scenario: Browse homographs
- **WHEN** the user types a headword with multiple entries and navigates the alphabetical list
- **THEN** each source entry remains individually selectable with its distinguishing labels

### Requirement: Dictionary search and spelling assistance
The application SHALL search words, inflections, phrases, and expressions using the original searchable fields and normalization, preserve supported wildcard and expression behavior, deduplicate only equivalent results, and offer spelling suggestions when no matches exist.

#### Scenario: Phrase or inflection lookup
- **WHEN** the user submits a phrase or inflected form represented in the source search records
- **THEN** matching entries or senses are listed and open at their matching location

#### Scenario: Query has no results
- **WHEN** no indexed entry matches a submitted query
- **THEN** the interface clearly shows no matches and offers selectable spelling alternatives when available

#### Scenario: Search syntax
- **WHEN** the user submits a wildcard or expression supported by the source search engine
- **THEN** results follow the documented source-derived query semantics and malformed expressions produce an understandable error

### Requirement: Complete linked entry rendering
The application SHALL render all source entry content, including senses, phonetics, grammatical labels, inflections, examples, usage labels, cross-references, and pronunciation actions, with working sense-level navigation.

#### Scenario: Linked sense lookup
- **WHEN** the user follows an entry or sense reference
- **THEN** the correct destination content opens and its referenced sense is brought into view

### Requirement: Entry supplements
The application SHALL expose collocations, extra examples, common learner errors, usage notes, word building, verb endings, associated pictures, and SMART thesaurus links wherever the source provides them.

#### Scenario: Open supplemental content
- **WHEN** the user activates a supplement on an entry containing that source material
- **THEN** the full corresponding content appears with working internal links and a route back to the entry

### Requirement: Context-preserving navigation
The application SHALL support back, forward, history selection, and lookup from selected or double-clicked text within dictionary and learning views, retaining the prior query and relevant scroll position.

#### Scenario: Return from lookup
- **WHEN** the user looks up a word within an entry and then goes back
- **THEN** the preceding entry, search context, and reading position are restored
