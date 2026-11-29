## MODIFIED Requirements

### Requirement: Transactional personal data
The application MUST keep committed personal data intact across failed corpus indexing and interrupted writes, and provide a recoverable backup before upgrading its persistent format.

#### Scenario: Corpus cache is deleted
- **WHEN** the search cache is removed and rebuilt
- **THEN** saved lists, notes, history, and preferences remain available

#### Scenario: Upgrade to lists shared by dictionaries
- **WHEN** the application first opens personal data written before items carried their source dictionary
- **THEN** it writes a backup, then keeps every list, item, note and history entry with CALD3 as its source dictionary, renaming a list only when two lists would otherwise share a name

## ADDED Requirements

### Requirement: Items keep their source dictionary
Every list item, note and history entry SHALL record the dictionary it was saved from. Lists SHALL hold items from any configured dictionary, and the lists, notes and history views SHALL show every item with its dictionary's name. History SHALL be one sequence across dictionaries.

#### Scenario: Mixed list
- **WHEN** the user adds a CALD3 entry and an OED2 entry to the same list
- **THEN** the list shows both, each with its dictionary's name, and both remain after a restart

#### Scenario: Notes on both dictionaries
- **WHEN** the user writes a note on the CALD3 entry "set" and another on the OED2 entry "set"
- **THEN** the notes view lists them as two notes, each with its dictionary's name, and each appears only on its own entry

### Requirement: Opening an item from the inactive dictionary
Opening a list item, note or history entry saved from the inactive dictionary SHALL switch to that dictionary and open the item at its sense. Back and Forward to a history entry of the other dictionary SHALL switch in the same way. When that dictionary is no longer configured or reachable, the application SHALL say so in place and stay on the active dictionary.

#### Scenario: Open an OED2 item with CALD3 active
- **WHEN** CALD3 is active and the user opens a list item saved from OED2
- **THEN** OED2 becomes active and the item's entry is shown at its sense

#### Scenario: Back across dictionaries
- **WHEN** the user opens an OED2 item from a list while reading a CALD3 entry, then goes back
- **THEN** CALD3 becomes active and the earlier entry is shown at its reading position

#### Scenario: Source no longer reachable
- **WHEN** the user opens an item saved from OED2 while the OED2 disc image has been moved
- **THEN** an inline message names the missing source and offers the dictionary settings, the active dictionary stays active, and the item is kept
