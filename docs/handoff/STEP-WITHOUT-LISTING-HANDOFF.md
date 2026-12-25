# STEP-WITHOUT-LISTING handoff

**Interim. Work is paused.** The last code commit has not been built or tested yet; "Tests" says what is open.

Written for: the lead and the fresh-context reviewer. Implementer: a Claude Code (Opus) subagent. It did not review this packet.

| | |
| --- | --- |
| Branch / PR | `claude/step-without-listing`, PR 123 (draft) |
| Base | `bc17add8c1cc0dc0358b5f927f4221a4e841f683` (integration batch 15, `lead/integrate-15b`) |
| Code tip | not final |

## What the person notices

A step no longer gets slower with the number of photos in the folder. Holding an arrow key in a folder of 100,000 photos moves as it does in one of 10,000. (A small folder is still to be measured properly.)

Time from the key press until the step has settled, local NVMe drive, one-byte files without decoding, median of up to 100 steps (`measure()` in the test program):

| Photos | Before | After | Listings per step, before / after | Longest turn of the GUI thread, before / after |
| --- | --- | --- | --- | --- |
| 10,000 | 1,444 ms | 0.19 ms | 2 / 0 | 104 ms / 0.3 ms |
| 10,000, each listing 250 ms slower | 1,959 ms | 0.20 ms | 2 / 0 | 42 ms / 1.5 ms |
| 100,000 | 15,982 ms (3 steps) | 0.24 ms | 2 / 0 | 193 ms / 0.4 ms |

The base also read the folder and its parent once more per step for the watcher (54 reads in 27 steps); now none.

## How it works

- **One order per folder.** `listFolder()` makes a `FolderOrder`: files, sort keys, the folder's time of change from before the listing, and a serial number. It never changes, and the navigator, its copies, the snapshot and the filmstrip share it.
- **A step** (`Navigator::stepKnown`) looks at the one file it lands on, and at the folder's time of change. A file that is gone, or is no longer a file, leaves the order and is passed over. In an order by date or size, a file that was written to moves to its new place first. From 32 missing files on, one listing replaces the single looks. At the end of a folder that has changed, the folder is listed before the end counts as the end.
- **A listing in the background** (`refreshOrder`) runs when the watcher reports a change, when the folder's time of change is newer than the order, when a step found something missing, after this app's own file operations, and on F5. There is one at a time, and one more if the folder changes meanwhile. Steps go on; the new order is taken between two steps (`takeFreshOrder`), and before a waiting key press, so a held key can't keep it away.
- **Old results.** A listing for another folder or sort is stopped and dropped. One that began before the order that is known is refused (`Navigator::adopt`), and the folder is listed again.
- **Opening a file of the folder that is shown** (`openKnown`) uses the known order too. After a step, nothing is looked up a second time.
- **The watcher** keeps its last look at the folder when only the photo changes, so a step no longer waits for a folder read before decoding. It now says when the folder itself was reported as changed. That covers folders over 20,000 files, which it doesn't compare.

## Decisions taken

1. The folder's time of change is the second source beside the watcher. It works without events (network drives, watch limits) and costs one call per step. A file system that keeps no such time (FAT, exFAT on Windows) gets one extra listing when the folder is first watched. After that it relies on events and on the look at each photo. Alternative: a listing on a timer.
2. The grid keeps its own listing. It also shows folders and other files, and its search and paging need them. It has the same comparison and the same triggers; `theGridHasTheSameOrder` checks that both agree.
3. `Navigator::step()` still lists. `navigation_tests` describe it, and it serves as the reference in `everyOrderIsTheOneAFreshListingGives`. The app calls only `stepKnown()`.
4. A file that can't be looked at (no answer from the drive) counts as the neighbour, and opening it gives the reason. Alternative: passing it over, which would hide photos while a network drive is away.
5. A file that is edited in an order by date taken or dimensions keeps its place until its header has been read again, as META-ROLES has it.
6. In "Continue to next folder" mode, the three photos at either end still look for the next folder in advance, as before. That lists the neighbouring folder, not this one.
7. Closing waits one second for both worker pools together. It was one second each, and the background listing would have made the second one count.
8. `SharedFiles` frees lists of 4,096 files or more on a short-lived thread. A2's way uses a Qt thread pool, and `contracts.hpp` has no Qt.
9. `SharedFiles` has a non-const `operator[]` and `push_back`. `tests/thumbnail_tests.cpp` needs both. They take a list of their own first if it is shared.

All existing callers and tests compile unchanged.

## Lines for the lead

Root `CMakeLists.txt`, after `include(cmake/MetaRolesTests.cmake)`:

```cmake
  include(cmake/StepWithoutListingTests.cmake) # STEP-WITHOUT-LISTING
```

**Other packets in flight** (compared with their pushed branches): `claude/b2-slim-b2`, `claude/dialog-frame`, `claude/animation-stream`, `claude/rating-badge` and `claude/about-page` touch none of these files. `claude/long-paths-2` changes `src/app/fs_monitor.hpp`, `src/app/viewer_controller.cpp` and `src/core/navigation.cpp`. Nobody else changes `contracts.hpp` or the filmstrip model. When it merges, `nextImage()` in `fs_monitor.hpp` needs that packet's `watchable()` check before its `addPath()`.

## Tests

**Run at `474cb0b9` or just before it, before the last code commit:** `step_without_listing_tests` 43 passed, 1 skipped (the measurement), 36 s. `fs_watch` 90, `late_baseline` 6, `meta_roles` 132, `thumbnail` 36, `directory_model` 20, `distinct_names` 64 (1 skipped), `cache` 15, `command_routing` 7, `tabs_recovery` 72, `failed_open_ui` 94 and `folder_tree` 32 passed. `navigation`, `directory_listing` and `contract_headers` ended with exit code 0.

`perf_enum` had 34 passed and 1 failed: `definitiveOrderDoesNotWaitForIdentityProbes` lost the selection after a rename. This packet doesn't change the grid model. Whether the base fails too is not known yet.

**On the base,** `aStepListsNothing` (all sorts: 8 listings, not 0), `aStepReadsNoFolderForTheWatcher` (194 reads), `whatTheWatcherReportsJoinsTheOrder`, `aWatcherThatSeesNothingIsNoReasonToStayBehind` (large folder) and `theEndIsOnlyTheEndIfNothingCame` fail. The run ended at its time limit before the later tests.

**Open:**

1. Build the last commit and run its new tests.
2. Run the remaining tests on the base, and the mutations.
3. Repeat `perf_enum` here and on the base.
4. Build the first commit by itself.
5. Compile the core with GCC.
6. Measure a small folder.

## Unverified

- Real network drives, FAT and exFAT cards, and a Linux machine at its watch limit. The tests simulate a watcher that sees nothing, one that can't compare the folder, and listings that hang.
- Linux: not built or run here. The POSIX parts are `lookAt()` and `folderStamp()` in `src/core/navigation.cpp`.
- The times leave out decoding, which this packet doesn't change.
- The full suite and the gate, including `folder_grid` and `fs_watch_budget`, as instructed.

## Open questions for the lead

None.
