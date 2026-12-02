# personal-library Specification

## Purpose

Keep learners' vocabulary collections, annotations, reading history, and display preferences durable and separate from the original dictionary installation.

## Requirements

### Requirement: Personal vocabulary lists
The application SHALL support creating, renaming, and deleting lists, adding the selected dictionary entry, removing entries, selecting saved entries, and copying or printing selected or complete list content.

#### Scenario: Maintain a list across sessions
- **WHEN** the user creates a list, adds entries, renames it, removes an entry, and restarts
- **THEN** the resulting list and its remaining entry links are preserved

### Requirement: Entry annotations
The application SHALL support creating, editing, viewing, and deleting entry notes, retaining their association with the source entry, and confirming bulk note deletion before removing all notes.

#### Scenario: Notes survive navigation and restart
- **WHEN** the user saves a note, navigates away, and restarts the application
- **THEN** the same note appears on the associated entry and remains editable

### Requirement: Persistent history and preferences
The application SHALL retain navigation history and last query, text size, autoplay selection, and visibility choices for phonetics, UK/US speakers, microphones, grammar labels, irregular endings, SMART thesaurus, and other entry buttons.

#### Scenario: Restore display settings
- **WHEN** the user changes display and audio settings and restarts
- **THEN** the selected settings are restored and consistently apply to entries opened through search, lists, history, and supplementary views

### Requirement: Transactional personal data
The application MUST keep committed personal data intact across failed corpus indexing and interrupted writes.

#### Scenario: Corpus cache is deleted
- **WHEN** the search cache is removed and rebuilt
- **THEN** saved lists, notes, history, and preferences remain available

#### Scenario: Personal data in another format
- **WHEN** the application opens personal data whose format version it does not write
- **THEN** it reports that the format is not recognized, leaves the file unchanged and does not convert it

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
