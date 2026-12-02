# KDE HIG conformance

Implementation review: 2026-11-15, Qt Quick/Kirigami rewrite. Reviewed rows
describe a source review against the linked guidelines. Manual Plasma,
Hyprland and Orca reviews were not done: the user aborted task 11.4 and
closed task 5.7 without its Orca walkthrough on 2026-11-25. Add a reviewed row whenever a page, window or dialog changes;
a missing or unreviewed row blocks release review.

Applicable guidelines:

- [Layout and navigation](https://develop.kde.org/hig/layout_and_nav/): group related controls, use Kirigami units and adapt navigation to window width.
- [Communicating status changes](https://develop.kde.org/hig/status_changes/): show actionable errors and progress without interrupting the current task.
- [Text and labels](https://develop.kde.org/hig/text_and_labels/): concise translated wording, named icon buttons and standard text controls.
- [Accessibility and inclusiveness](https://develop.kde.org/hig/accessibility/): keyboard access, meaningful names, scalable text and theme integration.

| Window, page or dialog | Reviewed implementation | Verification and outstanding checks |
| --- | --- | --- |
| Main window and menus | Search leads the workflow; dimensions use grid units; grouped menu commands, standard icons and shortcuts | `tst_mainwindow`: menu inventory, shortcuts, wide/narrow layouts, named menu button; AT-SPI walkthrough (`acceptance.md`); manual desktop review pending |
| Words/Results | SearchField, named lists, common delegate height per text size; suggestion buttons and inline query errors | `tst_mainwindow`: typing, homographs, Enter, errors and F6 |
| Entry | Theme fonts/colors, scalable text, focus/context outlines, selection and keyboard links; accessible document and hyperlinks | `tst_entrycontroller`, `tst_entryview`; AT-SPI walkthrough: named document, text, 321 named links, F6 and Tab order; Orca and manual contrast review pending |
| Startup | PlaceholderMessage with folder action, index progress, Cancel and Resume; errors inline | `tst_startup`: no modal error dialogs |
| Personal-data status | Inline footer reports unavailable or newer personal storage while search stays available | `tst_personalfailure`: keyboard lookup with an incompatible personal database; no modal dialog |
| My Lists | Kirigami page, named list selector and entries, grouped page/menu actions, inline name editing, theme fonts and scalable rows | `tst_lists`: create/rename/add/remove/open, restart persistence and failed-write rollback |
| Delete List confirmation | PromptDialog names the list and consequences; explicit Delete List and Cancel actions | `tst_lists`: cancellation preserves data; confirmed deletion removes memberships |
| List print preview | Native preview, prepared document, selected/full list scopes with source attribution | `tst_lists`: PDF text and cancellation without changing personal data or navigation |
| Notes editor and All Notes | Kirigami page, labeled plain-text fields, keyboard-accessible note list and entry links; saved-note message in the entry header | `tst_notes`: navigation, restart persistence, meanings, editing and failed-save recovery |
| Delete All Notes confirmation | PromptDialog explains dictionary scope and preserves lists; explicit destructive action and Cancel | `tst_notes`: cancellation and confirmed deletion |
| Session restoration | Window dimensions bounded to the available screen, Wayland compositor positioning, current user lookup takes precedence | `tst_sessionstate`: fresh-process geometry/query/history and index rebuild; `tst_lists`: selected list |
| Configuration window | Addons navigation, immediate settings and non-modal window to keep lookup available | `tst_preferences`: modules, form bindings, modality and persistence |
| Appearance and Text | FormCard grouping, labeled size/scheme choices and menu switch | `tst_preferences`: form changes, external preference updates and live light/dark entry changes; manual desktop review pending |
| Audio settings | Labeled autoplay choice with Off/UK/US values | `tst_preferences`: page and persistence; `tst_audio`: autoplay for each value |
| Entry audio messages | Missing recordings and output failures as a closable warning InlineMessage in the entry header; reading continues | `tst_audio`: missing recording without a dialog |
| Practise Pronunciation | Layer page with the word as heading, FormLayout rows for dictionary and voice controls, standard media icons with text, microphone named in place, failures and retry advice as InlineMessages, initial focus on Record | `tst_practice`: controls, toggle, time limit, close cleanup, no/connected microphone, denied access, missing reference, no modal dialogs; `tst_practiceaudio` on virtual PipeWire devices; manual listening and Orca review pending |
| Entry Content settings | Related switches, separators and explanatory supplement text | `tst_preferences`: live updates and current settings after navigation |
| Dictionaries settings | One FormCard per dictionary: current path in secondary text with its reachability, chooser actions (folder; disc image or OED2.DAT; mounted disc), Remove when both are configured; an unusable choice explained in an InlineMessage under its card, previous configuration kept | `tst_preferences`: page, invalid OED2 and CALD3 choices explained in place without dialogs; reviewed 2026-11-29 against the FormCard guidelines; manual desktop review pending |
| Switch dictionary command | One action in the Dictionary menu (hamburger and menu bar) named after its target ("Switch to OED2"), Ctrl+Shift+D, disabled until both dictionaries are configured; the window title and search placeholder name the active dictionary; CALD3-only commands are hidden rather than disabled while OED2 is active | `tst_dictionaryswitch`: switch and return, pages closing, hidden commands; reviewed 2026-11-29; manual desktop and Orca review pending |
| Search scope (OED2) | Labelled ComboBox "Headwords / Full text" under the search field, shown only for OED2; full-text matches highlighted in the entry | `tst_dictionaryswitch`: scope visibility, highlights, session; reviewed 2026-11-29; manual desktop review pending |
| Search Index settings | Explanation, Rebuild, progress and Cancel; lookup stays available | `tst_preferences`, `tst_lookupthread`: rebuild and cancellation |
| About CALD3 | Addons AboutPage from KAboutData, version and source acknowledgment; with OED2 configured, an extra card acknowledging the Oxford English Dictionary, Second Edition, with the disc's version | `tst_preferences`: About module and Cambridge acknowledgment; `tst_dictionaryswitch`: OED2 acknowledgment |
| SMART Thesaurus | Layer page; SplitView that stacks vertically when narrow; SearchField filter; hierarchy list with expand arrows, Right/Left/Space keys and named rows; Related Categories list; heading, muted match count and Information InlineMessage for reconstructed pages; LoadingPlaceholder while reading and PlaceholderMessage before a choice; Expanded Results as a checkable page action | `tst_thesauruspage` (screenshots with `CALD_SCREENSHOT_DIR`): root, filter, related, results, entry context, reconstructed page, reopening; manual desktop and Orca review pending |
| Advanced Search | Layer page; FormLayout with an optional Words field and one labelled ComboBox per source filter; Find, Clear and Expanded Results as page actions; hint and query errors as InlineMessages; PlaceholderMessage before a search | `tst_advancedsearch`: form, searches, Clear, empty Find, malformed query, no modal dialogs; manual review pending |
| Discovery results | Shared compact list (fixed-height rows, Enter opens) and full meanings in the native entry view with heading links and Show more | `tst_thesauruspage`, `tst_advancedsearch` |
| Picture Dictionary | Layer page; filterable list with thumbnails; picture scaled to fit; parts reachable with Tab, labelled while focused and exposed as buttons; Picture Look Up pane with Show in Dictionary; Back and Forward as icon actions | `tst_picturepage`: keyboard and mouse look-up, Show in Dictionary, entry picture links, history; manual desktop and Orca review pending |
| Help web view | Created on first use, destroyed when hidden; off-the-record profile, local resources only; named topic view and Back/Forward page actions | `tst_helppage`: no browser process during dictionary lookup, off-the-record storage, blocked file/data/HTTP/HTTPS/WS/WSS requests and completed navigations; manual desktop and Orca review pending |
| Help contents and Linux topics | Named SearchField matches every word in titles and body text; parent books remain visible; list and topic view stack in narrow windows; missing topics are reported inline; external addresses open in the desktop browser only after a link click | `tst_helppage`: all 69 topics, body-text search/clear, local links and images, anchor activation, explicit external-browser dispatch and Back/Forward; manual desktop and Orca review pending |
| Study Pages | Layer page; grouped, named topic list; SplitView stacks vertically in narrow windows; page number, navigation, bounded zoom and Fit Width actions; PDF errors inline, temporary document released on close | `tst_studypage`: all 32 topics, page/zoom controls, PDF output and page count, source link inventory, entry-to-topic navigation and close/reopen cleanup; manual desktop and Orca review pending |
| Exercises | Layer page with source groups and named keyboard-selectable catalog; relevant Check/Show/Clear/More/Show Me/Print/Help actions shared with the main menu; named answer count supplements the colored score bar; press-and-hold Show Me button; unsupported content and failures inline; Help preserves the exercise, closing releases the browser | `tst_exercisepage`: 123 catalog items, all 262 reachable pages, five interaction families, feedback, Show Me, More, Help, lookup and closure; manual desktop and Orca review pending |
| Exercise print preview | Non-modal native preview; Chromium prepares the PDF asynchronously, preview rendering runs on the thread pool; print-only title and source attribution preserve the exercise state | `tst_exercisepage`: text and picture PDFs, readable prompt/word-list contents and cancellation without navigation changes; manual desktop review pending |
| Folder chooser | Qt platform folder dialog with an action-specific title | Platform accessibility; manual portal review pending |
| Entry context and History menus | Qt Quick text actions and checked current history item | `tst_entrycontroller`, `tst_mainwindow`; manual keyboard menu review pending |
| QUICKfind and SUPERwrite | Separate compact windows with named search/results/entry controls, vertical split, Main Dictionary action and Escape; shared preferences, mode-specific Help and independent geometry | `tst_desktop`: mode transitions, queries/entries, geometry, explicit clipboard use and no automatic capture; manual desktop and Orca review pending |
| Desktop Lookup setting | Opt-in portal switch, assigned-key/status text and explicit Retry after failure; fallback launcher command remains visible | `tst_shortcutportal`: private-bus granted, denied, missing and closed sessions, activation filtering and cleanup; manual portal review pending |
| Native copy/print and previews | Content snapshots preserve selection, paragraph emphasis, result colors and source attribution; nonmodal native preview; errors inline; study preparation runs off the interface thread | `tst_output`, `tst_lists`, `tst_studypage`, `tst_exercisepage`: PDF scopes and cancellation without reading/personal-data changes; manual desktop review pending |

## Intentional deviations

The active specification requires all commands, including Quit, in the
hamburger menu while the menu bar is hidden. Submenus keep its first level
short. This differs from the HIG advice to prefer a menu bar for a large
command inventory and omit Quit from a hamburger menu. The optional menu bar
and standard Quit shortcut remain available.

F6 preserves the specified CALD focus workflow. Standard Find, Tab and list
navigation also remain available; users can reach search without F6.

The custom entry document item meets the rendering budget for large entries.
Its text and hyperlink interfaces require a manual Orca check before release.
