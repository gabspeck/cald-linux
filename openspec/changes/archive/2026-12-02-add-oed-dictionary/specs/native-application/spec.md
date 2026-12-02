## MODIFIED Requirements

### Requirement: Installable application and help
The application SHALL provide documented Linux installation and launch commands, a desktop launcher, corpus selection, source acknowledgments, original help topics with working navigation, and guidance for modern desktop integration and recovery.

#### Scenario: Fresh installation
- **WHEN** the user follows the installation instructions on a documented supported Linux environment
- **THEN** the application starts without Wine, locates or lets the user select CALD3, and exposes offline help

#### Scenario: OED2 acknowledgment
- **WHEN** an OED2 source is configured and the user opens the About page
- **THEN** the page acknowledges the Oxford English Dictionary, Second Edition, and the version of the disc in use, next to the CALD3 acknowledgment

## ADDED Requirements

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
