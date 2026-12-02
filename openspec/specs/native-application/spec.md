# native-application Specification

## Purpose

Deliver an installable, accessible native Linux dictionary application with offline operation and an auditable definition of complete CALD3 feature parity.

## Requirements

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

#### Scenario: OED2 acknowledgment
- **WHEN** an OED2 source is configured and the user opens the About page
- **THEN** the page acknowledges the Oxford English Dictionary, Second Edition, and the version of the disc in use, next to the CALD3 acknowledgment

### Requirement: Auditable full feature parity
The project MUST maintain an inventory linking every user-facing source control, mode, content family, setting, and action to its native destination and validation evidence. Full parity SHALL be declared only when every item passes; blocked platform behaviors MUST remain explicitly unresolved unless the user approves a documented scope exception.

#### Scenario: A source action is unimplemented
- **WHEN** any source inventory item has only a placeholder, static substitute for interactive behavior, or unverified platform adapter
- **THEN** the release checklist reports that item as incomplete and does not claim full feature parity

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

### Requirement: Dictionary sources
The application SHALL let the user configure a CALD3 folder and an OED2 source, either a disc image, a mounted disc or an `OED2.DAT` file. Each is chosen from the settings or given on the command line, remembered once it opens, and can be removed from the configuration. The settings SHALL show for each source whether it is reachable.

#### Scenario: Add OED2 from the settings
- **WHEN** the user chooses an OED2 disc image in the dictionary settings
- **THEN** the image is checked, remembered, and offered as a dictionary to switch to

#### Scenario: Unreadable OED2 choice
- **WHEN** the user chooses a file that is not OED2 data
- **THEN** the settings say why in place, the previous configuration is kept, and no dialog must be dismissed

#### Scenario: OED2 only
- **WHEN** no CALD3 folder is configured and an OED2 source is
- **THEN** the application starts with OED2 active and offers to add a CALD3 folder from the settings

### Requirement: Active dictionary switching
One configured dictionary SHALL be active at a time. The user SHALL be able to switch between configured dictionaries from a visible menu command with a keyboard shortcut. The window title and the search field SHALL name the active dictionary. Each dictionary SHALL keep its own last query and open entry, restored when the user switches back to it.

#### Scenario: Switch and return
- **WHEN** the user reads a CALD3 entry, switches to OED2, opens an entry there, and switches back to CALD3
- **THEN** the CALD3 entry, its query and its reading position are shown again

#### Scenario: Active dictionary restored at launch
- **WHEN** the user quits with OED2 active and launches the application again
- **THEN** OED2 is active and its last query is restored

#### Scenario: Active dictionary unreachable at launch
- **WHEN** the dictionary that was active is unreachable at launch, for example an unmounted disc, and the other configured dictionary is reachable
- **THEN** the other dictionary opens and a passive message says which source could not be reached

### Requirement: Commands of the active dictionary
While OED2 is active, the application SHALL hide the commands, pages and settings that only CALD3 provides: SMART thesaurus, advanced search filters, pictures, study pages, exercises, pronunciation audio and practice, and the entry buttons for CALD3 supplements. Their shortcuts SHALL do nothing. Commands that apply to both dictionaries SHALL stay available.

#### Scenario: Menus with OED2 active
- **WHEN** OED2 is active and the user opens the hamburger menu or the menu bar
- **THEN** no CALD3-only command is listed, and lists, notes, history, help, settings and the dictionary switch command are listed

#### Scenario: Page open during a switch
- **WHEN** a CALD3-only page such as the SMART thesaurus is open and the user switches to OED2
- **THEN** the page closes and the OED2 search page is shown

### Requirement: Lookup commands use the active dictionary
The launcher's lookup and clipboard commands, the compact window and lookups from selected text SHALL search the active dictionary. The command line SHALL accept an option that opens the application with a given OED2 source active.

#### Scenario: Clipboard lookup with OED2 active
- **WHEN** OED2 is active and the user invokes the clipboard lookup command with "momus" on the clipboard
- **THEN** the running window shows the OED2 entry "Momus"
