# Performance budgets and benchmark

The responsiveness spec (`openspec/specs/responsiveness/spec.md`) sets
latency budgets for two hardware tiers. `cald-bench` measures them against
the full corpus and fails when one is exceeded.

The required build and verification target is x86-64 Linux. Both hardware
tiers below apply to that architecture.

After the architecture-scope cleanup on 2026-11-15, the native application
and `CALD_BUILD_GUI=OFF` core-only builds passed all 39 and 21 CTest checks,
respectively, serially against the supplied corpus. These are functional
checks; hardware-tier performance results are recorded separately below.

## Hardware tiers

| Tier | Hardware | Geekbench 6 single-core | Budgets |
| --- | --- | --- | --- |
| Reference (average PC) | x86-64, 4 cores / 8 threads, Intel Core i5-8250U class, 8 GB RAM, SATA SSD, integrated graphics, 1920×1080 at 60 Hz | 1,127 ([CPU-Monkey](https://www.cpu-monkey.com/en/benchmark-intel_core_i5_8250u-geekbench_6_single_core)) | as stated |
| Minimum | x86-64, 2 cores / 4 threads, 2nd-generation Intel Core i5 class, 4 GB RAM, SSD or eMMC | 550 for the i5-2520M ([Geekbench Browser uploads](https://browser.geekbench.com/processors/intel-core-i5-2520m)) | twice each budget; no interface-thread task over 100 ms |

| Budget | Reference | Minimum |
| --- | --- | --- |
| Keystroke to word list positioned | 50 ms | 100 ms |
| Lookup to entry at its sense (`get`, `set`, `run` included) | 100 ms | 200 ms |
| Wildcard: first results / complete list | 150 / 500 ms | 300 / 1,000 ms |
| Link, Back, Forward, history to destination | 100 ms | 200 ms |
| Pronunciation to audible start | 150 ms | 300 ms |
| Launch to usable search field | 1 s | 2 s |
| Launcher command to entry in the running window | 300 ms | 600 ms |
| Interface-thread task | 50 ms | 100 ms |
| Query evaluation alone, without / with wildcards (engine target) | 10 / 50 ms | 20 / 100 ms |
| Private memory without help, exercises or study open | 200 MB | 200 MB |

Budgets are 95th-percentile values. Frame pacing is judged against 60 Hz on
every machine.

## Development machine and emulation

Measurements are taken on the development machine with the tiers emulated:

- Intel Core Ultra 7 356H (4 performance cores at 5.3 GHz, 8 efficiency cores
  at 3.7 GHz, 4 low-power cores at 3.3 GHz), Geekbench 6 single-core about 2,765
  ([LaptopMedia](https://laptopmedia.com/processor/intel-core-ultra-7-356h/));
  30 GB RAM; Micron NVMe SSD; NixOS 26.11, Linux 7.4; Hyprland on Wayland;
  Qt 6.12.0, KDE Frameworks 6.31.

`cald-bench --tier NAME` re-executes itself inside a delegated systemd user
scope and runs every measurement in a child process:

- The child is pinned to efficiency cores 4–11 (reference) or 4–7 (minimum),
  so its threads never change speed by migrating to a performance core.
- The scope is a cgroup v2 threaded domain. Each thread of the child is moved
  into its own threaded group with a `cpu.max` quota over a 5 ms period, so
  every thread runs as fast as one core of the tier CPU. A single quota for
  the whole scope would let one busy thread run at full speed. The kernel
  rejects quotas under 1 ms, which sets the lower bound on the period.
- The scope's slice (`cald-bench-NAME.slice`) has `MemoryMax` of 8 GB or 4 GB
  and no swap.

The quota is calibrated rather than derived. A fixed single-thread workload
(zlib inflate of 64 KiB blocks, XML parsing, rich-text building and layout over
deterministic synthetic entries) is timed on the fastest core. Its target time
on a tier is that time multiplied by the ratio of the host score to the tier
score. The quota is then bisected until the workload on the tier cores takes
the target time, and checked again with five runs. The calibration is stored
in `~/.cache/cald-bench/calibration-NAME.json` and reused for seven days.

Calibration of 2026-11-25 (used by the release runs below):

| Tier | Slowdown vs. host | Host workload | Workload target | Measured | Quota |
| --- | --- | --- | --- | --- | --- |
| Reference | 2.45× | 47.5 ms | 116.6 ms | 119.5 ms (+2.5%) | 2,827 µs / 5,000 µs |
| Minimum | 5.03× | 55.0 ms | 276.7 ms | 274.1 ms (−1.0%) | 1,285 µs / 5,000 µs |

The host workload took 47.5 and 55.0 ms on the fastest core, against about
45 ms on 2026-11-15, although the laptop was on mains power in the
`performance` profile. The target scales with the host's current speed, so the
minimum-tier run is about 20% stricter than the nominal tier.

Calibration of 2026-11-15:

| Tier | Slowdown vs. host | Workload target | Measured | Quota |
| --- | --- | --- | --- | --- |
| Reference | 2.45× | 109.4 ms | 109.5 ms (+0.1%) | 3,040 µs / 5,000 µs |
| Minimum | 5.03× | 224.5 ms | 220.7 ms (−1.7%) | 1,538 µs / 5,000 µs |

The emulation slows CPU time only. Memory bandwidth, cache sizes, storage
latency and GPU speed stay those of the development machine, so results can be
optimistic for the minimum tier. The design targets half of each budget on the
reference tier to leave room for that difference.

## Memory measurement and current failure

The benchmark's `memory` result replays the 500 successful dictionary-word
queries from the fixed golden set in the real application shell. It samples
private memory every 10 ms, opens and closes Help, Exercises and a study PDF,
and measures again after three seconds for each close. The limits are
200,000,000 bytes during lookup and 220,000,000 bytes after closing a learning
view. `/proc/self/smaps_rollup` supplies Private_Clean, Private_Dirty and
Private_Hugetlb; JSON measurements use KiB, while these limits use decimal MB.
A failed memory result makes the full benchmark exit with failure even when
all measured latency budgets pass. `--measure memory` runs only this gate.
Set `CALD_BENCH_SMAPS_DIR` to a folder to keep `/proc/self/smaps` at each
measurement point.

### Changes on 2026-11-25

- Random lookups touched a little of the 128 MB index and the entry archives
  in many places. Every fault maps a whole page-cache folio (about 87 KiB
  measured on this host), so 500 lookups left 54 MB of index and 22 MB of
  corpus pages resident as private memory. The read-only index and corpus
  maps are now registered (`residentmemory.h`). The lookup thread releases
  their pages with `MADV_DONTNEED` between requests, at most once a second,
  and returns free heap pages with `malloc_trim`. (Since 2026-11-29 the pages
  are released after every request and only the heap trim is limited to once
  a second; see "OED2 memory".) Pages stay in the kernel's
  page cache, so the next touch is a minor fault. A release takes under 2 ms
  unconstrained. `tst_residentmemory` checks that released pages leave the
  process and the contents read back unchanged.
- Closing Help, an exercise or a study document runs the same release a
  second after the view is destroyed.
- Search results now replace the list rows in place instead of resetting the
  model, so views keep their row delegates (see the interface-task result
  below).

### Results

The first offscreen diagnostic on 2026-11-25 with the mapping release passed:
a 156.7 MB lookup peak, then 168.6/179.4/197.1 MB after closing
Help/Exercises/Study. Before them, the same run measured
204.0 MB and 272.1/289.3/302.4 MB.

Later runs failed again, offscreen and in both native tiers:

| Run | Lookup peak | After Help | After Exercises | After Study |
| --- | --- | --- | --- | --- |
| Offscreen diagnostic, final ([`memory-diagnostic.json`](memory-diagnostic.json)) | 232.9 MB | 207.2 MB | 219.0 MB | 236.3 MB |
| Reference tier, Wayland ([`benchmark-reference.json`](benchmark-reference.json)) | 208.7 MB | 247.1 MB | 257.7 MB | 284.4 MB |
| Minimum tier, Wayland ([`benchmark-minimum.json`](benchmark-minimum.json)) | 199.4 MB | 245.6 MB | 256.8 MB | 281.3 MB |

The difference between the passing and the final offscreen run is almost
entirely clean library pages: 16 MB during lookups in the first, 75 MB in the
second, with heap and anonymous memory at 82 MB in both. A clean page of a
shared library is counted as private only while no other process maps the
same file. Earlier in the day other processes mapped the same Nix store Qt
and WebEngine libraries; later none did. The measured value therefore depends
on what else runs on the machine, as much as on the application. On Wayland,
the GPU driver adds about 10 MB of anonymous memory and its own library pages,
and closing a web view leaves 50–60 MB of touched Qt WebEngine code pages
that no other process maps.

The memory gate stays enforced and fails. Choosing a metric that does not
depend on other processes (for example private dirty plus anonymous memory,
or proportional set size) is a specification decision for the project owner.
The user closed task 9.5 on 2026-11-25 with this gate still failing.

Since 2026-11-29 the mapped pages are released after every lookup request
(see "OED2 memory"). Lookup peaks in the offscreen tier runs of that day
were 125 to 155 MB. The gate passed in four of seven complete runs; the
other three failed after closing Study, each time with heap and anonymous
memory as in the passing runs and 18 MB more library pages (see "OED2 and
both dictionaries"). The metric still depends on other processes, and it has not
been measured on Wayland since.

For a raw diagnostic without running latency measurements:

```sh
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software build/bin/cald-bench \
  --child memory --corpus CALD3 --index build/test-index.cidx
```

This internal child reports whether measurement completed through its exit
status; inspect `memory.passed` for the budget outcome. The normal benchmark
below incorporates that outcome into its overall pass/fail status.

## Running the benchmark

### Desktop activation measurement (2026-11-16)

The lightweight QtCore launcher forwards to `KDBusService` before GUI
initialization. The real executable is started on a private session bus;
the running dictionary's presentation signal ends the measurement. Waiting
uses a normal event loop with at most 60 Hz forced frames, avoiding a busy
measurement loop competing with the launcher for CPU quota.

| Tier | Samples | Median | 95th percentile | Desktop task target |
| --- | --- | --- | --- | --- |
| Reference | 20 | 50.4 ms | 65.5 ms | 300 ms, pass |
| Minimum | 20 | 134.0 ms | 168.9 ms | 300 ms, pass |

Reports: [`benchmark-command-reference.json`](benchmark-command-reference.json)
and [`benchmark-command-minimum.json`](benchmark-command-minimum.json). These
contain only the command measurement, using the stored calibrations shown in
each report. They are not full acceptance runs; the deferred memory failure
and the complete release benchmark remain open.

Repeat just this measurement with `--measure command --samples 20` on a
normal `--tier reference` or `--tier minimum` invocation. A filtered run
omits memory and labels `complete_suite` false; its `budgets_met` value
applies only to its listed measurements. An unfiltered run still enforces
the memory gate.

From the build directory's parent, inside `nix develop`:

Use an optimized build for latency checks:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
```

Debug builds keep the interface watchdog enabled but their query timings are
not release-performance evidence. Run CTest serially when checking its short
timing assertions (`ctest --test-dir build --output-on-failure -j 1`).

```sh
# Calibrate a tier (or recalibrate with --recalibrate on a normal run)
build/bin/cald-bench --corpus CALD3 --tier reference --calibrate-only

# Measure both tiers and write JSON reports
build/bin/cald-bench --corpus CALD3 --tier reference --output bench-reference.json
build/bin/cald-bench --corpus CALD3 --tier minimum --output bench-minimum.json

# Cold page cache for the corpus before each sample
build/bin/cald-bench --corpus CALD3 --tier reference --cold

# Unconstrained development run (labelled not comparable)
build/bin/cald-bench --corpus CALD3
```

Set `QT_QPA_PLATFORM=offscreen` to run without showing windows. `--samples N`
sets the samples per measurement (default 10) and `--budget NAME=MS` overrides
a budget, for example to check that a failing budget is reported.

Exit status: 0 when every budget is met on a comparable run, 1 when a budget is
exceeded, 2 when budgets are met but the run is not comparable. A run is not
comparable when it is unconstrained, the corpus is missing or differs from
`docs/original-manifest.json`, or the search index is not current (build it
with `cald-tool build-index`; `--index FILE` measures another index). The report
lists the reasons. The JSON report holds the tier, the calibration, the cache
state, and median, 95th percentile and samples per budget.

## Launch and immediate lookup

The launch measurement now opens the real main window through asynchronous
index discovery. It waits for a presented frame with the current dictionary
ready and the search field visible, enabled and focused. At that boundary it
immediately injects a word and Enter, with no settling delay or speculative
entry build. Fresh processes cycle through `get`, `set`, `run`, `dictionary`
and `abominable`. `first_lookup` has the regular 100/200 ms lookup budget.

Each launch uses private configuration, state and personal-data folders. A
private cache references the selected index, so `--index` follows the normal
asynchronous startup path without replacing a user's cached index. Process
startup timing includes this instrumentation setup. Saved entry restoration
in the application starts after the first dictionary-ready frame.

The report's `launches` array records both timings, the query, destination,
result count, number of allocated row controls and lookup phase times.
`/proc/self/io` supplies `read_call_bytes` (`rchar`) and
`storage_read_bytes` (`read_bytes`) between dictionary preparation and the
usable frame. Those counters include fonts, libraries, the index and personal
data; they cannot identify which files were read. An inotify watch on original
file directories therefore also records `original_files_opened`, including
cached reads and files opened for memory mapping. Directory metadata checks
do not count. Any original-file event or unavailable/incomplete monitoring
fails the launch result, even if it meets the time budget.

`tst_benchsystem` checks cached/mapped-read detection and failure reporting.
`tst_benchlaunch` checks immediate input and entry selection for `get`, `set`
and `run`, I/O evidence and refusal of an invalid index. `tst_mainwindow`
checks that hundreds of results allocate only viewport-sized row controls.

## Release benchmark (2026-11-25)

Complete runs of both tiers, freshly calibrated (see above), on the native
Wayland/OpenGL platform: Hyprland, the host's 120 Hz display with the fixed
60 Hz target, and `QT_SCALE_FACTOR=0.5` against the host's 2× scale (device
pixel ratio 1). The reports were `benchmark-reference.json` and
`benchmark-minimum.json` until 2026-11-29, when the OED2 runs replaced them
(see below; these are in the Git history). Both were labelled comparable,
and both failed. They predate the accessibility fixes of the
same day (menu-button and document names). 95th percentile (median), except
where noted:

| Budget | Reference | Result | Minimum | Result |
| --- | --- | --- | --- | --- |
| Launch to usable search field | 881 ms (868 ms) | pass | 2,002 ms (1,877 ms) | **fail** (2,000 ms) |
| Immediate first lookup | 152 ms (123 ms) | **fail** (100 ms) | 327 ms (279 ms) | **fail** (200 ms) |
| Launcher command to entry | 107 ms (51 ms) | pass | 268 ms (130 ms) | pass |
| Query evaluation, without / with wildcards | 0.5 / 4.8 ms | pass | 3.6 / 10.6 ms | pass |
| Wildcard: first results / complete list | 65 ms (24 ms) | pass | 190 ms (42 ms) | pass |
| Longest-entry scrolling, 99th percentile | 8.5 ms | pass | 8.5 ms | pass |
| Longest interface event (maximum) | 35 ms | pass | 75 ms | pass |
| Keystroke to word list positioned | 15 ms (3.2 ms) | pass | 23 ms (3.1 ms) | pass |
| Query to entry at its sense | 46 ms (8.4 ms) | pass | 96 ms (8.5 ms) | pass |
| Link, Back and Forward | 33 ms (14 ms) | pass | 76 ms (20 ms) | pass |
| Pronunciation to first decoded audio | 18 ms (5.5 ms) | pass | 20 ms (10 ms) | pass |
| Largest five entries | 35 ms (24 ms) | pass | 85 ms (55 ms) | pass |
| Memory (see above) | 208.7 MB peak | **fail** | 199.4 MB peak | **fail** |

The minimum-tier launch result lies within run-to-run variation of its
budget: filtered runs the same day measured 1,960–2,052 ms.

The first lookup passes offscreen (57.7 ms reference-tier p95 on the same
day) and fails on Wayland on both tiers. Earlier passing first-lookup results
were offscreen runs; this is its first native measurement. Unconstrained on
Wayland it takes 56–89 ms. On Wayland every phase takes about twice as long
as offscreen, from delivering the search result to the frame showing the
entry. A trace shows the interface thread spending 12–13 ms (unconstrained)
per frame in the Wayland window's update while the first entry's text nodes
are built. Two experiments did not help and were reverted: keeping Qt's
pipeline and the driver's shader caches between launch samples, and
building only the visible paragraphs in an entry's first frame. The cause is
not yet found.

The native x86-64 functional suite passed on 2026-11-25: all 50 CTest checks
with the offscreen platform in 158.1 seconds.

## OED2 and both dictionaries (2026-11-29)

Complete runs of both tiers with `--oed` and the supplied disc (OED2 on CD-ROM
1.13) beside the CALD3 corpus, on the offscreen platform: reports
[`benchmark-reference.json`](benchmark-reference.json) and
[`benchmark-minimum.json`](benchmark-minimum.json), both labelled comparable.
They replace the Wayland reports of 2026-11-25, whose results stay in the
table above. The OED2 index was current (`cald-tool oed-build-index`). 95th
percentile (median), except where noted.

OED2:

| Budget | Reference | Result | Minimum | Result |
| --- | --- | --- | --- | --- |
| Launch with `--oed` to usable search field | 767 ms (756 ms) | pass | 1,654 ms (1,617 ms) | pass |
| Immediate first lookup | 53.9 ms (49.8 ms) | pass | 194 ms (160 ms) | pass (230 ms, relaxed) |
| Query evaluation | 0.29 ms (0.01 ms) | pass | 0.30 ms (0.01 ms) | pass |
| Wildcard query evaluation | 33.2 ms (1.1 ms) | pass | 69.2 ms (4.5 ms) | pass |
| Wildcard: complete list | 30.0 ms (0.65 ms) | pass | 66.0 ms (3.8 ms) | pass |
| Full-text query evaluation | 56.6 ms (0.12 ms) | pass | 135 ms (0.11 ms) | pass |
| Scrolling "set v.¹", 99th percentile | 7.0 ms | pass | 9.8 ms | pass |
| Keystroke to word list positioned | 0.02 ms (0.00 ms) | pass | 0.03 ms (0.00 ms) | pass |
| Query to entry at its sense | 30.6 ms (6.3 ms) | pass | 69.8 ms (6.4 ms) | pass |
| Query 130–300 ms after typing, prefetch running | 36.2 ms (8.7 ms) | pass | 43.1 ms (14.4 ms) | pass |
| Link, Back and Forward | 23.9 ms (6.6 ms) | pass | 50.2 ms (6.6 ms) | pass |
| Back to the other dictionary | 59.1 ms (40.4 ms) | pass | 145 ms (91.7 ms) | pass |
| Largest five entries, last sense and head | 14.6 ms (8.1 ms) | pass | 56.1 ms (28.6 ms) | pass |

CALD3:

| Budget | Reference | Result | Minimum | Result |
| --- | --- | --- | --- | --- |
| Launch to usable search field | 775 ms (766 ms) | pass | 1,693 ms (1,592 ms) | pass |
| Immediate first lookup | 59.9 ms (47.7 ms) | pass | 205 ms (165 ms) | **fail** (200 ms) |
| Launcher command to entry | 57.4 ms (42.1 ms) | pass | 205 ms (119 ms) | pass |
| Query evaluation | 0.49 ms (0.00 ms) | pass | 3.8 ms (0.01 ms) | pass |
| Wildcard query evaluation | 4.9 ms (0.08 ms) | pass | 10.5 ms (0.09 ms) | pass |
| Wildcard: first results | 40.2 ms (15.0 ms) | pass | 107 ms (40.6 ms) | pass |
| Wildcard: complete list | 40.2 ms (15.0 ms) | pass | 107 ms (40.6 ms) | pass |
| Longest-entry scrolling, 99th percentile | 13.6 ms | pass | 27.3 ms | **fail** (16.7 ms) |
| Longest interface event (maximum) | 15.0 ms | pass | 44.9 ms | pass |
| Keystroke to word list positioned | 8.9 ms (6.2 ms) | pass | 20.2 ms (6.7 ms) | pass |
| Query to entry at its sense | 40.1 ms (6.3 ms) | pass | 91.3 ms (6.4 ms) | pass |
| Link, Back and Forward | 28.8 ms (6.5 ms) | pass | 56.3 ms (6.8 ms) | pass |
| Pronunciation to first decoded audio | 17.4 ms (5.2 ms) | pass | 29.9 ms (7.8 ms) | pass |
| Largest five entries | 32.7 ms (23.8 ms) | pass | 71.2 ms (50.4 ms) | pass |

Both reports are from runs of 2026-11-30, after the fixes below. Every OED2
budget is met on both tiers, the OED2 first lookup at the minimum tier
against its relaxed value. Four CALD3 results fail, none of them new:

- The OED2 immediate first lookup is relaxed to 230 ms at the minimum tier
  (responsiveness spec, "Relaxed OED2 budgets"). Six minimum-tier runs
  measured 225, 209, 205, 200, 190 and 203 ms against 200 ms; each value
  comes from ten launches, so one slow launch decides it. The CALD3 first
  lookup measured 185 to 219 ms in the same runs (185 ms in the report), and
  189 and 205 ms with the code before OED2 was added. The lookup phases of an
  OED2 launch at the minimum tier: about 30 ms of typing, the results 30 to
  50 ms after Enter (the query itself takes under 1 ms), the entry 25 to
  60 ms later, and its first frame 20 to 60 ms after that. Warming the text
  styles and scripts of OED2 entries at startup (small capitals,
  superscripts, sans serif, IPA, Greek, Hebrew, Cyrillic and the OED's
  signs) took 10 to 20 ms off the entry phase. The rest is the first-lookup
  cost of the interface shared by both dictionaries, whose cause is still
  open (see "Release benchmark" above).
- The CALD3 memory gate failed after closing Study on both tiers: 226,524
  and 228,680 KiB (232 and 234 MB) against 220 MB. Heap and anonymous memory
  were 117,916 and 120,264 KiB, about as in passing runs of the day (121,004
  KiB); library pages were 108,628 and 108,432 KiB, against 90,104 KiB in a
  passing run. The lookup peaks were 154.5 and 138.7 MB. This is the
  dependence on other processes described under "Memory measurement and
  current failure".
- CALD3 immediate first lookup at the minimum tier: 205 ms against 200 ms
  (see the OED2 first lookup above; the code before OED2 measured 189 and
  205 ms).
- CALD3 longest-entry scrolling on the offscreen platform at the minimum
  tier. Its 99th percentile varied from 18 to 131 ms between runs, and the
  committed code before this change varied from 16 to 110 ms in six runs on
  the same day. On Wayland it measured 8.5 ms (2026-11-25). OED2 scrolling
  of "set v.¹" stays within 11 ms.

### Lookup while the word list prefetches

The word list builds what Enter would open 120 ms after typing stops. A code
review found that this prefetch built a whole entry and laid out every
paragraph on the lookup thread, so a query submitted meanwhile waited behind
it. `oed_lookup_paused` submits "set", "run", "take", "go" and "stand" 130,
200 and 300 ms after typing them. Before the fix, "take" (whose first result,
"take v.", renders 307 KB) took 200, 96 and 15 ms at the reference tier and
455, 335 and 240 ms at the minimum tier: 95th percentiles of 200 and 455 ms
against 100 and 200 ms. The prefetch is now background work on the lookup
thread: it reads as cancelled whenever another request waits behind it, the
OED2 renderer checks that every 512 tokens, and the layout runs a few
screens at a time. The same workload now measures 36 ms (reference) and
43 ms (minimum) at the 95th percentile, "take" at most 24 and 56 ms.

### OED2 memory

The `oed_memory` gate replays 400 OED2 lookups (the five largest entries
first) and 50 cross-references each followed by Back, 500 in all, with CALD3
open beside OED2. It samples private memory every 10 ms, under the same
200,000,000-byte limit as CALD3.

The first measurement peaked at 305 MB. Mapped index pages accounted for most
of it: a lookup of "set" (618 results) read one anchor row, one record and its
strings per result, scattered across the 572 MB index. Each fault maps a
whole page-cache folio (about 95 KiB on this host; `MADV_RANDOM` does not
change it), so that one lookup mapped 17 MB of the anchor table and 18 MB of
records and strings, and the release ran at most once a second. Changes:

- The lookup thread releases the registered mappings after every request,
  once its result is queued (about 1 ms with 50 MB mapped, next to nothing
  otherwise), and trims the heap at most once a second. CALD3 lookup peaks
  fell to 125 to 145 MB in these runs.
- An OED2 search reads each result's entry from its source id instead of
  the anchor table.
- The entry page's cache keeps one document per entry (a long entry laid out
  again once the scroll bar appears was kept twice) and at most 200,000
  characters besides the current one; a laid-out document costs about 140
  bytes per character.
- The spelling-suggestion keys share one buffer: 15 MB for OED2's 318,804
  headwords before.

| Tier | Peak | After the run | Heap and anonymous | Libraries | Result |
| --- | --- | --- | --- | --- | --- |
| Reference | 162,520 KiB (166.4 MB) | 142,752 KiB | 101,592 KiB | 41,096 KiB | pass |
| Minimum | 178,332 KiB (182.6 MB) | 143,564 KiB | 102,096 KiB | 41,404 KiB | pass |

Mapped index and disc pages were 64 KiB and 0 KiB at the end of both runs.
Library pages vary with what other processes map, as for CALD3. For the pages of a run, set `CALD_BENCH_SMAPS_DIR`:
the child writes `oed-after-largest.smaps` and `oed-after-lookups.smaps`.

## Offscreen results (2026-11-15)

Run on 2026-11-15 with the laptop in the `performance` power profile (the
calibration workload took 45 ms on the fastest core, as at the first
calibration). All budgets pass on both tiers. 95th percentile (median):

| Budget | Reference | Minimum |
| --- | --- | --- |
| Launch to usable search field | 709 ms (648 ms) | 1,552 ms (1,382 ms) |
| Immediate first lookup | 59 ms (49 ms) | 171 ms (145 ms) |
| Query evaluation, without wildcards | 0.5 ms | 3.4 ms |
| Query evaluation, with wildcards | 4.6 ms | 10.1 ms |
| Keystroke to word list positioned | 9.1 ms (5.5 ms) | 18.4 ms (6.5 ms) |
| Query to entry at its sense | 34 ms (5.8 ms) | 69 ms (8.9 ms) |
| Link, Back and Forward | 26 ms (7.1 ms) | 50 ms (10.3 ms) |
| Pronunciation to first decoded audio | 14 ms (5.4 ms) | 24 ms (9.9 ms) |
| Largest five entries | 35 ms (23 ms) | 65 ms (42 ms) |

No launch opened an original file. Results taken on battery in the
`power-saver` profile are not valid: the calibration derives the tier target
from the host's current single-core speed, so a throttled host gets a stricter
target than the real tier. Check that the calibration's `workload_host_ms` is
close to 45 ms before trusting a run.

Three causes of earlier failures, fixed on 2026-11-15:

- No icon theme was set where the desktop names none (the offscreen platform,
  desktops without a Qt platform theme). Every icon lookup then searched all
  `hicolor` folders under every `XDG_DATA_DIRS` entry and failed, 100–180 ms
  per icon on the interface thread; the Nix development shell has 276 such
  entries. `applyIconTheme()` now selects Breeze as the design requires.
- Entry icons were rasterized while the entry was being shown. They are now
  preloaded one per event-loop turn after the first frame, and an icon that is
  still missing is drawn a turn after the entry appears.
- Starting Qt Multimedia probed hardware video decoders (VA-API, Vulkan),
  about 100 ms on the interface thread. The application disables the probing
  (`QT_FFMPEG_DECODING_HW_DEVICE_TYPES`, `QT_FFMPEG_ENCODING_HW_DEVICE_TYPES`)
  unless they are set, starts the audio backend one second after the first
  frame, and creates no capture object until pronunciation practice opens.

## On-screen interaction coverage

The harness now measures wildcard/alternative queries through the actual
QML result view, complete virtual result lists, scrolling from the start to
the end of the largest source entry, and the longest outermost interface
event. The result model publishes atomically, so first visible results and
the complete virtual list appear in the same frame. Scroll intervals are
captured on the render thread at `frameSwapped`, rather than when its signal
later reaches the interface thread. The scrolling scenario specifically
requires the 99th percentile within one 60 Hz frame; the other latency
measurements use the 95th percentile. The interface-task result contains the
maximum event duration, so a rare long event cannot disappear in a percentile.

The renderer retains eight-paragraph scene-graph batches, including their
text, pictures and icons. Overlapping content survives a scroll; only newly
exposed batches are built. `tst_entryview` checks reuse as well as culling,
selection and growing documents. This reduced the minimum-tier software
renderer’s 99th-percentile interval from 124.5 to 30.8 ms, but software
rendering still misses the display target.

On 2026-11-16 the minimum tier missed two of these checks on Wayland:
scrolling at 17.06 ms (99th percentile) against 16.67 ms, and a 109.7 ms
interface event against 100 ms. Both pass in the 2026-11-25 release runs.
Tracing the long events showed the interface thread spending 60–84 ms in the
search model's `endResetModel()` for any result list, even 96 rows: the
reset made the result list destroy and create every visible row. The model
now changes rows in place (`dataChanged` plus insertion or removal of the
difference) and resets only when the old or the new list is empty. The
longest event fell to 75–89 ms over several runs, where it had varied between
65 and 116 ms.
