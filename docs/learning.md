# Study pages and exercises

## Study pages

The original Study pages popup listed the topics of `aTopStudy` and
`aBottomStudy` (`cald3.data/custom.jar!/custom/content/study_pages.js`) in two
lists, "Vocabulary, Grammar, Pronunciation" (14 topics) and "General Information"
(18 topics), and showed the selected PDF through the Acrobat plugin. Entries link
to particular topics with `openStudyPage(group, row)`.

**Tools → Study Pages**, or a study link in an entry, opens a Kirigami page:

- A topic list with the same two groups and 32 topics, read from the original arrays.
  An entry link selects its topic.
- The PDF is rendered with Qt PDF from the `study_pages` collection, through a
  temporary copy under `QStandardPaths::CacheLocation` (`~/.cache/cald3` by default),
  removed when the topic changes or the page closes.
- **Previous page**, **Next page** and the page box move through the document;
  **Zoom In** and **Zoom Out** set 25–400 %, and **Fit Width** fits the page to the window.
- **Print** opens the system print dialog and prints the document;
  cancelling prints nothing.

The supplied PDFs contain no dictionary reference links. QtPdf detects web
addresses and email-like text (including phonetic examples); these are not
dictionary references. Entry study links select their source topic.

`tests/qml/tst_studypage.cpp` opens all 32 PDFs in `PdfMultiPageView`, inventories
their links, follows an entry link to "Irregular verbs", uses the page and zoom
controls and the Previous/Next buttons, prints to a PDF file (checking the page
count), and verifies that closing and reopening removes and recreates the
temporary document.

## Exercises

**Tools → Exercises** opens a Kirigami page with a grouped catalog and an integrated exercise view. The catalog is read from the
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
results; the native controls read the score and feedback sounds from the page five
times a second.

### Controls

| Control | Behavior |
| --- | --- |
| Check Answers | Marks each answer (tick, cross, question mark) and shows "N answered, C correct, W wrong." with the proportion bar |
| Show Answers | Fills in the correct answers and resets the count |
| Clear | Empties the answers; for pictures, restores the word list |
| More (grammar and vocabulary) | Next page of the exercise, wrapping round; the first page is random, as in the original |
| Show Me (pictures) | Hold the Show Me button to outline the selected object, or toggle the Show Me page/menu action |
| Print | Prepares the exercise with its print style sheets, title and source attribution, then opens a non-modal native print preview; picture output includes the source picture frames and word list |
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
only the five families above, and a page using one of the others reports
"exercise: unsupported interaction type …" in an inline message, which the exercise-wide test
treats as a failure. The parity inventory marks their engine code `excluded`.

The page actions are also available under **Tools → Exercise Actions** in
the hamburger menu and optional menu bar. Check Answers and Show Answers are
shown for text exercises; Show Me is shown for pictures; More is offered for
multi-page grammar and vocabulary exercises. The answer count and proportion
bar accompany the source content. Unsupported interactions and failed loads
produce inline errors.

Opening Help above an exercise preserves the loaded exercise and its answers.
Closing the exercise releases its browser and off-the-record profile; reopening
returns to the selected exercise. Double-clicking selected exercise text looks
it up in the main dictionary. Browser script replies carry the current page's
generation so old results cannot replace a newly chosen exercise's state.

Printing runs Chromium's PDF preparation asynchronously and renders the native
preview pages on the thread pool. Print-only headings and source attribution
are removed after preparation, and closing the preview leaves exercise
navigation and answers unchanged.

`tests/qml/tst_exercisepage.cpp` checks the 123-item catalog and menus, evaluates
correct and incorrect answers for all five supplied interaction families,
checks alternate type-in answers and normalization, exercises Check/Show/Clear,
picture guesses and feedback sounds, Show Me, More wrapping, Help and lookup.
It verifies text and picture PDF contents and preview cancellation, loads all
262 reachable pages with their pictures, and checks that unsupported types are
reported without building a question. The source-derived interaction probes
are in `tests/qml/data/exercise-probes.js`.
