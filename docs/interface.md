# Main window and keyboard use

The main window has a menu bar, a toolbar, the Words/Results lists on the left
and the entry on the right. The splitter and the window can be resized; the
minimum size is 720 × 480. The menu bar repeats every toolbar command, so all
commands stay reachable at any width and from the keyboard (Alt+letter).

| Keys | Action |
| --- | --- |
| Ctrl+F | Focus the search box |
| Enter (search box) | Search |
| Typing in the search box | Position the alphabetical word list |
| Enter (word or result list) | Open the selected word or entry |
| F6 / Shift+F6 | Move between search box, visible list and entry |
| Tab / Shift+Tab (entry) | Move between links and buttons in the entry |
| Alt+Left / Alt+Right | Back / Forward |
| Ctrl+L | Look up the text selected in the entry |
| Ctrl+Shift+V | Look up the clipboard text |
| Ctrl+= or Ctrl++ / Ctrl+- / Ctrl+0 | Larger / smaller / normal text |
| Ctrl+Shift+M | My lists |
| Ctrl+Shift+N | Note for the current entry |
| Ctrl+, | Preferences (platform shortcut) |
| Escape | Leave QUICKfind or SUPERwrite |
| Ctrl+Q | Quit |

F6 is the way out of the entry view: Tab cycles inside the web content, like a
browser page. Compact modes hide the menu bar, but its shortcuts keep working.

Every focusable native control has an accessible name. Text size follows the
original's three sizes (Small, Medium, Large) and applies to the entry and to
the word and result lists. Appearance can follow the system or be forced to
Light or Dark. Forced appearances also set an explicit Qt palette, because some
platform themes ignore Qt's color-scheme request; the entry page switches with
it through CSS `light-dark()` colors.

Typing and pressing Enter quickly cancels the pending word-list positioning, so
the result list stays in front.

`tests/test_gui_integration.py::test_main_shell_keyboard_focus_names_scaling_and_appearance`
checks accessible names, menu coverage, keyboard lookup, F6 and Tab movement in
and out of the entry, text scaling, both appearances, and the minimum size.
