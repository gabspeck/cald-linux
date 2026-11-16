# Desktop integration

## Compact windows

**View → QUICKfind** and **View → SUPERwrite** open separate compact windows.
They share the corpus, search worker, preferences, audio player and personal
library with the main dictionary. Words/Results and the entry are stacked
vertically. Switching windows preserves the query, selected entry, history
and reading position. **Main Dictionary**, Escape, or closing a compact
window returns to the main dictionary at its previous size and position.
Each compact window saves its own size and position in `cald3staterc`.

Compact windows request the window manager's stay-on-top flag. Placement and
activation remain subject to the compositor's rules. QUICKfind follows the
source's compact entry rules: pronunciation, SMART, pictures and supplements
are hidden. SUPERwrite keeps writing references such as collocations, learner
errors, usage notes, examples, word building and verb endings. Its More menu
also provides Study Pages and mode-specific Help.

`tst_desktop` drives both windows against the full corpus, checks query and
entry preservation, independent geometry, return to the main dictionary,
stay-on-top requests, explicit clipboard lookup and second-process forwarding.
Manual Plasma/non-Plasma and Orca reviews remain open.

## Launcher commands and D-Bus

| Command | Action |
| --- | --- |
| `cald --lookup WORD` | Look up a word or quoted phrase in the active window |
| `cald --clipboard` | Read the clipboard once and look it up |
| `cald --quickfind` | Open QUICKfind |
| `cald --clipboard --quickfind` | Look up the clipboard in QUICKfind |
| `cald --corpus DIR` | Select a corpus when starting the application |

`KDBusService` owns the single-instance service `io.gabriels.cald3`. A second
invocation forwards its arguments to the running process and exits. Queries
received during index preparation wait until lookup is ready; newer pending
requests supersede older ones. Lookup accepts a word or phrase of at most
256 characters, with whitespace collapsed. Empty or oversized clipboard text
is explained in the window. `--lookup` and `--clipboard` are mutually exclusive.
`--corpus` is a startup option; it does not switch a running instance's corpus.

The desktop file is D-Bus activatable. Its QUICKfind and Look Up Clipboard
actions also work through `org.freedesktop.Application.ActivateAction` at
`/io/gabriels/cald3`. The desktop file, icon, metainfo component and service
name derive from the single CMake `CALD3_APP_ID` setting.

## Global shortcut

In **Settings → Dictionary Folder → Desktop Lookup**, enable **Global shortcut
for clipboard lookup**. The asynchronous QtDBus client registers
`lookup-clipboard`, suggests Ctrl+Alt+L, and displays the desktop's assigned key.
The desktop may ask for consent or require its own shortcut configuration.
Install the desktop entry before enabling registration. The application
identifies itself to the host portal registry with its desktop ID.

Registration follows the [XDG GlobalShortcuts interface](https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.GlobalShortcuts.html)
and subscribes to each request's Response before sending the method call.
Only activation signals for this application's session and shortcut trigger
a lookup. Disabling the option closes the portal session. Declined, missing,
closed or timed-out sessions display the fallback command; failures are retried
only when requested. **Retry Shortcut Registration** starts a fresh attempt.
`tst_shortcutportal` uses a private D-Bus daemon without service autoactivation
to check granted, denied, missing and closed sessions, real `a(sa{sv})`
marshalling, immediate replies, activation filtering and cleanup.

If the portal is unavailable or denied, bind `cald --clipboard --quickfind`
to a key in your desktop's keyboard settings. Clipboard lookup and both
compact windows remain usable. No code monitors text selections, the primary
selection, pointer locations or clipboard changes. Text is read only after
an explicit command, button or shortcut activation.

## Copy and print

The Dictionary menu copies and previews selected text, the entry, or search
results; Ctrl+P previews the entry. Compact windows expose these scopes in
More. SMART and Advanced Search provide Copy/Print Selection and Copy/Print
Results below their results; expanded results keep their visible meanings.
Picture Dictionary has Print Picture. Lists, study PDFs and exercises provide
their own print actions.

Native snapshots keep paragraphs, emphasis and result colors. Entry and result
copies include plain text and HTML with source attribution. A selection's plain
text stays exactly the selected words; its HTML and print output include
attribution. Pictures keep the illustration. Study and exercise output includes
the source title and Cambridge attribution. Every print action opens a nonmodal
preview. Cancelling preserves selection, query/history, study topic, exercise
answers and personal lists/notes.

`tst_output` checks native selection/entry/result/SMART/advanced/picture PDFs,
rich clipboard content and cancellation. `tst_lists`, `tst_studypage` and
`tst_exercisepage` cover their own PDF scopes and cancellation.

## Installation

Build inside `nix develop`, then install to a prefix on your application path:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_INSTALL_PREFIX="$HOME/.local"
cmake --build build
cmake --install build
```

Installation includes the small QtCore `cald` launcher, `cald-tool`, and the
`cald-gui` helper under `libexec`. Second invocations use `KDBusService`
before any GUI initialization; first launch replaces the launcher process
with the GUI helper. The desktop file is installed under
`share/applications`, its scalable icon under `share/icons/hicolor`, AppStream
metadata under `share/metainfo`, and the D-Bus activation service under
`share/dbus-1/services`. Add the prefix's `bin` directory to PATH and its
`share` directory to XDG_DATA_DIRS if your session does not include them.
The application contains no Cambridge data; supply your own CALD3 directory.

After selecting the corpus and building its search index, check the installed
tools with:

```sh
cald-tool --corpus /path/to/CALD3 smoke-test
```

The command opens the current cached index, searches for `dictionary`, reads
an entry's XML and returns a JSON report with `ok: true` on success. Use
`--index /path/to/index.cidx` to select a specific existing index.

CTest installs to `build/test-install` and checks the installed launcher,
single-instance forwarding, D-Bus name `io.gabriels.cald3`, smoke test, desktop
entry and AppStream metadata. Run these installation checks alone with:

```sh
ctest --test-dir build --output-on-failure \
  -R '^(tst_installed|desktopfiletest|appstreamtest)$'
```

The project homepage warning is deferred by user decision (2026-11-16).
AppStream validation uses `--override=url-homepage-missing=info` so that
diagnostic remains visible without failing the check. Other warnings and
errors still fail validation. A real project homepage remains follow-up work.
