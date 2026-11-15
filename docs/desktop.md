# Compact modes and desktop integration

## QUICKfind and SUPERwrite

The original `swapAll` switched one window between three layouts: the main
dictionary (800 × 600), QUICKfind (328 × 419) and SUPERwrite (488 × 374). The
compact layouts kept the search box, Find, Words/Results, the entry, Back to
main dictionary, Copy, Print and Help; they stayed on top of other windows and
turned on the cross-application lookup listener.

**Tools → QUICKfind** or **Tools → SUPERwrite** switches the native window:

- The search box keeps its query, and Words/Results and the entry stay
  available, stacked vertically. Lookups use the same search and entry services
  as the main window.
- The menu bar and the main-only toolbar items (My lists, Note, Tools, History,
  Cancel) are hidden; **Main dictionary** (Escape) returns. Menu shortcuts keep
  working.
- Each mode opens at the original size the first time and then keeps its own
  size and position, saved across restarts. Returning to the main dictionary
  restores its geometry.
- Compact modes ask the window manager to keep the window on top. X11 window
  managers honour this; most Wayland compositors decide placement themselves
  and may ignore it.
- QUICKfind shows entries like the original `qf.css`: no pronunciation,
  SMART thesaurus, pictures or supplements. SUPERwrite, the writing companion,
  follows `sw.css`: it keeps collocations, learner errors, usage notes, extra
  examples, word building and verb endings, and hides pronunciation, SMART and
  pictures.

`tests/test_gui_integration.py::test_quickfind_and_superwrite_modes` checks
query preservation, layout, on-top state, the hidden and kept entry content in
each mode, lookup in a compact mode, main geometry restoration and per-mode
geometry after a restart.

## Looking up text from other applications

The original QUICKfind captured the word under the mouse in other Windows
programs through a system hook. The native port offers three routes:

1. **Look up clipboard** (Tools menu, Ctrl+Shift+V): copy a word anywhere, switch
   to CALD3 and look it up. Whitespace is collapsed and surrounding quotes and
   punctuation are dropped, so `“look↵ up”` becomes `look up`. Empty text and
   text over 256 characters are refused with a message.
2. **Launcher commands**, for a desktop keyboard shortcut or a script:

   | Command | Effect |
   | --- | --- |
   | `cald-native --lookup WORD` | Look up WORD |
   | `cald-native --clipboard` | Look up the clipboard text |
   | `cald-native --quickfind` | Show the compact QUICKfind window |
   | `cald-native --clipboard --quickfind` | Both: the usual shortcut binding |

   When CALD3 is already running, the command hands the request to it over a
   per-user local socket and exits; the running window comes forward. A request
   made while the dictionary index is still loading is kept and run when it is
   ready. Only a lookup text (at most 256 characters), a clipboard flag and a
   QUICKfind flag are accepted.

   Examples: GNOME Settings → Keyboard → Custom Shortcuts with the command
   `cald-native --clipboard --quickfind`; KDE System Settings → Shortcuts →
   Custom Shortcuts; Hyprland `bind = SUPER, D, exec, cald-native --clipboard --quickfind`;
   Sway `bindsym $mod+d exec cald-native --clipboard --quickfind`.
3. **Automatic lookup of selected text** (opt-in, Preferences): while QUICKfind or
   SUPERwrite is open, selecting text in another application looks it up,
   through the desktop's primary selection. CALD3 ignores selections it owns,
   so selecting text in the dictionary does not trigger a lookup, and repeats
   of the same text are looked up once. The lookup updates the compact window
   without taking focus. Preferences states whether the current session
   supports it; the X11 and Wayland behaviour is described below.

`tests/test_activation.py` checks the message format, the launcher forwarding to
a running instance from a separate process, text normalization, and the
capture monitor (own selections, repeats, compact-mode gating).
`tests/test_gui_integration.py::test_activation_and_clipboard_lookup_paths`
checks forwarded lookups before and after loading, clipboard lookups, empty and
oversized text, and captured lookups.

## Copy and print

Copy and print follow the original `copyType` and `printType` scopes. Copies go
to the clipboard as plain text and HTML and end with the attribution
"Cambridge Advanced Learner's Dictionary - 3rd Edition © Cambridge University
Press 2008". Buttons (audio, pronunciation practice, notes) and the supplement
panels the original removed (SMART, collocations, learner errors, usage notes,
extra examples, word building, verb endings) are left out. Printing opens a
preview with the dictionary header and copyright footer; cancelling the preview
prints nothing and changes nothing else.

| Window | Copy | Print |
| --- | --- | --- |
| Main dictionary (toolbar Copy/Print, Dictionary menu) | current selection (Ctrl+Shift+C; with nothing selected, the selected block), entry, search results | current selection, entry (Ctrl+P), search results |
| QUICKfind, SUPERwrite | current selection, search results | current selection, search results |
| SMART thesaurus, Advanced search | current selection (Ctrl+C: the selected result), search results | the same |
| My lists | current selection (Ctrl+C), all (list name and entries) | the same |
| Pictures, word building, verb endings, colour key | | the page (Print button) |
| Study pages, exercises | | see [learning](learning.md) |

Search results are copied as one line per result, at most 1,000 (the original
`getSearchString(1000)`); the full view of SMART and Advanced search copies at
most 200 entries (`gi_LimitEntry`). Copied results keep the original result
colours, which the result list also uses: dark blue main entries and variants,
green phrasal verbs, light blue phrases, red idioms. **View → Colour key** shows
that key, as the original Colour key popup did.

Inside an entry, Ctrl+C is the browser's own copy of the selection, without the
cleaning above.

A rich clipboard entry made by CALD3 is turned into plain text when the
application quits: PySide crashes on exit while the clipboard still holds a
Python-made rich entry, and the text stays available to clipboard managers.

`tests/test_output.py` checks that a selection copies exactly the selected
words, that with no selection only the selected block is copied, the entry
scope without controls, result lines and colours, the attribution, preview
cancellation leaving navigation and lists unchanged, printing an entry, the
result colours and colour key, and SMART and list scopes.
