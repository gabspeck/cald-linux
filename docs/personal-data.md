# Personal lists, notes, and history

Use **My lists** in the native toolbar to create, rename, and delete vocabulary
lists. Open a dictionary entry and choose **Add current entry** in the list
dialog to save it. Select a saved entry and press Enter to open it, or choose
**Remove entry** to remove its membership. Deleting a list removes its memberships
without affecting dictionary content or notes. Names are trimmed, nonempty,
limited to 100 characters, and unique without regard to case. **Full entries**
shows the list's entries in full, one after another (at most 200, as in the
original), instead of their names; double-clicking a word there looks it up in
the main window, and entry links open there too.

Choose **Note** in the toolbar or an entry's note action to write a plain-text
annotation with an editable title. Lists and notes retain the selected meaning,
so two meanings of the same headword can be saved separately. Save, delete that
note, or use **Delete all notes…**. Bulk deletion
always asks for confirmation; cancelling leaves the notes untouched. The **All
notes** tab of the same window lists every note with its entry, like the
original's List section; activating one opens that entry at the noted meaning.

Personal data is kept in the XDG application-data directory's `user.sqlite`,
separate from the search cache. Data is scoped to the original corpus fingerprint
and entry IDs, with committed transactions for edits. Closing and reopening the
application preserves notes, lists, the last query, and navigation history.
Deleting/rebuilding the search index does not delete personal data.

The database records its format version. A newer format is never downgraded.
The current format retains sense IDs and note titles; version 1 and 2 native
databases are upgraded transactionally after creating a SQLite backup. Older
entry-only records keep their entry association, and no old text is discarded.
An unrecognized schema is backed up and reported without guessed conversion.
Backups sit beside the database with a `.backup` suffix.

## Preferences and restored state

**Tools → Preferences** holds the original Options popup's settings. Defaults
match the original's `initPref`: Medium text, sound off, and every display
option on.

| Original preference | Native setting | Applies to |
| --- | --- | --- |
| `skpref.fontsize` (Small/Medium/Large) | `text_size` | Entry view, content windows, word and result lists; also Ctrl+= / Ctrl+- / Ctrl+0 |
| `skpref.playlang` (UK/US/off) | `autoplay` | Every entry opened from search, lists, history or links |
| `skpref.phonetic`, `usspeak`, `ukspeak`, `micro`, `grammar`, `irregular`, `SMART`, `other` | `display_*` | Entry view and content windows |
| `skpref.lastSearch` | `last_query` | Search box at startup |
| `skpref.lastIdSelected` | (derived) | Word list is positioned at the last query at startup |
| `skpref.lastRsIdSelected` | `history`, `history_position` | The restored entry is reopened and selected in the re-run result list |
| `skpref.topicIndex` | `selected_list` | My lists reopens the list chosen last |
| `skpref.lookupposx/y` | none | Position of the original lookup popup. Native lookups open in the main window, and QUICKfind/SUPERwrite keep their own geometry instead |

Appearance (System/Light/Dark) is a native addition.

`tests/test_gui_integration.py::test_preferences_history_and_lists_survive_restart`
changes every option, restarts the window, and checks the restored query,
history, list choice, autoplay variant and text size. It checks that each display
option hides its elements in entries opened from history, lists and search, and
that a content window opens at the chosen text size.

## Original profile import

Choose **Tools → Import original profile** and select the original application's
Mozilla profile directory: the folder that holds `prefs.js` and some of the
`MyTopic/`, `annotation/` and `panier/` folders. The distribution does not record
where the Windows installation put its profile, so look for that combination of
files. Review the preview before choosing **Import supported data**. It lists
recognized lists and notes, and every unsupported or unresolved record with its
file and line. Importing never writes to the profile and keeps existing native
notes and preferences. Importing the same files again adds nothing; the dialog
says so.

| Original data | Original code | File format | Native result |
| --- | --- | --- | --- |
| Vocabulary lists | `topic.js`, `skBasketCollection("MyTopic")` | `MyTopic/_basket_index_.txt`: `name TAB b64(list id)` per list; `MyTopic/<id>.txt`: `sense id TAB b64(node name)` per entry | Lists and their saved meanings |
| Reading history | `skHistory` binding, `skBasketManager` | `panier/*.txt` titled `skHistory`: `idx|sense id TAB b64(label)` | History items (the label becomes the query) |
| Notes | `skAnnotation.js` | `annotation/*.txt`: title line, then `'idx|sense id' TAB b64(title) TAB b64(text) TAB b64(tree path) TAB` | Notes with title, on the same sense |
| Settings | `application.js` `initPref` | `prefs.js` `user_pref("skpref.…", …)` | Text size, autoplay, last query, display options |

`b64` is the original's `btoa(encodeURIComponent(…))`. Entries are matched by
their source sense ID, so list items and notes keep the meaning they were saved
on.

Limitations: list files that `_basket_index_.txt` does not name are ignored, as
the original ignores them, and are reported. `panier/` baskets other than
`skHistory` are reported as unsupported. History has no scroll positions in the
original, so imported items open at their sense. Sense IDs missing from the
selected dictionary and settings other than the ones above are reported and
skipped. The `history.skn` collection in the dictionary data is a static label
lookup, not a user's history. A failed import rolls back all of that attempt's
changes.

`tests/test_legacy.py` builds a profile with the original writers' formats and
checks the preview, sense associations, malformed and unsupported records,
repeated imports, rollback, symlink escapes, and that profile files are
unchanged.
