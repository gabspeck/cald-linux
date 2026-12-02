## ADDED Requirements

### Requirement: Budgets for every dictionary
Every latency budget, the minimum-tier limits and the memory ceiling SHALL apply to OED2 under the same measurement conditions, with the complete OED2 disc and a current OED2 index. A budget MAY be relaxed for OED2 only when benchmark measurements on the stated tier show that it cannot be met; the relaxed value, the tier and the measurements SHALL then be recorded under "Relaxed OED2 budgets".

#### Scenario: Largest OED2 entries
- **WHEN** the user submits "set", "run" or "take" with OED2 active on reference-tier hardware
- **THEN** the result list and the first entry, at its matching sense, are visible within 100 ms

#### Scenario: Scroll the longest OED2 entry
- **WHEN** the user scrolls through the OED2 entry "set" with the keyboard or a touchpad
- **THEN** at least 99% of frames are presented within one refresh interval and none takes longer than 50 ms

#### Scenario: OED2 memory
- **WHEN** the user performs 500 OED2 lookups and navigations, including the largest entries
- **THEN** private memory stays at or below 200 MB

### Requirement: Relaxed OED2 budgets
The OED2 immediate first lookup after launch SHALL meet 230 ms (95th percentile) at the minimum tier instead of 200 ms. Six complete minimum-tier runs on 2026-11-29, ten launches each, measured 225.2, 208.6, 204.5, 199.7, 189.9 and 203.3 ms; the time is spent in the interface shared with CALD3, whose first lookup measured 185 to 219 ms in the same runs.

#### Scenario: OED2 first lookup at the minimum tier
- **WHEN** the application starts with OED2 active on minimum-tier hardware and the user submits a word as soon as the search field is usable
- **THEN** the results and the first entry are visible within 230 ms

### Requirement: Navigation across dictionaries
Opening a list item, note or history entry from the other dictionary, and Back or Forward across dictionaries, SHALL show the destination at its target position within the navigation budget when both dictionaries are reachable with current indexes. Switching dictionaries from the menu SHALL show the other dictionary's search page, ready for input, within the same budget.

#### Scenario: Back to the other dictionary
- **WHEN** the user goes back from an OED2 entry to the CALD3 entry before it
- **THEN** the CALD3 entry is shown at its reading position within 100 ms

### Requirement: Benchmark covers OED2
The automated benchmark SHALL replay OED2 typing, lookup, wildcard, full-text, navigation, launch and largest-entry workloads against the full OED2 disc for both tiers, report them next to the CALD3 results under the same budgets, and exit with failure when any OED2 budget is exceeded. OED2 results SHALL be reported as not comparable when the disc or its index is missing or incomplete.

#### Scenario: A change slows OED2 lookup
- **WHEN** a change raises the 95th-percentile OED2 lookup time above 100 ms for the reference tier
- **THEN** the benchmark reports the failing OED2 budget, its tier and its measured value and exits with failure
