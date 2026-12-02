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

## OED2 entries

OED2 entries are built from their SGML by `src/core/oed2render.*` into the
same paragraphs, so viewing, selection, find, copy, print and accessibility
work as for CALD3. The SGML is read back from the disc through the index's
word range for the entry (`docs/search-index.md`), entities are mapped with
the reviewed table (`oed2-format.md`), Greek inside `<gk>` is written in Greek
letters from the OED's ASCII key, and pronunciations inside `<ph>` are mapped
to IPA with `src/core/oed2-phonetics.tsv`.

The renderer has a style row for each of the 88 tag names the disc uses; a
tag without one is rendered as plain text and counted.

| Element | Rendering |
| --- | --- |
| `hg` | the first paragraph: headwords (`hw`) bold and larger, the pronunciation in parentheses and IPA ("acceptably (ækˈsɛptəblɪ), adv."), the part of speech (`ps`) in italic with the homograph number (`hm`) as a superscript; text after the group continues the line |
| `etym`, `et` | in square brackets, continuing the line, as in print |
| `vfl` | a paragraph in smaller type: dates (`vd`) and bold forms (`vf`) |
| `s0`–`s7a`, `s7n`, `sn`, `sgk` | a paragraph indented one level per enclosing sense, starting with the number in bold accent color: "A.", "I.", "1.", "a." for `s1`, `s2`, `s3`–`s5`, `s6` and `sn`; "(a)" and "(i)" for `s7a` and `s7n`; Greek letters for `sgk` |
| status | before the headword, sense or form: † obsolete (`obs`), ‖ not naturalized (`ali`), ¶ erroneous (`err`), the label "spurious" (`spu`) |
| `qp`, `pqp`, `q` | each quotation its own paragraph, indented below its sense in smaller type: date (`qd`) bold, author (`a`, `ba`) in small capitals, work (`w`, `tt`, `s`) in italic, location (`lc`) and text (`qt`) in roman |
| `n`, `p`, `db`, `cb`, `sub`, `par` | notes in smaller type, derivative and comment blocks, subordinate lemmas indented, paragraph breaks |
| `bl`, `il`, `cf`, `la`, `gr`, `i`, `b`, `sc`, `x`, `r` | bold lemmas, bold italic phrases, italic cited forms, labels and grammar, small capitals for authors and cross-reference words, roman inside italic |
| `ed` | an editorial insertion in square brackets |
| `fq` | the frequency after "rare" as a superscript with a minus sign ("rare−1") |
| `su`, `in`, `co`, `cu`, `frac`, `fr`, `pi`, `nu`, `dn` | superscripts and subscripts; fractions as numerator ⁄ denominator |
| `ov`, `bo`, `bu`, `ss`, `ssb`, `ssi`, `chem`, `bch`, `form` | overlines and underlines in formulas, sans-serif letters standing for shapes ("an L-shape") |
| `table`, `l`, `xhd` | one paragraph per row with tab stops at equal column widths (`&tab.` separates the cells); a heading row in bold |
| `verse`, `l` | one paragraph per line, indented |
| `xr` with `x`, `xs`, `rx`, `xi`, `xd` | a link to the target the index resolved: the entry, its sense or the quotation; unresolved references stay plain text |

Anchors are the entry (`e<n>`), each sense (`e<n>.<k>`, running to the next
sense, so the outline covers its definition) and each quotation
(`e<n>.q<k>`). A full-text result opened from the result list highlights the
query's words in the text.

An entry larger than 32 KB opened at a sense is built in two parts. The first
skips the SGML before the sense without building anything (it only follows
the open elements), then builds the sense and about a screen beyond it (6,000
characters, at most 30,000) and is shown. The full entry is built and laid
out next, and replaces the first part with the same paragraph at the same
place on screen. "set v.¹" (543 KB, the largest entry) opened at its last
sense builds its first part in about 1 ms. Opened at its head, a large entry
is built the same way from its start, and the first part ends at a paragraph
boundary.

The entry page keeps up to eight recently shown documents, one per entry,
ready to show again. Besides the current one they hold at most 200,000
characters, since a laid-out document takes about 140 bytes per character:
the largest CALD3 entries have 20,000 to 40,000 characters, the largest OED2
entries a few hundred thousand.

`cald-tool oed-entry HEADWORD|ORDINAL` prints entries as rendered, one
paragraph per line. `cald-tool oed-validate --render` renders all 291,588
entries (33 s on the development machine) and checks that each contains every
character of its source text in order (entities mapped, Greek and IPA
transliterated, markup removed), that no tag lacks a style and that no
pronunciation symbol is missing from the table. On the supplied disc it
passes.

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
