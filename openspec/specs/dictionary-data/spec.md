# dictionary-data Specification

## Purpose

Expose the supplied CALD3 dictionary and learning resources offline while preserving the original distribution and recovering safely from invalid data or obsolete caches.

## Requirements

### Requirement: Read original corpus without Windows runtime
The application SHALL read the supplied entry, popup, headword, search, thesaurus, audio, picture, thumbnail, study, exercise, include, and help resources without Windows executables, DLLs, or Wine, preserving source identifiers and resource relationships.

#### Scenario: Complete corpus is available
- **WHEN** the user selects the supplied complete CALD3 directory
- **THEN** every supported resource collection is accessible through its corresponding application feature, including references across collections
- **AND** validation reports collection counts and unresolved references rather than silently discarding content

### Requirement: Source distribution remains intact
The application MUST keep original corpus and legacy profile files unchanged, and store generated indexes, settings, recordings, and user data outside the original distribution.

#### Scenario: Read-only distribution
- **WHEN** CALD3 is readable but not writable and the user runs searches and saves a list
- **THEN** both operations succeed using writable user directories
- **AND** original source bytes remain unchanged

### Requirement: Rebuildable corpus index
The application SHALL identify caches by corpus identity and index version, build them with visible progress and cancellation, and replace them only after a successful build without blocking the interface. At launch it SHALL detect corpus changes from the path, size, and modification time of every original file; full content hashing SHALL be used when building an index and for explicit manifest verification.

#### Scenario: Interrupted rebuild
- **WHEN** indexing is cancelled or interrupted
- **THEN** the previous compatible index remains usable and an incomplete replacement is not used

#### Scenario: Corpus changes
- **WHEN** an original file is added, removed, or changes size or modification time, or the index format becomes incompatible
- **THEN** the application rebuilds its index before returning results from that corpus and retains personal data

#### Scenario: Launch with an unchanged corpus
- **WHEN** the application starts and every original file has the path, size, and modification time recorded in the index
- **THEN** the index is used without reading original file contents

#### Scenario: Content changed without metadata change
- **WHEN** the user suspects an original file changed while keeping its size and modification time
- **THEN** manifest verification hashes the files, reports the changed file, and the user can force an index rebuild

### Requirement: Invalid resource diagnostics
The application MUST validate table bounds, compressed content lengths, and resource paths and report an actionable collection-specific error for missing or malformed resources.

#### Scenario: Truncated audio archive
- **WHEN** an audio collection is truncated
- **THEN** the application reports the affected resource and keeps unaffected dictionary functions usable

#### Scenario: Resource escapes corpus
- **WHEN** a resource reference resolves outside the selected corpus or approved application assets
- **THEN** the application refuses access and does not expose the external file
