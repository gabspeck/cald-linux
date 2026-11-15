# Study pages and exercises

## Study pages

The original Study pages popup listed the topics of `aTopStudy` and
`aBottomStudy` (`cald3.data/custom.jar!/custom/content/study_pages.js`) in two
lists, "Vocabulary, Grammar, Pronunciation" (14 topics) and "General Information"
(18 topics), and showed the selected PDF through the Acrobat plugin. Entries link
to particular topics with `openStudyPage(group, row)`.

**Tools → Study pages**, or a study link in an entry, opens the native window:

- A tree with the same two groups and 32 topics, read from the original arrays.
  An entry link selects its topic.
- The PDF is rendered with Qt PDF from the `study_pages` collection, through a
  temporary copy in the user's temporary directory.
- **Previous page**, **Next page** and the page box move through the document;
  the zoom box sets 25–400 %, and **Fit width** fits the page to the window.
- **Print** opens the system print dialog and prints the chosen page range;
  cancelling prints nothing.

The PDFs contain no link annotations, so links go one way, from entries into
study pages. The Acrobat plugin's own text search and selection are not
reproduced.

`tests/test_study_preferences.py` opens and renders all 32 PDFs, follows an entry
link to "Geographical names", uses the page and zoom controls and the
Previous/Next buttons, and prints to a PDF file (checking the page count), with
a cancelled print producing nothing.

## Exercises

**Tools → Exercises** opens the exercise window. The catalog is read from the
original `content/popup/exercises_menu.xul` in `cald3.jar`: Grammar (8),
Vocabulary (8), Pictures (58) and Exam practice (49, in nine groups: FCE
Reading, FCE Use of English, CAE Reading, CAE English in Use, CPE Reading, CPE
Use of English, IELTS Reading, BEC Vantage Reading, BEC Higher Reading), 123
exercises in all.

### How the pages run

The exercise pages and their original engine (`content/js/exercise.js`) run in
the isolated web view. Pages are served from a dedicated `cald://exercise/`
host so that the picture exercises' frames share one origin, and original
chrome resources (style sheets, marker images, the engine) from
`cald://chrome/`. Each page gets a content policy that allows only those
scripts. The policy blocks inline handlers, `eval` and `new Function`, so the
application's `exercise-shim.js`:

- re-attaches the four inline handlers the supplied pages use
  (`top.LoadManager.onLoad`, `top.Exercises.setPictureCount`,
  `top.Exercises.listClick`, `top.Exercises.PEGuess`);
- replaces `CExercise.prototype.visit`, which created questions with `eval`,
  with the same dispatch by name;
- provides the `CExercises` controller of `ex_standard.js` (check, show,
  clear, picture selection, guesses, Show Me) inside the page;
- draws image-map outlines with SVG, as the original `outline_area` binding did
  with jsGraphics (hover, and Show Me).

The engine's two string timers (`setTimeout("CTimerTick()")`) are rewritten to
function timers when `exercise.js` is served. The page never navigates to report
results; the window reads the score and feedback sounds from the page five
times a second.

### Controls

| Control | Behavior |
| --- | --- |
| Check Answers | Marks each answer (tick, cross, question mark) and shows "N answered, C correct, W wrong." with the proportion bar |
| Show Answers | Fills in the correct answers and resets the count |
| Clear | Empties the answers; for pictures, restores the word list |
| More (grammar and vocabulary) | Next page of the exercise, wrapping round; the first page is random, as in the original |
| Show Me (pictures) | Press and hold to outline the selected word's object |
| Print | Prints the exercise with its print style sheet (the print-only task wording and answer lines); a picture exercise prints its header, word list and picture together, like the original `print.html` |
| Help | Opens the original help topic "To do an exercise" |

In picture exercises, choose a word, then click its object in the picture. A
right guess hides the word and plays the original "correct" sound, a wrong one
the "wrong" sound. Double-clicking a word in any exercise looks it up in the main
window.

### Coverage

Grammar and vocabulary pages come from `gAgram`/`gAvoc` in `custom.jar`
(page counts per exercise). As in the original, those counts leave out the last
file of nine exercises (for example `voc/adj.txt/e05.html`), so More never
reaches them. The 49 `exam/*/*_print/*_print.htm` files are not referenced by
the original code; exam pages print through their print style sheets instead.

The supplied pages use five interaction families: select box (134 pages),
type-in (57), picture word matching (58), single choice (16) and multiple
choice (4). Type-in answers ignore case and leading or trailing spaces and
punctuation, and accept the supplied alternatives (`correct2`, `correct3`, …;
26 inputs have them).

The engine also contains click, word and sentence dictation, anagram,
drag-and-drop and hint types. No supplied page uses them, so they are not
supported (a scope exception approved on 2026-11-15): the page adapter builds
only the five families above, and a page using one of the others logs
"exercise: unsupported interaction type …", which the exercise-wide test
treats as a failure. The parity inventory marks their engine code `excluded`.

`tests/test_exercises.py` checks the catalog against the original menu, page
adaptation, each data-backed family with real pages (right and wrong answers,
alternatives, keyboard typing, scoring, Show Answers, Clear), the picture flow
(selection, guesses, sounds, Show Me, Clear), More wrapping, double-click
lookup, Help, and printing of a text and a picture exercise, with a cancelled
print producing nothing. It also loads every one of the 262 reachable pages and
fails on any script error, unsupported inline handler or console warning from
the engine.
