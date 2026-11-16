# SMART thesaurus, advanced search and pictures

The three discovery tools open from **Tools** (hamburger menu or menu bar) as
pages above the window's columns. The entry being read stays as it was below
them; Back closes the page. Choosing a word on any of them opens its entry at
that meaning in the main window and closes the page; reopening the tool from
the Tools menu shows it as it was left.

## SMART thesaurus

In the original, each sense's SMART button opened a popup listing that sense's
categories (the first active, the others under "See also"). Its Browse button
showed the category page: broader categories, parent, siblings and children.
Choosing a category searched the SMART index for the category code as a
prefix (`"CODE*"`), showed the result count, and listed the matching words in
full or as a compact list.

**SMART Thesaurus** (`ThesaurusPage.qml`, `ThesaurusBrowser`, core
`thesaurus.cpp`) keeps that behavior and adds the full hierarchy:

- A category link in an entry's SMART panel opens the page at that category.
  The panel's other categories are listed under "See also" and stay listed
  while moving among them.
- **Tools → SMART Thesaurus** opens the hierarchy at its root: all 2,177
  categories, including the three reconstructed pages (see
  [thesaurus reconstruction](thesaurus-reconstruction.md)). Rows expand and
  collapse with the arrow, Right and Left, or Space; selecting a category
  expands the way to it.
- **Find a category** filters by title and keeps the broader categories of
  each match visible.
- **Related Categories** lists the selected category's broader categories,
  parent, the category itself, narrower categories and related (sibling)
  categories as its source page records them, then See also. Activating one
  selects it. A reconstructed page says that its hierarchy is unavailable.
- The heading shows the category title and the number of matches. Results
  open in full by default, as in the original: each meaning under a heading
  linked to its entry, the first 200 at once and **Show 200 more** for the
  rest. Untick **Expanded Results** for the compact list.

The thesaurus is read on the thread pool the first time the page opens (all
category pages of `st.skn`), and searches run on the lookup thread's discovery
channels, so they never cancel a search or entry in the main window.

## Advanced search

The filters come from `g_AS_Array` in `cald3.data/custom.jar!/custom/content/as.js`
(`catalogs.cpp`), read from the selected corpus. There are seven filters with
99 values; each also offers "any".

| Filter | Values (index token) |
| --- | --- |
| Category | headwords (`\|1\|`); phrasal verbs (`\|2\|`); phrases (`\|3\|`); idioms (`\|4\|`); definitions (`\|5\|`); examples (`\|6\|`) |
| Frequency | Essential (`\|7\|`); Improver (`\|8\|`); Advanced (`\|9\|`) |
| Part of speech | adjectives (`\|10\|`) to phrasal verbs (`\|26\|`), 17 values |
| Grammar | C-countable nouns (`\|27\|`) to usually singular (`\|53\|`), 27 values |
| Usage | abbreviation (`\|54\|`) to written abbreviation (`\|74\|`), 21 values |
| Region | British English only (`\|75\|`); American English only (`\|76\|`); other regions (`\|77\|`) |
| Topic | Biology (`\|78\|`) to Weather & climate (`\|99\|`), 22 values |

As in the original `doAdvSearch`, the optional words and each chosen value's
token are joined into one query and searched in the advanced-search index:
every term must match the same record, punctuation is removed, and repeated
records with the same sense and display text are listed once. With only
filters chosen, the search returns every record carrying all of their tokens.

**Advanced Search** (`AdvancedSearchPage.qml`, `AdvancedFilters`) has the
words field and one choice per filter. **Find** (or Enter in the words field)
searches; with nothing chosen it searches nothing and says to choose a filter
or enter a word. **Clear** sets every filter back to "any", empties the words
and removes the results and the count. A malformed query is explained in place.
The heading names the words and values searched, with the count. Results show
in full or as a compact list, as in the thesaurus.

## Picture dictionary

The original Pictures popup listed the 677 pictures of `pict.skn/toc.skn` and
showed the selected picture's HTML page, whose image map areas looked up the
pictured word (`areaClick`) in a "Picture Look Up" popup. Entry thumbnails and
"See picture" links (`openPictureDictionary(row, area)`) opened the popup at a
table-of-contents row with one area outlined.

**Picture Dictionary** (`PicturePage.qml`, `PictureBrowser`, core
`pictures.cpp`) opens from Tools, from an entry thumbnail, or from a "See
picture" link:

- The list has every picture with its thumbnail (476 pictures have one; the
  rest show the picture scaled down). **Find a picture** filters by title.
  Pictures and thumbnails are decoded on the thread pool
  (`image://corpus/...`, `CorpusImageProvider`).
- The picture keeps its image map. Clicking a part looks it up; a click outside
  every part looks up the picture's own word where the page has one. Each part
  that names a word can be reached with Tab, shows its label while focused, and
  is looked up with Enter or Space; screen readers see it as a button named
  after the part. An entry link's part is outlined.
- **Picture Look Up** beside the picture shows the chosen meaning from its
  `as.skn` record, as the original popup did. **Show in Dictionary** (or the
  meaning's heading) opens the entry at that meaning in the main window.
- Back and Forward in the page header move between the pictures viewed.

Parts are read from the page's `AREA` tags: rectangles, circles and polygons
with numeric coordinates and an `areaClick('<sense>', '<entry>')` call. Two
parts name only the sense; their entry comes from the index. Two areas have no
call and five pictures' own click names no target; they look up nothing. Any
other script is ignored, never run. Entry links naming an area the picture does
not have open it without an outline.

## Verification

- `tst_thesaurus` (core): 2,177 categories reachable from the root with no
  problems, KJA's relations and 219 matches, the three reconstructions,
  precedence of an original page (synthetic corpus), evidence errors, export,
  and the expanded results document.
- `tst_thesauruspage`: browsing from the root with the filter, related and
  narrower categories, expanded and compact results, opening a result in the
  main window with Back to the earlier entry, opening from an entry's SMART
  panel with See also and returning to the unchanged entry, a reconstructed
  category, and reopening the page right after closing it.
- `tst_catalogs` and `tst_advancedsearch`: the seven filters and 99 values in
  source order; filter-only, multi-filter and words-plus-filter searches equal
  to the index's results; expanded and compact results; opening a result; Clear;
  an empty Find; a malformed query; no modal dialogs.
- `tst_pictures` and `tst_picturepage`: all 677 pages parse, every image
  exists, all 1,904 targets name a sense of the named entry, 476 thumbnails,
  shape hit-testing; the look-up-a-pictured-object scenario with the keyboard
  and the mouse, Show in Dictionary, reopening at the same picture, an entry's
  picture link with its part outlined, Back and Forward.

Double-clicking text inside the original's result lists looked the word up; the
compact lists are not selectable text, so activating a row opens its entry
instead (a scope exception approved on 2026-11-15). The expanded views are
entry text and support double-click lookup.
