# desktop-integration Specification

## Purpose

Integrate dictionary lookup with Linux desktop workflows while preserving the original compact modes and clearly exposing the capabilities of the current desktop session.

## Requirements

### Requirement: QUICKfind compact lookup
The application SHALL provide a compact QUICKfind mode with lookup results and entry access, preserve the active query when switching modes, and restore the main dictionary view on request.

#### Scenario: Switch between compact and main modes
- **WHEN** the user enters QUICKfind, looks up a word, and returns to the main dictionary
- **THEN** the selected word and query remain active and the main window geometry is restored

### Requirement: SUPERwrite writing companion
The application SHALL provide a compact SUPERwrite writing-companion mode preserving the source mode's lookup, entry, and writing-reference actions, with independent geometry and access back to the main dictionary.

#### Scenario: Use the writing companion
- **WHEN** the user switches from the dictionary to SUPERwrite and performs a lookup
- **THEN** the source mode's writing-reference actions remain available and returning to the main window preserves the lookup

### Requirement: Cross-application lookup
The application SHALL let the user look up text from other applications by copying it and invoking clipboard lookup, from within the application or through the launcher bound to a desktop shortcut, and SHALL register a global lookup shortcut through the desktop portal where the session provides one.

#### Scenario: Copy then look up
- **WHEN** the user copies a word in another application and invokes clipboard lookup from the application or a desktop shortcut
- **THEN** the requested window shows the matching entry without the user typing the word

#### Scenario: Global shortcut unavailable
- **WHEN** the session provides no global-shortcut portal or the user denies the shortcut request
- **THEN** the application explains how to bind the launcher command in the desktop's settings, and clipboard lookup keeps working without losing access to compact modes

### Requirement: No automatic text capture
The application MUST NOT read text from other applications except on an explicit user action. Automatic capture of text selected or pointed at in other applications, which the original performed through a Windows hook, is an approved scope exception.

#### Scenario: Selecting text elsewhere
- **WHEN** the user selects text in another application while QUICKfind or SUPERwrite is open
- **THEN** the application performs no lookup until the user invokes clipboard lookup or the lookup shortcut

### Requirement: Copy and print scopes
The application SHALL copy and print current selections, entries, search results, thesaurus and advanced-search results, lists, pictures, study content, and exercises wherever the original offers these scopes, preserving readable text, meaningful structure, and source attribution.

#### Scenario: Copy selected entry text
- **WHEN** the user selects a portion of an entry and chooses Copy selection
- **THEN** the clipboard contains the selected content rather than the entire entry or unrelated controls

#### Scenario: Print results and cancel
- **WHEN** the user prints a result set and cancels the print dialog
- **THEN** the requested results are previewable and cancellation leaves navigation and personal data unchanged
