# Full-corpus checks and acceptance

## Reproducible commands

From the repository root, with the runtime from the README:

```sh
# Full-corpus resolution, rendering and search checks (about one minute).
cald-native --corpus CALD3 --full-check docs/full-corpus-report.json

# Automated tests; the opt-in GUI tests need Chromium's sandbox and a Qt platform.
cald-native --corpus CALD3 --build-index /tmp/cald-search.sqlite
CALD_RUN_GUI=1 CALD_TEST_INDEX=/tmp/cald-search.sqlite python -m pytest -q
```

`--full-check` hashes every original file before and after the run and fails
if any file was added, removed or changed. `docs/full-corpus-report.json` is the
report from the supplied corpus.

## Results on the supplied corpus

| Check | Result |
| --- | --- |
| Original files | 1,024 files, 548 MB; identical before and after |
| Validation | 13 collections, no errors; 376,731 include, 456,423 SMART, 20,359 entry, 12,423 word-building and 247,010 pronunciation references resolve; 3 reconstructed SMART pages |
| Entry rendering | all 36,840 entries render; 767,433 anchors; no unknown tags |
| Headword search | 41,886 headwords searched; 38 return no results as typed queries (below); all 41,886 open from the word list |
| SMART thesaurus | 2,177 categories; 80,250 records, all linked to entries; category `FjE` has no words |
| Advanced search | all 99 filters return results |
| Pictures | 677 pictures, 1,904 hotspots, no unsupported scripts |
| Study pages | 32 PDFs, 74 pages, all open |
| Exercises | 123 exercises, 262 reachable pages, all present |

The 38 headwords without results are words whose spelling contains a hyphen,
apostrophe, parenthesis or digit pattern that the original query rule removes
or joins (for example `aide-mémoire` becomes `aidemémoire`, while the index holds
`aide` and `mémoire`), plus `geddit?`, where `?` is a wildcard. The original
applied the same rule (`search.js`), so it found nothing for them either,
including from its own word list, which searched for the label. Here a word-list
choice whose search finds nothing falls back to entries whose headword is
exactly that label (ignoring markup such as the subscript in `vitamin B12` and
digit separators such as `$64000`/`$64,000`), so all of them open. Typing their
parts (`aide mémoire`) also works. The full list is in the report.

## Cross-feature scenario

`tests/test_acceptance.py` runs one session against the supplied corpus:
follow an entry cross-reference to its sense and back; save that entry to a list
and write a note on it; open the SMART thesaurus from the entry and a word from
it; run a filter-only advanced search and open a result; open a study page from
an entry link; answer and check an exercise; restart and open the saved entry
from the list with its note; and confirm with checksums that the original files
were only read.

## Other automated coverage

`tests/test_gui_integration.py`, `tests/test_exercises.py` and
`tests/test_output.py` cover the main window, compact modes, help, pictures,
audio state, every exercise page and family, and copy/print scopes; their
documents in `docs/` describe what each checks.

## Hands-on acceptance (task 10.4)

The user accepted task 10.4 on 2026-11-15 without a separate integrated run.
What has hands-on evidence, and what was accepted on automated evidence only:

| Area | Evidence |
| --- | --- |
| Microphone and playback | Real session on Hyprland/Wayland with PipeWire (`docs/pronunciation.md`) |
| Wayland session | Hyprland 0.57.1: main window, Study and Exercises windows, QUICKfind, the portal global shortcut and clipboard lookup while unfocused (`docs/desktop.md`) |
| X11 session | Not run; automated tests only (offscreen platform) |
| Keyboard and accessibility | Automated focus order, F6, accessible names and keyboard lookup; no keyboard-only or screen-reader session |
| Appearance and scaling | Automated palette and text-size checks. Known failure on NixOS with the PyPI PySide6: the session's qt5ct/qt6ct theme plugin cannot load, so "System" appearance is Qt's default light Fusion rather than the desktop theme |
| Printing | Preview, cancellation and PDF output automated; no real printer |
| Offline | No network access by design and blocked in web views; no network-isolated run |

