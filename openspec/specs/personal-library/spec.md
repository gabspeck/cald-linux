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
The application MUST keep committed personal data intact across failed corpus indexing and interrupted writes, and provide a recoverable backup before upgrading its persistent format.

#### Scenario: Corpus cache is deleted
- **WHEN** the search cache is removed and rebuilt
- **THEN** saved lists, notes, history, and preferences remain available

### Requirement: Non-destructive legacy import
The application SHALL offer explicit import of recognizable original CALD3 lists, annotations, history, and preferences, preview supported and unsupported records, avoid duplicate records on repeated import, and leave original files intact.

#### Scenario: Import a legacy profile
- **WHEN** the user previews and confirms import from a supported legacy profile
- **THEN** supported records appear in the native application with preserved entry associations and an import report

#### Scenario: Unrecognized legacy records
- **WHEN** a profile contains unsupported or unresolvable records
- **THEN** the preview identifies them and importing supported records neither deletes nor rewrites the originals
