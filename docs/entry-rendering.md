# Entry rendering and local content boundary

Entries are read as XML and translated into semantic HTML. The adapter preserves
source text, sense IDs, metadata, phonetics, grammar, inflections, examples,
frequency labels, region labels, references, and supplements. Header fragments
are expanded from `fs/include`; their local IDs do not replace the main entry's
sense anchors. Recursive/cyclic includes and XML document types/entities are
rejected. Presentation icons are replaced with labelled actions.

All 36,840 main entry files passed the rendering scan. The report in
`entry-render-coverage.json` records 103 encountered tags (including expanded
fragments), attribute counts, and no unknown main-entry tags. Picture, study,
audio, note, and recording actions are translated into typed native action
URLs rather than executed source JavaScript.

## Supplements

The original attaches each supplement button through an XBL binding in
`content/xbl/contentHtmlList.xml` and opens a popup. The native port maps them
as follows:

| Source element / binding | Original popup | Native destination |
| --- | --- | --- |
| `collpan` / Collocation | `POPUP_COLLOC` | Inline "Collocations" section |
| `clepan` / CommonError | `POPUP_COM_ERROR` | Inline "Common learner errors" section |
| `upan` / UsageNote | `POPUP_US_NOTES` | Inline "Usage note" section |
| `extraexamps` / ExtraExample | `POPUP_EXTRA` | Inline "Extra examples" section |
| `smartt` / SmartThesaurus | `POPUP_SMART` | Inline "SMART thesaurus" section; category links open the thesaurus window |
| `word-building` / WordBuilding | `POPUP_WORD_BUILDING` | "Word building" link opens `extra/wordbuild/<name>.HTM` in a content window |
| `verb-endings` / VerbEndings | `POPUP_VERB` | "Verb endings" link opens `extra/vending/<name>.HTM` in a content window |
| `picref`, `sk_img onclick` / pic | `POPUP_PICTURES` | Picture action opens the picture window at the TOC row and area |

Inline sections keep the entry in place, so collapsing a section is the route
back. Content windows have Back/Forward, and their entry links open in the main
window, which keeps its own history. Like the original, the native port takes
the file name after the first `/` of the icon's `file` attribute; entries spell
verb endings `vendings/V…` while the collection is `vending.skn`.

`tests/test_supplements.py` checks one real entry per supplement and scans the
corpus: 327 collocation, 377 learner-error, 28 usage-note and 5,268 extra-example
entries render non-empty sections, every word-building and verb-ending link
resolves, and every picture action names an existing picture. Source entries
name 51 picture area IDs that their picture lacks (some are only part of a
compound ID such as `72800/8476`). The original compares area IDs exactly, so it
opens those pictures without a highlight, and the native port does the same.

The web view uses an isolated profile and an application-owned `cald:` scheme.
Only declared corpus collections and the fixed CSS/selection-script assets can
be requested. Resource paths are validated; file, HTTP, WebSocket, and other
external requests are blocked. Entry XML cannot introduce executable tags or
native methods. Every action validates its name, exact argument set, IDs, and
paths. A restrictive content policy disallows external connections, plugins,
forms, arbitrary scripts, and unapproved styles. A nonce permits the application's
own display-preference stylesheet.

The GUI acceptance test exercises a real Chromium view with its sandbox enabled,
keyboard lookup, entry text rendering, UK/US audio labels, alphabetical activation,
and back/forward navigation. It is opt-in because restricted containers may not
support Chromium's required sandbox operations:

```sh
CALD_RUN_GUI=1 CALD_TEST_INDEX=/tmp/cald-search.sqlite \
  python -m pytest tests/test_gui_integration.py -q
```

Do not disable Chromium's sandbox in the application to work around a restricted
test environment. Run the test in an environment that supports it.

## Navigation

The main window keeps one history of opened entries (the last 20, stored in
`user.sqlite`). Each item records the entry, focused sense, query and scroll
offset. Back, Forward (Alt+Left/Right) and the History menu restore all of these
and re-run the restored query so the result list matches, selecting the restored
result without opening another entry.

A search result opens with the original's ARL focus fields applied
(`selectDictItemResult`): the `focus` element gets a green outline, the
`context` block (or the focus element when they are the same) gets the pale
highlight box, and the view scrolls to the `highlight` element.

Double-clicking text in an entry or a content window looks it up; the page sends
its own scroll offset with the request, so Back returns to the same reading
position even when the compositor's scroll report lags. Tools > Look up selection
(Ctrl+L) does the same for a selection made with the keyboard. Links in content
windows (word building, verb endings, pictures) open entries in the main window,
so its Back action returns to the previous entry.

GUI tests run Chromium on the offscreen platform with `--disable-gpu` (set in
`tests/conftest.py`); its GPU process crashes intermittently there.
