# Spec Delta

## Purpose

Integrate dictionary lookup with Linux desktop workflows while preserving the original compact modes and clearly exposing the capabilities of the current desktop session.

## ADDED Requirements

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

### Requirement: Cross-application lookup capabilities
The application SHALL support source-equivalent cross-application lookup through available desktop interfaces, detect capabilities for the active X11 or Wayland session, and provide explicit clipboard lookup and a configurable user-invoked shortcut where supported. It MUST disclose unavailable automatic text capture and avoid claiming that fallback behavior is exact parity.

#### Scenario: Automatic lookup is supported
- **WHEN** the user enables cross-application lookup in a session with a working adapter and selects source-supported text in another application
- **THEN** QUICKfind receives the intended word and displays the matching entry

#### Scenario: Automatic capture is unavailable
- **WHEN** the current desktop provides no supported automatic text-capture interface
- **THEN** the application explains that limitation and allows the user to copy text and invoke clipboard lookup without losing access to compact modes

### Requirement: Copy and print scopes
The application SHALL copy and print current selections, entries, search results, thesaurus and advanced-search results, lists, pictures, study content, and exercises wherever the original offers these scopes, preserving readable text, meaningful structure, and source attribution.

#### Scenario: Copy selected entry text
- **WHEN** the user selects a portion of an entry and chooses Copy selection
- **THEN** the clipboard contains the selected content rather than the entire entry or unrelated controls

#### Scenario: Print results and cancel
- **WHEN** the user prints a result set and cancels the print dialog
- **THEN** the requested results are previewable and cancellation leaves navigation and personal data unchanged
