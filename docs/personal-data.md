# Personal lists, notes and history

The Qt Quick application stores personal data separately from the original
CALD3 and OED2 sources and their disposable search indexes. Lists, notes and
history items record the dictionary they were saved from (by its content hash)
and its source entry and meaning ids. Deleting or rebuilding a search index
preserves them.

## File locations

| File | Linux default | XDG override |
| --- | --- | --- |
| Personal database | `~/.local/share/cald3/personal.sqlite` | `$XDG_DATA_HOME/cald3/personal.sqlite` |
| Display, audio and dictionary settings | `~/.config/cald3rc` | `$XDG_CONFIG_HOME/cald3rc` |
| Window and per-dictionary session state | `~/.local/state/cald3staterc` | `$XDG_STATE_HOME/cald3staterc` |

The database uses `QStandardPaths::AppDataLocation`; the configuration and
state files use KConfig's standard locations. `tst_sessionstate` checks all
three paths in a running application with private XDG directories. The old
Python prototype's `user.sqlite` is not read.

## My Lists

Open **Personal → My Lists** (Ctrl+Shift+M). The page toolbar and
**Personal → List Actions** offer New List, Rename, Delete, Add Current Entry,
Remove and Open. Enter or a double-click opens a selected saved meaning.
Name edits stay in the page; deletion requires confirmation and removes the
list and its memberships while preserving notes and dictionary content.

A list holds entries of both dictionaries; each row shows its dictionary's
name ("set n.¹ · OED2"). Opening an item of the inactive dictionary switches
to it; when that dictionary is not configured or cannot be reached, an inline
message names it and points to Settings → Dictionaries, and the item is kept.

Names are trimmed, contain 1–100 characters, and are unique under Unicode
normalization and case folding. Saving the same meaning twice adds no duplicate;
different meanings of one headword remain distinct. The selected list is
remembered across restarts.

Copy and Print offer the selected saved entry or the whole list, including
source attribution. Print opens a native preview. Closing the preview leaves
the list and navigation unchanged. Ctrl+F returns to dictionary search.

## Notes

**Personal → Note for This Entry** (Ctrl+Shift+N) opens a plain-text editor with
an optional title. Source note buttons open their associated meaning. Choose
**Save Note** to commit the draft. Saving an empty title and body removes the
annotation. An entry header message indicates saved notes and offers
**View Notes**.

**All Notes** lists the saved annotations of both dictionaries, each with its
dictionary's name; the same entry id has a separate note in each. Enter or a double-click edits the
selected note. **Open Note Entry** returns to its dictionary entry and meaning.
**Delete Note** removes the current annotation. **Delete All Notes…** requires
confirmation and preserves vocabulary lists. Save failures restore committed
model data, keep the attempted draft editable and report the error inline.

## History, settings and window state

Back, Forward and History restore the entry, its search query and reading
position. The history is one sequence for both dictionaries: going back to a
page of the other dictionary switches to it, and with both configured each
page names its dictionary. It retains the last 20 pages, including
supplementary word-building and verb-ending pages. Startup restores the last query and
history position. A lookup started during launch takes precedence over
restored history.

Each page keeps the source it was opened from. Choosing another CALD3 folder
or OED2 disc, or removing one, keeps the whole history, saved rows included;
a page of a source that is no longer configured reports that instead of
opening. Back or Forward to a page whose dictionary cannot be reached reports
it and leaves the history position and the page shown as they are. When the
saved current page belongs to a dictionary that is not open at launch, the
history is kept and nothing is shown or reported.

Window size and maximized state are saved in `cald3staterc`, with the history
position and the selected list (group `Session`), and for each dictionary its
last query, entry, meaning and reading position (group `Corpus-<content
hash>`), shown again when the user switches to it. The history entries
are in `personal.sqlite`. On platforms that allow application positioning,
the saved position is restored within the available screen; Wayland leaves
positioning to the compositor.

**Configure CALD3…** saves display and audio choices immediately in `cald3rc`.
Text size and visibility choices apply when opening entries from search,
history, lists and supplements. The Audio setting selects Off, UK or US;
playback is still tracked by OpenSpec task 7.1. See [interface.md](interface.md)
for the settings pages and keyboard controls.

## Durability and verification

One personal-data thread owns the SQLite connection. Edits run in ordered
transactions with WAL, foreign keys and `synchronous=NORMAL`. Queued writes
are drained before shutdown. Copy the database while the application is closed,
so the copy includes committed WAL data.

The schema version is 2 (`PRAGMA user_version`):

| Table | Schema 2 |
| --- | --- |
| `corpus` | id, content hash (`identity`), `kind` (`cald3` or `oed2`) and `label` ("CALD3", "OED2") |
| `list` | id, name and its unique folded key, creation time: shared by the dictionaries |
| `list_item` | list, corpus, entry id, meaning id and position |
| `note` | corpus, entry id, meaning id, title, body and modification time |
| `history` | position (one sequence), corpus, entry id, meaning id, query and reading position |

Schema 2 is the only format. The application creates it in a new or empty
database and opens a schema 2 database. It does not convert data written in
any other format: a schema 1 database (written by releases before OED2), an
unversioned database with tables of its own, or a newer format is refused and
the file is left untouched. The main window then explains the storage failure
inline, and lookup remains available. To start with empty personal data, close
the application and move the file away.

| Test | Evidence |
| --- | --- |
| `tst_personaldata` | Worker ownership, schema/pragmas, schema 2 in an empty database, transaction rollback, shutdown drain, interrupted writes, schema 1, unversioned and newer databases refused and left byte-identical, and mixed lists and notes |
| `tst_personalfailure` | Keyboard lookup stays usable with an incompatible database; original database unchanged |
| `tst_lists` | List lifecycle, restart and selected list, meanings, settings, copy/PDF scopes, deletion and failed writes |
| `tst_notes` | Navigation/restart, titles and literal text, source meanings, indicators, failed saves and bulk deletion |
| `tst_sessionstate` | Fresh-process history/query/geometry restoration, index deletion/rebuild, early user lookup and runtime file locations |
