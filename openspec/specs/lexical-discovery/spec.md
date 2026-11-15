# lexical-discovery Specification

## Purpose

Help learners explore related vocabulary through the original SMART thesaurus, advanced lexical filters, and linked illustrated dictionary resources.

## Requirements

### Requirement: SMART thesaurus exploration
The application SHALL expose the full source SMART category hierarchy, parent and related categories, category search, result counts, and compact and expanded result views with entry and sense links.

#### Scenario: Explore a semantic category
- **WHEN** the user opens SMART from an entry or browses from the thesaurus root
- **THEN** the corresponding category, related categories, and linked vocabulary are available without losing the original entry context

### Requirement: Source-defined advanced filters
The application SHALL offer every filter and value defined by the original advanced-search resources, combine selected filters with optional search text, show result counts, and support clearing the form and switching between compact and expanded results.

#### Scenario: Filters without a word query
- **WHEN** the user selects one or more advanced filters and leaves the optional word field empty
- **THEN** the application returns entries satisfying the selected source filter combination

#### Scenario: Reset advanced search
- **WHEN** the user clears the advanced-search form
- **THEN** all filters return to their neutral values and previous results and counts are cleared

### Requirement: Interactive picture dictionary
The application SHALL provide every supplied picture category and thumbnail, display full-size illustrations, and preserve labelled hotspots and links to associated dictionary entries.

#### Scenario: Look up a pictured object
- **WHEN** the user opens an illustration and activates a labelled hotspot
- **THEN** the matching source word or sense opens and the illustration remains reachable

### Requirement: Reconstruct known missing SMART pages
The application SHALL reconstruct absent category pages IID, KJAA, and F+B from surviving source labels and indexed sense associations, mark them as reconstructed, and identify unavailable hierarchy details. It MUST prefer any available original page, preserve original files, and report recovery provenance without inventing category relationships.

#### Scenario: Follow a reference to a reconstructed category
- **WHEN** an entry links to IID, KJAA, or F+B and the original category document is absent
- **THEN** the source category label and all surviving indexed sense links are available with a reconstruction notice and explicit unavailable hierarchy details

#### Scenario: Complete corpus supplies an original page
- **WHEN** the selected corpus contains the original category page
- **THEN** its original content takes precedence over reconstruction

#### Scenario: Supporting source evidence is incomplete
- **WHEN** the surviving label or indexed sense cannot be resolved unambiguously
- **THEN** the application reports the missing or conflicting evidence rather than inventing a page
