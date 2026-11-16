# Performance budgets and benchmark

The responsiveness spec (`openspec/specs/responsiveness/spec.md` once the
`rewrite-qt6-qml-cpp` change is archived) sets latency budgets for two hardware
tiers. `cald-bench` measures them against the full corpus and fails when one is
exceeded.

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
all measured latency budgets pass.

The 2026-11-15 diagnostic run against the complete supplied corpus and current
index **failed**. It was an unconstrained x86-64/offscreen run, rather than a
comparable reference- or minimum-tier run. The raw report is
[`memory-diagnostic.json`](memory-diagnostic.json).

| Measurement | Private memory | Limit | Result |
| --- | --- | --- | --- |
| Peak over 500 lookups | 248.2 MB | 200 MB | fail |
| After Help closes | 305.0 MB | 220 MB | fail |
| After Exercises closes | 325.8 MB | 220 MB | fail |
| After Study Pages closes | 342.6 MB | 220 MB | fail |

The subsequent calibrated **reference-tier** run also failed memory checks;
all nine currently implemented latency measurements passed. The full report
is [`benchmark-reference.json`](benchmark-reference.json). It is labelled
comparable by the benchmark, with a 3,130/5,000 µs per-thread quota and a
106.8 ms calibration workload against a 111.2 ms target. Lookup was 32.5 ms
at the 95th percentile; memory reached 224.6 MB during 500 lookups, then
294.2/313.8/330.5 MB after closing Help/Exercises/Study. The overall benchmark
returned failure. The minimum-tier run and release verification remain open.

The browser views were destroyed in all three close checks. The diagnostic
breakdown distinguishes mapped index/corpus pages, libraries, and heap or
anonymous mappings. A sparse-mapping advice experiment did not improve the
result and was removed. The frame measurement loop now delivers Qt deferred
deletions, matching normal event-loop cleanup; retained benchmark-only objects
are no longer mistaken for live application views. Task 9.5 remains open.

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

## Results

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

## On-screen interaction coverage and remaining failures (2026-11-16)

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

The native Wayland/OpenGL check uses the host’s 120 Hz display with a fixed
60 Hz acceptance target. `QT_SCALE_FACTOR=0.5` compensates for this host’s
native 2× scale, giving a measured device pixel ratio of 1. The complete
context and samples are in
[`benchmark-interactions-minimum.json`](benchmark-interactions-minimum.json).
It uses the stored minimum-tier calibration, rather than a new calibration.

| Minimum-tier check | Measured | Target | Result |
| --- | --- | --- | --- |
| Wildcard/alternatives to visible results, 95th percentile | 139.7 ms | 300 ms | pass |
| Complete virtual results, 95th percentile | 139.7 ms | 1,000 ms | pass |
| Longest-entry scrolling, 99th percentile | 17.06 ms | 16.67 ms | fail |
| Longest interface event | 109.7 ms | 100 ms | fail |

The largest entry is source ID `000319186` (229,088 bytes of XML); the driver
scrolls its full content. The worst recorded frame interval was 25.3 ms.
The user explicitly deferred these two failures on 2026-11-16, alongside
the previously deferred memory failure. Their budgets remain enforced and
the checks remain open. The reference native interaction run, fresh calibrations and
complete both-tier acceptance runs remain required. No release pass is claimed.
