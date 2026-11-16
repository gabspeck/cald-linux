# Spec Delta

## MODIFIED Requirements

### Requirement: Native desktop interface
The application SHALL use native controls for search, navigation, settings, lists, notes, and audio actions, following the KDE Human Interface Guidelines for layout, navigation, wording, spacing, and iconography. It SHALL use the desktop's theme, fonts, icons, and color scheme, render dictionary content natively with integrated PDF and web views where source content requires them, and provide adaptive layouts, scalable text, and light and dark appearances.

#### Scenario: Resize and change appearance
- **WHEN** the user changes desktop appearance, scales text, or resizes the window
- **THEN** controls and embedded content remain readable and primary actions remain reachable

#### Scenario: Narrow window
- **WHEN** the window is narrower than the width needed to show the word list and the entry side by side
- **THEN** the application shows one column at a time, opening an entry moves to the entry column, and Back returns to the list

#### Scenario: Desktop color scheme changes while running
- **WHEN** the user switches the desktop between a light and a dark color scheme with the application open
- **THEN** native controls and the rendered entry adopt the new colors without restarting or reloading the entry

## ADDED Requirements

### Requirement: Documented HIG conformance
The project MUST keep a conformance checklist that maps each window, page, and dialog to the applicable KDE HIG rules, records each deviation with its reason, and is updated whenever the interface changes.

#### Scenario: Interface change without checklist update
- **WHEN** a page is added or its layout changes and the checklist has no reviewed entry for it
- **THEN** the release checklist reports that page as unreviewed

### Requirement: Non-blocking feedback
The application SHALL report recoverable conditions, such as no matches, missing source audio, an unavailable microphone, or a cancelled print, in place or as a passive notification, without a modal dialog. Modal confirmation SHALL be used only before destructive actions that cannot be undone.

#### Scenario: Missing pronunciation file
- **WHEN** the user activates a pronunciation whose source audio is missing
- **THEN** an inline or passive message explains the failure and the user can continue reading and searching without dismissing a dialog

#### Scenario: Delete all notes
- **WHEN** the user chooses to delete all notes
- **THEN** the application asks for confirmation before deleting them

### Requirement: Discoverable commands
Every command SHALL be reachable from a visible menu, whether the hamburger menu or the menu bar the user can show or hide, and every frequent command SHALL have a keyboard shortcut that follows the desktop's standard shortcuts where one exists, shown next to the command.

#### Scenario: Menu bar hidden
- **WHEN** the user hides the menu bar
- **THEN** every command it contained is still available from the hamburger menu, and the user can show the menu bar again from that menu

#### Scenario: Standard shortcuts
- **WHEN** the user presses the desktop's standard shortcuts for find, back, forward, preferences, help, and quit
- **THEN** the corresponding application command runs
