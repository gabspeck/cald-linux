# Entry rendering

Dictionary entries are rendered natively. The lookup thread turns entry XML
into formatted paragraphs (`src/core/entrydocument.*`) and lays them out with
`QTextLayout`; `EntryView` (`src/app/services/entryview.*`), a `QQuickItem`
inside a `Flickable`, draws the paragraphs that intersect the viewport through
`QSGTextNode::addTextLayout`. `EntryController` (`entrycontroller.*`) opens
entries and pages, keeps the reading position and routes links.

## From source XML to paragraphs

- Elements the original drew as boxes start a paragraph: entry, head, the
  posblock, gwblock, sense, idiom, runon, phrasal verb and phrase-record blocks
  and their header, body and tail parts, examples, definitions, collocation
  categories and table rows. Includes start a paragraph too (the original's
  included header).
- Hidden as in the original stylesheet: `infs`, `sense_h`, `picref`, `note`,
  `scroll_tag`, a posblock's own `posblock_h` and `headpan`, a phrasal verb's
  own header, guide words in `gwblock_h2`, `pos` in `posblock_h2`, and `gram`
  in the entry head.
- Display preferences remove content while building: phonetics (`pron`,
  `prons`), UK and US speakers (by the recording's icon), microphones
  (`pronunciation-practice`), grammar labels (`gram`, `grams`), irregular
  endings (`infgrp`), SMART panels (`smartt_container`) and other buttons
  (collocations, learner errors, extra examples, usage notes, word building,
  verb endings). QUICKfind and SUPERwrite drop what `qf.css` and `sw.css`
  hid.
- Panels (collocations, common learner errors, extra examples, usage note,
  SMART thesaurus) are collapsed headers; activating one builds the entry
  again with it open, keeping the header where it is on screen.
- Controls are an icon (drawn by the view from the desktop icon theme) and a
  label: UK and US recordings (play), Practise (pronunciation recording),
  Note, Word building, Verb endings. Thumbnails are image paragraphs decoded
  on the lookup thread.
- Icon slots reserve the base font's line height and measured horizontal
  advance, independently of the smaller control label. Nonbreaking slots and
  gaps keep icons with their labels when a narrow pane wraps. Font-size
  changes retain the font's point or pixel units. Font metrics are resolved
  during layout so XML parsing remains usable by QCore-only maintenance tools.
- Links are kept in a table, not in formats: entry and sense references,
  SMART categories (each with the panel's other categories as "See also"),
  study pages, non-defining words (look up), pictures. Every link is checked
  again by `parseEntryLink` when activated. Adjacent SMART category labels
  are separated by a muted middle dot with spaces, outside the clickable labels.
- The stylesheet's padding and margins become spaces that are dropped before
  closing punctuation and at paragraph ends.

The full-corpus test renders all 36,840 entries with every panel open in
about 4.6 s: no unknown tags, 445,502 valid links, 107,267 recordings that all
resolve. Word-building and verb-ending pages (6,107) are script-free HTML,
read with `QTextDocument::setHtml` and converted to the same paragraphs; their
`<a url>` links resolve through the index to entries (3,298 links).

## Showing, scrolling and caching

`EntryController::open` builds on the lookup thread and lays out through the
target (the result's highlight element, a kept paragraph, or a saved scroll
offset) plus two screens, shows that part, and lays out the rest in a second
job. The context element gets a filled box and the focus element an outline,
as the original's result selection did. A width, color or text-size change
builds the entry again in the background and keeps the paragraph at the top of
the viewport in place; a change that arrives while an entry is opening applies
to that entry. The last eight complete documents are kept, so Back, Forward
and reopening show them without the lookup thread. While the user types, the
headword the word list rests on (for 120 ms) is built ahead of time.

## Interaction and accessibility

Mouse selection spans paragraphs; Copy puts the selected text on the
clipboard, one line per paragraph. A double-click looks up the word under the
pointer. Tab and Shift+Tab move a visible focus frame through the links and
leave the view after the last (or before the first); Enter or Space activates
the focused link; F6 is never taken by the view. The Menu key and a right
click request the context menu.

Screen readers see the entry as a read-only document (`entryaccessible.cpp`):
its text, a selection, character geometry, and each laid-out link as a child
with the hyperlink and press interfaces. An automated AT-SPI walkthrough
(`tests/accessibility/atspi-walkthrough.sh`, recorded in `acceptance.md`)
reads the text and named links through Qt's bridge; a manual check with Orca
is still to be recorded there.

## Performance

`cald-bench` (see `performance.md`), 2026-11-15:

| Measurement | Reference p95 (median) | Minimum p95 (median) |
| --- | --- | --- |
| Query to the first result's entry at its sense (60 queries including get, set, run, go, take, put) | 34 ms (5.8 ms) | 69 ms (8.9 ms) |
| Largest five entries, request to first frame | 35 ms (23 ms) | 65 ms (42 ms) |

Theme icons are rasterized on the interface thread (QIcon is for that
thread), so they are preloaded after the window's first frame, one per
event-loop turn, and an icon not yet loaded is drawn a turn after the entry
appears.

## Visual review

The 2026-11-21 `sniping` regression covers point and pixel fonts at 10, 16 and
24 units in 320- and 1,000-pixel panes. `tst_entrydocument` checks that icons
fit their reserved width and height, block anchors start at their own
paragraphs, and inflection labels keep their separating spaces.
`tst_entryview::focusBorderStaysBetweenParagraphs` checks actual painted
pixels for a border crossing into a neighboring paragraph. Paragraphs have a
small vertical inset and highlight borders stay within their section bounds.
All source entry anchors are checked after trailing empty paragraphs are
trimmed. Selection, accessible text and printed output remove layout-only
control markers.

For a targeted light/dark screenshot pair, inside `nix develop`:

```sh
CALD_TEST_CORPUS="$PWD/CALD3" CALD_TEST_INDEX="$PWD/build/test-index.cidx" \
  CALD_GALLERY_QUERY=sniping CALD_GALLERY_FONT_SIZE=14 \
  CALD_GALLERY_DIR="$PWD/build/layout-review" build/bin/tst_entrygallery
```

`CALD_GALLERY_WIDTH` optionally changes the pane width. The gallery opens at
the top while retaining the search result's focus/context highlighting.

`build/bin/tst_entrygallery` renders a fixed sample of 52 entries (every
737th entry plus run and ability) in light and dark colors to
`build/entry-gallery/` (or `CALD_GALLERY_DIR`). Reviewing the gallery against
the source XML and the prototype's source-derived styles found and fixed:
the first character of every paragraph highlighted (an empty selection range
passed to the scene graph), icons and thumbnails not drawn, missing spaces
where the original relied on padding ("run/rʌn/"), spaces before closing
brackets, and a relayout race that could bring back the previous entry.
"See picture" references (`picref`) are links to the picture dictionary, as
in the original main and QuickFind views (`document.css`, the `#pic` binding);
SuperWrite hides them. They were hidden everywhere until 2026-11-15.
Comparing the gallery with the original Windows application in both
appearances remains to be done by someone who can run it.

## Spike: choosing the rendering path (task 4.1)

The five largest entries were measured from the request to the first presented
frame that shows them, in `cald-bench --tier reference|minimum` (see
`performance.md`): go (229 KB of XML plus 135 includes, 1,070 paragraphs), get
(781), come (742), put (595) and run (570). Each open starts with an empty
block cache, on a lookup thread whose fonts were warmed at startup, with the
search index attached as in the application.

### First attempt: a QTextDocument per entry

The design proposed building a `QTextDocument` with `QTextCursor` and laying it
out completely on the lookup thread. Measured on the development machine,
unconstrained:

- With every source id as an anchor name and every link as an anchor href in
  the character formats, building "go" took 81 ms. Almost all of it was format
  interning: nearly every text run had a unique format. With one shared format
  the same insertion took 10 ms (probe of 4,810 text runs: 182 ms against
  10 ms).
- Keeping ids and links in separate tables and building inside one edit block
  brought "go" to 7–8 ms of building plus 10–12 ms of layout of the whole
  document, 17–31 ms to the first frame.
- In the emulated reference tier, "go" still took 45–74 ms (build 12–21 ms,
  full layout 26–34 ms) and failed the 50 ms target.

### Chosen path: paragraphs laid out progressively

The builder produces its own paragraphs (text, format ranges, margins and
indent) instead of a `QTextDocument`, which removes the document's insertion
cost. Paragraphs are laid out front to back with `QTextLayout`: before the
entry is shown only through the target position plus two screens (about 60
paragraphs), and the rest by a second lookup-thread job right after the first
frame, attached in order (`layoutRange`, `attachLayouts`). The view grows as
layouts arrive.

| Tier | 95th percentile, request to first frame | Median | Whole entry laid out ("go") |
| --- | --- | --- | --- |
| Reference | 36 ms (target 50 ms) | 16 ms | 39–66 ms after the request |
| Minimum | 69 ms (target 100 ms) | 34 ms | 76–135 ms after the request |

Unconstrained, every entry appears within one frame interval of its request
(13–18 ms; part of it is the wait for the next frame). The slowest samples are
the first open of "go", whose include files are not yet in the block cache.

`EntryView` and its scene-graph text node stay as designed; the per-block
`ListView` fallback is not needed. A render check (`tst_entryview`) confirms
that `QSGTextNode::addTextLayout` does not add a layout's own position, so the
view passes each paragraph's position explicitly.

### Consequences for later tasks

- Selection, link focus, hit testing and accessibility work over the paragraph
  model (paragraph index and offset), not `QTextCursor`.
- Printing and copying with formatting build a `QTextDocument` from the
  paragraphs on demand.
- A paragraph's y is known only once the paragraphs above it are laid out, so
  opening at a sense lays out through that sense first.
