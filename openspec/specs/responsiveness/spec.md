# responsiveness Specification

## Purpose

Make dictionary use feel instant: bound the time between a user action and its visible result, keep the interface responsive during long work, and enforce these limits with repeatable measurements on the full corpus.

## Requirements

### Requirement: Measurement conditions
Latency budgets SHALL apply to the complete supplied corpus with a current index on reference-tier hardware: x86-64, 4 cores and 8 threads of Intel Core i5-8250U class, 8 GB RAM, SATA SSD, integrated graphics, 1920×1080 at 60 Hz. Time is measured from the input event to the first frame showing the complete result. Budgets are 95th-percentile values over the benchmark set unless stated otherwise.

#### Scenario: Budget measured against a reduced corpus
- **WHEN** a measurement uses a partial corpus, a missing or stale index, or hardware or an emulation profile other than the stated tier
- **THEN** the benchmark labels the result as not comparable and does not count it as passing a budget

### Requirement: Minimum supported hardware
On minimum-tier hardware, 64-bit x86-64 with 2 cores and 4 threads of 2nd-generation Intel Core i5 class, 4 GB RAM, and SSD or eMMC storage, every feature SHALL work, each latency budget SHALL be met at no more than twice its reference-tier value, and no interface-thread task MAY exceed 100 ms.

#### Scenario: Lookup on minimum-tier hardware
- **WHEN** the user submits `get` on minimum-tier hardware
- **THEN** the result list and the entry at its matching sense are visible within 200 ms

### Requirement: Instant incremental browsing
Each keystroke in a search field SHALL appear in the field and position the alphabetical word list on the matching headword within 50 ms, without dropping or reordering typed characters.

#### Scenario: Fast typing
- **WHEN** the user types a ten-letter word at 15 characters per second
- **THEN** every character appears in order and the word list shows the headword for the current text within 50 ms of each keystroke

### Requirement: Instant lookup
Submitting a word, inflection or quoted-phrase query SHALL show the result list and the first matching entry, scrolled to its matching sense, within 100 ms. This applies to the entries with the most content in the corpus as well as to typical ones.

#### Scenario: Common word with a long entry
- **WHEN** the user submits `get`, `set` or `run`
- **THEN** the result list and the first entry, at its matching sense, are visible within 100 ms

#### Scenario: Chosen headword
- **WHEN** the user activates a headword in the alphabetical list
- **THEN** its entry is visible within 100 ms

### Requirement: Bounded expensive queries
Wildcard and multi-alternative queries SHALL show their first results within 150 ms and their complete result list within 500 ms. A newer query or navigation MUST cancel an older one, and an older result MUST NOT replace a newer one.

#### Scenario: Broad wildcard
- **WHEN** the user submits `*ing` and then, before it completes, submits `look`
- **THEN** the results for `look` are shown and no results for `*ing` replace them

### Requirement: Instant navigation
Following an entry, sense or SMART link, going back or forward, choosing a history item, and opening a list entry SHALL show the destination at its target position, including a restored reading position, within 100 ms.

#### Scenario: Back after nested lookups
- **WHEN** the user double-clicks a word in an entry, then goes back
- **THEN** the earlier entry is shown at the earlier reading position within 100 ms

### Requirement: Prompt audio
Activating a pronunciation, and autoplay after an entry opens, SHALL start audible playback within 150 ms, and a new playback MUST stop the previous one first.

#### Scenario: Repeated pronunciation clicks
- **WHEN** the user activates the UK and then the US pronunciation in quick succession
- **THEN** UK playback stops and US playback starts within 150 ms of the second activation

### Requirement: Fast launch
With a current index, launching the application SHALL show the main window with a focused, usable search field within 1 s, and the first lookup after launch MUST meet the lookup budget. Launch MUST NOT read every byte of the original corpus.

#### Scenario: Warm launch and immediate lookup
- **WHEN** the user launches the application and immediately types a word and presses Enter
- **THEN** the search field accepts input within 1 s of launch and the entry is shown within the lookup budget

#### Scenario: Launch through the lookup command
- **WHEN** the application is already running and the user invokes the launcher's lookup or clipboard command
- **THEN** the running window shows the entry within 300 ms of the command

### Requirement: Responsive interface during long work
Index building, corpus validation, printing preparation, exercise loading and other long operations SHALL run without blocking input or animation. No single task on the interface thread MAY exceed 50 ms during lookup, navigation, scrolling or long work, and scrolling the longest entry SHALL keep up with the display refresh rate.

#### Scenario: Search while the first index is built
- **WHEN** the index is being built on first launch
- **THEN** progress and cancel remain responsive, the window can be resized and its menus opened, and lookup becomes available when the build finishes

#### Scenario: Scroll the longest entry
- **WHEN** the user scrolls through the longest entry with the keyboard or a touchpad
- **THEN** at least 99% of frames are presented within one refresh interval and none takes longer than 50 ms

### Requirement: Memory ceiling
While no help page, exercise or study document is open, the application's private memory SHALL stay at or below 200 MB after any sequence of lookups and navigation, and opening and closing those views MUST return memory to within 20 MB of that ceiling.

#### Scenario: Long lookup session
- **WHEN** the user performs 500 lookups and navigations without opening help, exercises or study pages
- **THEN** private memory stays at or below 200 MB

### Requirement: Enforced performance budgets
The project MUST provide an automated benchmark that replays a fixed set of queries, navigations and launches against the full corpus for the reference and minimum tiers, reports median and 95th-percentile times per budget, and exits with failure when any budget is exceeded. A release MUST NOT be declared while the benchmark fails for either tier.

#### Scenario: A change slows lookup
- **WHEN** a change raises the 95th-percentile lookup time above 100 ms for the reference tier
- **THEN** the benchmark reports the failing budget, its tier, and its measured value and exits with failure
