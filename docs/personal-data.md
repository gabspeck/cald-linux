# Personal lists, notes and history

The Qt Quick application stores personal data separately from the original
CALD3 installation and its disposable search index. Lists, notes and history
are associated with the dictionary content hash and source entry/meaning IDs.
Deleting or rebuilding the search index preserves them.

## File locations

| File | Linux default | XDG override |
| --- | --- | --- |
| Personal database | `~/.local/share/cald3/personal.sqlite` | `$XDG_DATA_HOME/cald3/personal.sqlite` |
| Display, audio and dictionary settings | `~/.config/cald3rc` | `$XDG_CONFIG_HOME/cald3rc` |
| Window and corpus session state | `~/.local/state/cald3staterc` | `$XDG_STATE_HOME/cald3staterc` |

The database uses `QStandardPaths::AppDataLocation`; the configuration and
state files use KConfig's standard locations. `tst_sessionstate` checks all
three paths in a running application with private XDG directories. The old
Python prototype's `user.sqlite` is not read or migrated.

## My Lists

Open **Personal → My Lists** (Ctrl+Shift+M). The page toolbar and
**Personal → List Actions** offer New List, Rename, Delete, Add Current Entry,
Remove and Open. Enter or a double-click opens a selected saved meaning.
Name edits stay in the page; deletion requires confirmation and removes the
list and its memberships while preserving notes and dictionary content.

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

**All Notes** lists saved annotations. Enter or a double-click edits the
selected note. **Open Note Entry** returns to its dictionary entry and meaning.
**Delete Note** removes the current annotation. **Delete All Notes…** requires
confirmation and preserves vocabulary lists. Save failures restore committed
model data, keep the attempted draft editable and report the error inline.

## History, settings and window state

Back, Forward and History restore the entry, its search query and reading
position. The history retains the last 20 pages, including supplementary
word-building and verb-ending pages. Startup restores the last query and
history position. A lookup started during launch takes precedence over
restored history.

Window size and maximized state are saved in `cald3staterc`, along with
per-corpus query, history position and selected-list state. The history entries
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
or use SQLite's backup facilities, to include committed WAL data.

The schema version is 1 (`PRAGMA user_version`). Before each migration,
`VACUUM INTO` creates a self-contained snapshot beside the database, named
`personal.sqlite.before-v<version>-<UTC timestamp>-<unique id>.sqlite`.
This includes initialization from an empty format. A failed backup prevents
migration. Unknown unversioned schemas and newer formats are refused without
conversion. The main window explains storage failures inline while lookup
remains available.

| Test | Evidence |
| --- | --- |
| `tst_personaldata` | Worker ownership, schema/pragmas, backups, rollback, shutdown drain, interrupted writes and newer formats |
| `tst_personalfailure` | Keyboard lookup stays usable with an incompatible database; original database unchanged |
| `tst_lists` | List lifecycle, restart and selected list, meanings, settings, copy/PDF scopes, deletion and failed writes |
| `tst_notes` | Navigation/restart, titles and literal text, source meanings, indicators, failed saves and bulk deletion |
| `tst_sessionstate` | Fresh-process history/query/geometry restoration, index deletion/rebuild, early user lookup and runtime file locations |
