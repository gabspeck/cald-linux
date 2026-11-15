# native-application Specification

## Purpose

Deliver an installable, accessible native Linux dictionary application with offline operation and an auditable definition of complete CALD3 feature parity.

## Requirements

### Requirement: Native desktop interface
The application SHALL use native controls for search, navigation, settings, lists, notes, and audio actions, with integrated rich-content and PDF views, resizable layouts, scalable text, and light and dark appearances.

#### Scenario: Resize and change appearance
- **WHEN** the user changes desktop appearance, scales text, or resizes the window
- **THEN** controls and embedded content remain readable and primary actions remain reachable

### Requirement: Keyboard and accessible navigation
The application SHALL expose descriptive accessible names, visible focus, logical tab order, keyboard activation of primary actions, and a reliable route between native controls and embedded content.

#### Scenario: Complete lookup without a mouse
- **WHEN** a keyboard user searches, selects a result, follows a content link, and returns to search
- **THEN** each operation is possible with visible focus and without a focus trap

### Requirement: Offline application lifecycle
The application SHALL run dictionary and learning features without a network service, display actionable errors for missing corpus or runtime dependencies, and keep the interface responsive during indexing and large searches.

#### Scenario: Launch without network access
- **WHEN** all external networking is unavailable and the supplied corpus is present
- **THEN** lookup, learning content, personal data, audio, and help remain usable

### Requirement: Contained embedded content
The application MUST restrict embedded content to validated corpus and application resources, expose only necessary application actions, and prevent legacy content from opening arbitrary local files, running system commands, or making unsolicited external requests.

#### Scenario: Unexpected external resource
- **WHEN** a rendered document requests an unapproved external URL or local file
- **THEN** the request is blocked without breaking the rest of the entry view

### Requirement: Installable application and help
The application SHALL provide documented Linux installation and launch commands, a desktop launcher, corpus selection, source acknowledgments, original help topics with working navigation, and guidance for modern desktop integration and recovery.

#### Scenario: Fresh installation
- **WHEN** the user follows the installation instructions on a documented supported Linux environment
- **THEN** the application starts without Wine, locates or lets the user select CALD3, and exposes offline help

### Requirement: Auditable full feature parity
The project MUST maintain an inventory linking every user-facing source control, mode, content family, setting, and action to its native destination and validation evidence. Full parity SHALL be declared only when every item passes; blocked platform behaviors MUST remain explicitly unresolved unless the user approves a documented scope exception.

#### Scenario: A source action is unimplemented
- **WHEN** any source inventory item has only a placeholder, static substitute for interactive behavior, or unverified platform adapter
- **THEN** the release checklist reports that item as incomplete and does not claim full feature parity
