# Main window, settings and keyboard use

The C++ application (`build/bin/cald`) uses Qt Quick and Kirigami. Wide windows
show Words/Results beside the entry; narrow windows show one page at a time.
Opening a result brings the entry forward. The page-row Back arrow returns
to the list in a narrow window. The entry's Back, Forward and History commands
restore earlier entries, search text and reading positions.

The search field has focus at launch. Typing positions the alphabetical word
list; Enter searches and opens the first result. Choosing a word from the list
also works for spellings that cannot be entered as queries. Unsuccessful
searches offer spelling suggestions; malformed queries are explained inline.
Initial index preparation shows progress, Cancel and Resume in the window.

Every command appears in the hamburger menu. Ctrl+M toggles the optional menu
bar and saves that choice. Features still being ported have disabled commands.

## Two dictionaries

With a CALD3 folder and an OED2 source configured, one of them is active. The
window title ("Cambridge Advanced Learner’s Dictionary" or "Oxford English
Dictionary") and the search field's placeholder ("Look up a word in OED2")
name it. **Dictionary → Switch to OED2 / Switch to CALD3** (Ctrl+Shift+D)
changes it; the command is disabled until both are configured. Each dictionary
keeps its last query, entry and reading position, shown again on return, also
after a restart; the active one is the one shown at the next launch. Pages only
CALD3 has close on a switch, and the search page shows.

While OED2 is active, the commands, pages and settings only CALD3 has are
hidden and their shortcuts do nothing: SMART Thesaurus, Advanced Search,
Picture Dictionary, Study Pages, Exercises, SUPERwrite, pronunciation audio and
practice, and the entry buttons for CALD3 supplements. Lists, notes, history,
help, settings, QUICKfind and the switch command stay. A word-list row opens
its own entry (OED2 lists each homograph with its part of speech). A
**Headwords / Full text** choice under the search field, shown only for OED2,
selects the scope: Full text searches definitions, etymologies and quotations,
lists senses, and highlights the query's words in the opened entry. The choice
is kept across restarts. Clipboard and selection lookup, double-click lookup
and QUICKfind search the active dictionary.

Opening a list item, note or history page of the other dictionary switches to
it. When that dictionary is not configured or cannot be reached, a message
says so in place, names it and points to Settings → Dictionaries; nothing
switches and the item is kept. When the dictionary that was active cannot be
reached at launch (an unmounted disc), the other opens and a passive message
says which source is missing. `cald --oed PATH` (or `CALD_OED`) opens with
that OED2 source active.

| Keys | Action |
| --- | --- |
| Ctrl+F | Focus and select the search text |
| Enter in search | Search and open the first result |
| Down in search | Focus the visible word or result list |
| Enter in a list | Open the selected word or result |
| F6 / Shift+F6 | Cycle between search, the visible list and the entry |
| Tab / Shift+Tab in the entry | Move between links; leave at the ends |
| Enter on an entry link | Follow the link |
| Alt+Left / Alt+Right | Restore the previous / next history page |
| Ctrl+Shift+D | Switch between CALD3 and OED2 |
| Ctrl+L | Look up selected entry text |
| Ctrl+Shift+V | Look up clipboard text |
| Ctrl+C in the entry | Copy the selection |
| Ctrl+Shift+C | Copy the entry selection from the menu |
| Ctrl++ / Ctrl+- / Ctrl+0 | Larger / smaller / normal text |
| Ctrl+M | Show or hide the menu bar |
| Preferences shortcut shown in the menu | Configure CALD3 |
| Ctrl+Q | Quit |

Standard shortcuts follow the desktop's `QKeySequence::StandardKey` settings.
Double-clicking an entry word looks it up; Back restores the earlier entry
and position. Selection can span paragraphs. The entry context menu offers
copy and lookup.

## Settings

**Configure CALD3…** opens a Kirigami Addons ConfigurationView. Changes are
saved immediately in `$XDG_CONFIG_HOME/cald3rc` (normally `~/.config/cald3rc`)
using a generated KConfigXT class. Lookup stays available while settings are open.

| Page | Controls |
| --- | --- |
| Appearance and Text | Follow System, Light or Dark; Small, Medium or Large text; menu bar visibility |
| Audio | Autoplay Off, UK or US; playback remains part of task 7.1 |
| Entry Content | Phonetics, UK/US speakers, practice buttons, grammar, irregular endings, SMART and other supplements |
| Dictionaries | CALD3 folder and OED2 source (disc image or OED2.DAT, or a mounted disc's folder): current path with "cannot be reached" when unmounted or moved, choosers, Remove (when both are configured); a choice that cannot be used is explained in place and the previous configuration kept; each is remembered after a successful open |
| Search Index | Rebuild, progress and Cancel; the current index remains usable during a rebuild |
| About CALD3 | KAboutData version, platform information and original content acknowledgments; with OED2 configured, its acknowledgment and the disc's version |

Text size affects entries, supplements, alphabetical words and result rows.
Visibility changes rebuild the displayed entry on the lookup thread and keep
its reading position. Cached entries made with older settings are invalidated.
Back and Forward use the current settings. Choosing another dictionary folder
clears the previous corpus's results and cached entries and restores the chosen
corpus's saved session. Personal data remains associated with its corpus.

Light and Dark select the installed Breeze schemes and set Qt's color-scheme
hint. Follow System restores the desktop's choice. Entry formats follow the
live Kirigami theme palette. The Nix shell supplies the Breeze schemes and icons.

## Verification

`tests/qml/tst_mainwindow.cpp` covers lookup, adaptive columns, history, menus,
shortcuts and focus cycling. `tests/qml/tst_dictionaryswitch.cpp` covers the
switch command and what each dictionary shows on return, CALD3 pages closing,
the hidden CALD3 commands, the Full text scope and its highlights, lookups with
OED2 active and the OED2 acknowledgment; `tests/qml/tst_launch.cpp` the
dictionaries opened at launch. `tests/qml/tst_preferences.cpp` covers each settings
page, form bindings, non-modal behavior, persistence in a fresh process, and
settings across search, direct entry opening, history and supplements.
Tests use private configuration and data folders.

`tests/qml/tst_entrycontroller.cpp` covers selection, keyboard links and the
text/hyperlink accessibility API. Manual screen-reader checks remain in
`docs/acceptance.md`; the page checklist is in `docs/hig-conformance.md`.
`tests/qml/tst_lists.cpp` covers the My Lists page and settings when opening a
saved meaning. Compact modes and other prototype features remain tracked by
the active OpenSpec change.

## My Lists

Open **Personal → My Lists** (Ctrl+Shift+M). The page toolbar and
**Personal → List Actions** offer New List, Rename, Delete, Add Current Entry,
Remove and Open. Enter or a double-click opens the selected saved meaning.
Ctrl+F returns to search. Name editing stays in the page; deleting a list
requires confirmation. Removing an entry removes only that membership.

Copy and Print offer the selected saved entry or the whole list, with the
dictionary's attribution. Print opens a native preview. Closing it leaves
the list and reading history unchanged. Saved lists survive restarting and
are associated with the corpus content hash rather than the search index.

## Notes

**Personal → Note for This Entry** (Ctrl+Shift+N) opens the note for the current
meaning. Type an optional title and plain text, then choose **Save Note**.
Source note buttons open their associated meaning. An entry with saved notes
shows a message with **View Notes**.

**All Notes** lists saved annotations. Enter or a double-click edits the
selected note; **Open Note Entry** opens its source entry and meaning. Note
actions are also in the Personal menu. Deleting all notes requires
confirmation and leaves lists intact. A failed save leaves the draft editable
and reports the error inline. `tst_notes` verifies navigation and restart
persistence, distinct meanings, editing, rollback and bulk deletion.

## Restored state

History, the last query, the selected vocabulary list and window state survive
restart and search-index rebuilds. Wayland leaves window placement to the
compositor. See [personal-data.md](personal-data.md) for the file locations,
and durability checks.
