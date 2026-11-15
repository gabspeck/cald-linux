# Help

The original Help popup loaded the RoboHelp WebHelp centre from `help.skn`
(`help_cald3.htm`), whose frames, contents and search were built by scripts.
**Help → Help contents** (F1) opens the native help window instead:

- The contents tree is read from the original `whxdata/whtdata0.xml`: 63
  topics in 16 books, in their original order.
- A **CALD3 on Linux** book adds pages the Windows help could not have: CALD3
  on Linux (corpus selection, data locations, first start), Keyboard shortcuts,
  Looking up words from other applications (clipboard, desktop shortcuts,
  automatic lookup and its Wayland limits), Pronunciation practice, and Solving
  problems (missing or damaged collections, rebuilding the index, audio,
  backups of personal data).
- Topics are rendered without the RoboHelp scripts. Links between topics stay
  in the help window, with Back and Forward; images come from the help
  collection; web addresses in the acknowledgements open only when clicked.
- **Find a help topic** narrows the contents to topics whose title or text
  contains all the words typed, in place of the original Search tab.

Every window has a Help route: F1 opens the main dictionary, QUICKfind or
SUPERwrite topic for the current mode, and Help buttons in the SMART thesaurus,
advanced search, picture, study, exercise, list, note, preferences, content and
colour key windows open their original topic (`help.ROUTES`); pronunciation
practice opens its native page. The Help menu also lists the legal notices and
the editorial and software acknowledgements.

`help.skn` also contains `CALD help centre 170108.zip`, a January 2008 archive of
the same 349 files. Its pages differ only in byte layout; the visible text of
every page matches, and the original code never opens it, so the native help
uses the extracted files.

`tests/test_help.py` checks the contents, that every topic renders without
RoboHelp scripts and all its links and images resolve offline, the native
pages' links, and the archive. `tests/test_gui_integration.py::test_help_contents_links_search_and_routes`
opens all 68 topics in the real view and checks links, Back/Forward, finding a
topic and the F1 and window routes.
