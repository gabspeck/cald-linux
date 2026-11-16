# Spec Delta

## MODIFIED Requirements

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
