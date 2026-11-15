# SMART thesaurus, advanced search and pictures

## SMART thesaurus

In the original, each sense's SMART button opened a popup listing that sense's
categories (the first active, the others under "See also"). Its Browse button
showed the category page: broader categories, parent, siblings and children.
Choosing a category searched the SMART index for the category code prefix
(`"CODE*"`), showed the result count, and listed the matching words in a full
entries view or a compact list.

The native SMART window keeps that behavior and adds the full hierarchy:

- Opening a category link in an entry selects that category. The other
  categories of the same sense appear as "See also" items.
- **Tools → SMART thesaurus** opens the window at the root of the hierarchy,
  which has all 2,177 categories, including the three reconstructed pages (see
  [thesaurus reconstruction](thesaurus-reconstruction.md)).
- The filter box above the tree finds categories by title and keeps their
  broader categories visible.
- The Related categories list shows the selected category's broader
  categories, parent, the category itself, narrower categories and related
  (sibling) categories, as recorded on its source page. Activating an item
  selects that category. Reconstructed pages state that their hierarchy is
  unavailable.
- The status line shows the number of matches. Results open in the full view
  by default, as in the original; untick **Expanded results** for the compact
  list. Activating a result opens the entry in the main window at that sense,
  with the original focus highlight, and keeps the SMART window open.

`tests/test_catalogs_discovery.py` checks the KJA ("Drawing and painting")
category: 219 matches, its relations, navigating to a narrower category and
back, See also, focused entry links, the reconstructed IID page, and the title
filter. It also checks that every category's parent chain reaches the root,
that every relation on every page names an existing category, and that all
80,250 SMART records link to an entry.

Double-clicking text inside the original's results looked the word up; the
native result list is not selectable text, so activating a row opens its entry
instead, where double-click lookup works (a scope exception approved on
2026-11-15; the same applies to advanced search results).

## Advanced search

The filters come from `g_AS_Array` in `cald3.data/custom.jar!/custom/content/as.js`,
read through the corpus resolver like any other source resource. There are
seven filters with 99 values; each also offers "any".

| Filter | Values (index token) |
| --- | --- |
| Category | headwords (`|1|`); phrasal verbs (`|2|`); phrases (`|3|`); idioms (`|4|`); definitions (`|5|`); examples (`|6|`) |
| Frequency | Essential (`|7|`); Improver (`|8|`); Advanced (`|9|`) |
| Part of speech | adjectives (`|10|`); adverbs (`|11|`); conjunctions (`|12|`); determiners (`|13|`); exclamations (`|14|`); all nouns (`|15|`); plural nouns (`|16|`); predeterminers (`|17|`); prefixes (`|18|`); prepositions (`|19|`); pronouns (`|20|`); short forms (`|21|`); suffixes (`|22|`); all verbs (`|23|`); auxiliary verbs (`|24|`); modal verbs (`|25|`); phrasal verbs (`|26|`) |
| Grammar | C-countable nouns (`|27|`); U-uncountable nouns (`|28|`); S-singular nouns (`|29|`); I-intransitive verbs (`|30|`); T-transitive verbs (`|31|`); L-linking verbs (`|32|`); M-phrasal verbs with movable adv (`|33|`); R-reflexive verbs (`|34|`); + adverb or preposition (`|35|`); + to infinitive (`|36|`); + infinitive without to (`|37|`); + ing form of verb (`|38|`); + question word (`|39|`); + speech (`|40|`); + that (`|41|`); + two objects (`|42|`); + object + noun/adj (`|43|`); + object + to infinitive (`|44|`); + object + infinitive without to (`|45|`); + object + ing form of verb (`|46|`); + singular or plural verb (`|47|`); after noun (`|48|`); after verb only (`|49|`); not continuous (`|50|`); usually passive (`|51|`); usually plural (`|52|`); usually singular (`|53|`) |
| Usage | abbreviation (`|54|`); approving (`|55|`); child's word (`|56|`); disapproving (`|57|`); figurative (`|58|`); formal (`|59|`); humorous (`|60|`); informal (`|61|`); Internet (`|62|`); legal (`|63|`); literary (`|64|`); not standard (`|65|`); offensive (`|66|`); old-fashioned (`|67|`); old use (historical) (`|68|`); polite (`|69|`); saying (`|70|`); slang (`|71|`); specialized (`|72|`); trademark (`|73|`); written abbreviation (`|74|`) |
| Region | British English only (`|75|`); American English only (`|76|`); other regions (`|77|`) |
| Topic | Biology (`|78|`); Chemistry (`|79|`); Clothing (`|80|`); Colours (`|81|`); Communications technology (`|82|`); Computer technology (`|83|`); Crime & law (`|84|`); Education (`|85|`); Environmental issues (`|86|`); Feelings (`|87|`); Finance & business (`|88|`); Food & drink (`|89|`); Measures & quantities (`|90|`); Medicine (`|91|`); Music (`|92|`); Physics (`|93|`); Plants & animals (`|94|`); Politics & government (`|95|`); Religion (`|96|`); Sports & games (`|97|`); Travel & transport (`|98|`); Weather & climate (`|99|`) |

As in the original `doAdvSearch`, the optional words and each chosen value's
token are joined into one query and searched in the advanced-search index:
every term must match the same record, punctuation is removed, and repeated
records with the same sense and display text are listed once. With only filters
chosen, the search returns every record carrying all of their tokens. Pressing
Find with nothing chosen does nothing. Clear sets every filter back to "any",
empties the words and removes the results. The status line shows the count
("0 matches", "1 match", "N matches"). Results open in the full view, as in the
original; untick **Expanded results** for the list. Activating a result opens
the entry at that sense in the main window.

`tests/test_catalogs_discovery.py` checks that the form offers exactly these
filters and values in order, and compares filter-only, multi-filter and
words-plus-filter searches with the posting intersections computed directly
from the index, plus zero results, a malformed query, the empty form and Clear.

## Picture dictionary

The original Pictures popup listed the 677 pictures of `pict.skn/toc.skn` and
showed the selected picture's HTML page, whose image map areas looked up the
pictured word (`areaClick`) in a "Picture Look Up" popup. Entry thumbnails and
picture links (`openPictureDictionary(row, area)`) opened the popup at a
table-of-contents row with one area outlined.

**Tools → Picture dictionary**, or a picture link in an entry, opens the native
picture window:

- The left list has every picture title with an icon: the picture's thumbnail
  (476 pictures have one) or a scaled copy of the picture itself. The filter box
  narrows the list. The window selects the picture it opened on.
- The picture keeps its source image map. An entry link's area is outlined.
  Clicking an area, the picture itself, or one of the "Words in this picture"
  links under the image (the keyboard route) opens the "Picture Look Up" window
  beside the picture, as the original did: that meaning's record from
  `as.skn` (headword, pronunciation, definition, picture and SMART links). One
  window is reused for later clicks. **Show in main dictionary** opens the entry
  at that sense in the main window and brings it forward. Until then the main
  window does not change; it is often hidden behind the picture window.
- Back and Forward move between pictures viewed in the window.

The source names five areas with no target; they stay inert. 51 area IDs used
by entry links do not exist in their pictures (see
[entry rendering](entry-rendering.md)); those pictures open without an outline,
as in the original.

`tests/test_pictures.py` opens all 677 pictures and checks that every image,
icon and the 1,904 hotspot targets resolve, with each sense belonging to the
named entry, and that entry thumbnails resolve. The GUI test opens "foot" at the
Achilles tendon area, checks the outline, activates the area and a word link,
filters and switches pictures, and goes back.

Not yet ported: printing a picture (task 9.5) and its help button (task 10.1).
