# Proposal

## Why

Once `add-oed2-reader` can decode the OED2 disc, users should be able to switch the application from CALD3 to the OED and look words up in it. Today the application is built around a single CALD3 corpus. The `Dictionary` singleton owns a `cald::Corpus`, and about 18 services read CALD collections directly.

## What Changes

- Put the dictionary behind a backend interface. `Dictionary` holds one active backend at a time, either CALD3 or OED2, and switching replaces it. CALD3 behaviour stays the same.
- Add OED2 as a dictionary source the user can select: a disc image, a mounted disc or an `OED2.DAT` file, remembered like the CALD3 folder. The user can switch between the configured dictionaries from a visible menu command.
- Build a search index for OED2 from the decoded text, keyed by the identity of the OED2 data. It is built in the background with progress and cancellation, and the previous index stays in use until the new one is complete, as the CALD3 index works today.
- Headword list with incremental positioning, plus full-text lookup over the entry text, using the existing query syntax (wildcards, alternatives, phrases) where it applies to OED text.
- Render OED2 entries natively from SGML: headword group, pronunciation, part of speech, etymology, numbered senses at every level, quotations (date, author, work, location, text) and cross-references that link to entries.
- While OED2 is active, hide the commands and pages that only CALD3 has: SMART thesaurus, advanced filters, pictures, study pages, exercises, audio and pronunciation practice.
- Lists, notes and history record the source dictionary of each item. Opening an item saved from the inactive dictionary switches to that dictionary and opens the item at its sense. If that dictionary is no longer configured or reachable (a moved folder, an unmounted disc), the application reports it in place and does not switch.
- Personal data moves to a new format. Data in the earlier format is not converted; the application refuses it and leaves the file untouched.

## Capabilities

### New Capabilities
- `oed-lookup`: the OED2 headword list, full-text lookup, entry rendering and cross-reference navigation, and the OED2 search index lifecycle.

### Modified Capabilities
- `native-application`: dictionary selection covers CALD3 and OED2, the active dictionary can be switched from a menu, and commands that only CALD3 offers are unavailable while OED2 is active.
- `personal-library`: saved entries, notes and history items carry their source dictionary, and opening one from the inactive dictionary switches to that dictionary.
- `responsiveness`: every latency budget also applies to OED2 on the full disc. A budget is relaxed for OED2 only when benchmark measurements show it cannot be met, and the relaxed value and its evidence are recorded in the spec.

## Impact

- `src/app/services/dictionary.*` and the services that call `Dictionary::corpus()` (entry controller, search model, personal library, session state, picture/thesaurus/study/exercise browsers and others) move to the backend interface or become CALD-only.
- `src/core`: OED2 index builder and query support, plus an SGML-to-`EntryDocument` path next to the CALD XML one.
- QML: a dictionary switcher in the menus, and pages and commands shown or hidden by backend.
- Settings and session state store the OED2 location and the active dictionary.
- `bench/`: OED2 workloads for launch, lookup, navigation and the largest entries (for example "set" and "run"), measured against the same budgets on both hardware tiers.
- Depends on `add-oed2-reader`. Followed by `add-oed-field-searches`.
