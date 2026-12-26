# STEP-WITHOUT-LISTING handoff

Written for: the lead and the fresh-context reviewer. Implementer: a Claude Code (Opus) subagent. It did not review this packet.

| | |
| --- | --- |
| Branch / PR | `claude/step-without-listing`, PR 123 (draft) |
| Base | `bc17add8c1cc0dc0358b5f927f4221a4e841f683` (integration batch 15). `main` at `e252d4f1` is merged in; it has the same code. |
| Diff without the merge | `git diff e252d4f1 claude/step-without-listing` |
| Code tip | The commit that adds this line. The product code has not changed since `269f7c87`; later commits hold tests and this document. **Its change to one test has not been compiled or run** (see "A repaired test, not run yet"). |

## What the person notices

A step no longer gets slower with the number of photos in the folder. Holding an arrow key in a folder of 100,000 photos moves as it does in one of 100. A photo that another program adds and that is opened right away now also shows up in the grid by itself; before, the grid could miss it until the next change.

Time from the key press until the step has settled, local NVMe drive, one-byte files without decoding, median of up to 100 steps to and fro (`measure()` in the test program):

| Photos | Before | After | Listings per step, before / after | Longest turn of the GUI thread, before / after |
| --- | --- | --- | --- | --- |
| 100 | 34 ms | 0.35 ms | 2 / 0 | 71 ms / 24 ms |
| 10,000 | 1,444 ms | 0.22 ms | 2 / 0 | 104 ms / 2.3 ms |
| 10,000, each listing 250 ms slower | 1,959 ms | 0.24 ms | 2 / 0 | 42 ms / 1.5 ms |
| 100,000 | 15,982 ms (3 steps) | 0.51 ms | 2 / 0 | 193 ms / 1.4 ms |

**100 against 100,000:** a step took 34 ms against 15,982 ms before, and takes 0.35 ms against 0.51 ms now. Differences below a millisecond are within the noise: other builds ran on the PC at the same time, and an earlier run gave 0.24 ms for 100,000. The 24 ms turn with 100 photos is a single one; 95 % of those steps took less than 1.6 ms.

The base also read the folder and its parent for the watcher about once per step; now none.

## How it works

- **One order per folder.** `listFolder()` makes a `FolderOrder`: files, sort keys, the folder's time of change from before the listing, and a serial number. It never changes, and the navigator, its copies, the snapshot and the filmstrip share it.
- **A step** (`Navigator::stepKnown`) looks at the one file it lands on, and at the folder's time of change. A file that is gone, or is no longer a file, leaves the order and is passed over. In an order by date or size, a file that was written to moves to its new place first. From 32 missing files on, one listing replaces the single looks. At the end of a folder that has changed, the folder is listed before the end counts as the end.
- **A listing in the background** (`refreshOrder`) runs when the watcher reports a change, when the folder's time of change is newer than the order, when a step found something missing, after this app's own file operations, and on F5. There is one at a time, and one more if the folder changes meanwhile. Steps go on; the new order is taken between two steps (`takeFreshOrder`), and before a waiting key press, so a held key can't keep it away.
- **Old results.** A listing for another folder or sort is stopped and dropped. One that began before the order that is known is refused (`Navigator::adopt`), and the folder is listed again.
- **Opening a file of the folder that is shown** (`openKnown`) uses the known order too. After a step, nothing is looked up a second time.
- **The filmstrip** is told again where the current photo is whenever the list really changes, also if the row number stays the same. It then centres the photo as before (`ui/Filmstrip.qml` does that on `currentRowChanged`). `copiesShareOneList` checks the signal; the picture itself was not checked.
- **The watcher** keeps its last look at the folder when only the photo changes, so a step no longer waits for a folder read before decoding, and a change at that moment is still seen as one. It now says when the folder itself was reported as changed. That covers folders over 20,000 files, which it doesn't compare.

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

**First commit.** `3b2795b2` doesn't compile by itself: `src/core/navigation.cpp` still calls `.data()` on the list there. The next commit, `7fbd7fa2`, fixes that. Mending it would take a force-push, so it stays; a bisect has to skip it.

**Other packets in flight** (compared with their pushed branches earlier on December 25): `claude/b2-slim-b2`, `claude/dialog-frame`, `claude/animation-stream`, `claude/rating-badge` and `claude/about-page` touch none of these files. `claude/long-paths-2` (PR 114) changes `src/app/fs_monitor.hpp`, `src/app/viewer_controller.cpp` and `src/core/navigation.cpp`. Whichever comes second, `nextImage()` in `fs_monitor.hpp` needs that packet's `watchable()` check before its `addPath()`.

## Files

`git diff --name-only e252d4f1 claude/step-without-listing` against the grant:

- Granted at first: `cmake/StepWithoutListingTests.cmake`, `include/glancelot/navigation.hpp`, `src/app/fs_monitor.hpp`, `src/app/viewer_controller.cpp`, `src/core/navigation.cpp`, `tests/step_without_listing_tests.cpp`, this document.
- Granted later by the lead: `include/glancelot/contracts.hpp`, `include/glancelot/filmstrip_model.hpp`, `src/app/filmstrip_model.cpp`, `src/app/metadata_keys.cpp`.
- Outside the list, at the lead's request: `tests/b1_followup_opened_ui_tests.cpp` (see "A test that had to change").

## Tests

**Windows,** all with the final product code. The PC was in use, so the times say little.

```text
at 936459d2
step_without_listing_tests   Totals: 50 passed, 0 failed, 1 skipped (measure, on request only), 55 s
b1_followup_opened_ui            Passed  182.84 sec
b1_followup_targets_ui           Passed  120.39 sec
b1_followup_opened_grid_1_ui     Passed  118.90 sec
b1_followup_opened_grid_2_ui     Passed  122.84 sec
b1_followup_opened_preview_1_ui  Passed  111.58 sec
b1_followup_opened_preview_2_ui  Passed  135.89 sec

at f52c15a9 or 76287fde, which differ from 936459d2 only in tests
fs_watch 90, late_baseline 6, meta_roles 132, thumbnail 36, directory_model 20, distinct_names 64 (1 skipped),
cache 15, command_routing 7, tabs_recovery 72, failed_open_ui 94, folder_tree 32: passed, 0 failed
navigation, directory_listing, contract_headers: exit code 0
```

**Linux,** by the lead at `76287fde`: 104 of 105 passed, `step_without_listing_tests` among them. The one failure is the next point.

**A test that had to change.** `b1_followup_opened_ui`, `aPhotoNamedInAFolderJustEnteredIsShown` (a drop of a photo the grid lacks), failed on Linux because the grid already had the photo. On the base, opening a photo made the watcher forget the folder's entries, so a file that had just come was never seen as a change, and the grid missed it. Now the watcher keeps them. The folder read that the base does at this point too finds the file, and the report takes the usual way (`filesInvalidated`). The watcher reads no more than before, and the grid lists once, for a real change. The test now holds the grid's own listing back and still checks that a dropped photo the grid doesn't know is shown and taken. `aFileThatIsOpenedAsItComesIsReported` covers the report.

**`perf_enum`** has one failure, `definitiveOrderDoesNotWaitForIdentityProbes`. Run alone, it fails in the same way on this branch and on the base `bc17add8`, so it isn't from this packet. It passed in the lead's Linux run and passes in the gate; the long temporary path used here is a guess at the cause, not a finding.

### Failing before

The new test program was run against the base (without the tests of functions that the base lacks).

- **Fail on the base:** `aStepListsNothing` in all 13 rows (8 listings instead of 0), `aStepReadsNoFolderForTheWatcher` (194 reads), `whatTheWatcherReportsJoinsTheOrder`, `aWatcherThatSeesNothingIsNoReasonToStayBehind` (large folder), `theEndIsOnlyTheEndIfNothingCame`, `stepsGoOnWhileTheFolderIsListed`, `aListingOfAnotherOrderIsDropped`, `whatThisAppDeletesIsOutAtOnce`, `aFileOfTheFolderOpensWithoutListing`, `closingWaitsOnceForADriveThatHangs`, `aListingThatFailedIsTriedAgain`, `anotherOrderDoesNotWaitForASlowListing`, `eachTabHasItsFolder`.
- **Pass on the base,** because they guard what listing every time gave for free: `whatIsGoneIsPassedOver`, `manyGoneArePassedOver`, both `aNeighbour…` tests, `aChangeBetweenTwoStepsIsNotLost`, `theNextFolderFollows`, `anOrderChosenDuringAStepArrives`, `noKeyIsLostAndNoneCountsTwice`, `aFilterLimitsTheSteps`, `aListingIsTakenAlsoIfAPhotoIsOpenedMeanwhile`, `thePhotoOnScreenFindsItsNewPlace`. The mutations below show that they can fail, except `aChangeBetweenTwoStepsIsNotLost` and `theNextFolderFollows`: **those two have not been shown to fail.** The first passed with the one mutation it was run with, the second was run with none.
- `aFileThatIsOpenedAsItComesIsReported` came later and wasn't run on the base. The mutation that brings back the base's behaviour makes it fail.

### Mutations

Each was switched on by itself in a copy of the code; without one, all 50 tests pass there.

| Broken on purpose | Test that fails |
| --- | --- |
| A step lists again | `aStepListsNothing` |
| A file that is gone counts as there; no limit for many | `whatIsGoneIsPassedOver`, `manyGoneArePassedOver`; `manyGoneAreOneListing` |
| A folder with a photo's name counts as a photo | `aNeighbourThatBecameAFolderIsNoPhoto` |
| An edited neighbour keeps its place | `aNeighbourThatWasWrittenToFindsItsNewPlace` |
| The filter is ignored | `aFilterLimitsTheSteps` |
| The place in the order is off by one | `everyOrderIsTheOneAFreshListingGives` |
| A key press is dropped | `noKeyIsLostAndNoneCountsTwice` |
| The order is never checked | `whatTheWatcherReportsJoinsTheOrder`, `theGridHasTheSameOrder` |
| A stale order, or the folder's event and time of change, is ignored | `aWatcherThatSeesNothingIsNoReasonToStayBehind` |
| No look at the folder at the end | `theEndIsOnlyTheEndIfNothingCame` |
| This app's own deletions are ignored; the deleted photo stays current | `whatThisAppDeletesIsOutAtOnce`; `theDeletedPhotoIsOutAndKeepsItsPlace` |
| A listing that is ready is lost; a failed one isn't repeated | `aListingIsTakenAlsoIfAPhotoIsOpenedMeanwhile`; `aListingThatFailedIsTriedAgain` |
| An older listing, or one in another order, is accepted | `olderResultsReplaceNothing` |
| An order chosen during a step is ignored | `anOrderChosenDuringAStepArrives` |
| Listing on the thread for steps; one thread for listings; two waits at closing | `stepsGoOnWhileTheFolderIsListed`; `anotherOrderDoesNotWaitForASlowListing`; `closingWaitsOnceForADriveThatHangs` |
| Opening a file of the folder lists | `aFileOfTheFolderOpensWithoutListing` |
| The watcher reads the folder at each step; it forgets the entries | `aStepReadsNoFolderForTheWatcher`; `aFileThatIsOpenedAsItComesIsReported` |
| Lists are copied; a shared one is changed; an equal one resets the filmstrip or replaces the known one; a large one is freed on the GUI thread | `theNavigatorHandsOutOneList`; `copiesShareOneList` (2); `olderResultsReplaceNothing`; `aLargeListIsFreedElsewhere` |
| The filmstrip's row is wrong; it isn't told where the photo is after a reset | `whatTheWatcherReportsJoinsTheOrder`; `copiesShareOneList` |

**A repaired test, not run yet.** `aPartialOrderIsCompletedForWhoeverComesLater` covers the `SortKeyLease` repair (note 1 of A2-REVIEW-R3). It passed in every full run here and in the lead's Linux run. With the repair taken out it failed too, but at an earlier line, before there is a lease, so **that failure proves nothing about the repair.** The cause is in the test: it gave the listing 100 ms, and if the third photo's read hadn't begun by then, nobody read it and the test waited in vain. On a busy machine that could also fail without a mutation. The test now waits until that read has begun, and then ends the listing's wait as a key press does. The app isn't affected: a lease that comes later finds the photo still in the queue and has it read. Builds on the PC had ended by then, so the new version is neither compiled nor run.

**Not caught:**

- *A photo edited on screen, in a folder too large to compare:* taking out the check of the photo alone changes nothing on Windows, because the folder's own event has it listed as well. With both taken out, `thePhotoOnScreenFindsItsNewPlace` fails.
- *A listing for a tab or order that was left:* without the generation check, and also without the comparisons of the sort order, nothing goes wrong in `eachTabHasItsFolder` and `aListingOfAnotherOrderIsDropped`. The comparison of the folder and the listing's serial number, taken before it starts, were still in place and refuse it as well; the serial number has its own test (`olderResultsReplaceNothing`). So no test shows that the generation check is needed. Coming back to a tab whose order is older than the listing was not tried.
- *Looking the photo up a second time after a step:* costs a little time and gives the same photo, so no test fails.

Left out: a lost watcher event was tried only as "the event and the folder's time of change are ignored", not as a mutation inside Qt's watcher.

## Still to run

The user has ended builds and tests on the Windows PC (December 25), so these wait for the test machines:

- **Linux:** the tip. Since the run at `76287fde`, only two test programs have changed: `b1_followup_opened_ui` and `step_without_listing`. The second also needs its first compile in this form.
- **Linux, to show that three tests can fail:**
  - `aPartialOrderIsCompletedForWhoeverComesLater`, also some 20 times in a row without a change. Then in `SortKeyLease::SortKeyLease` (`src/app/metadata_keys.cpp`), `if (pass_->queued || pass_->read)` becomes `if (pass_->queued)`; the test has to fail at `complete`.
  - `aChangeBetweenTwoStepsIsNotLost`: `checkOrder()` in `src/app/viewer_controller.cpp` returns at once.
  - `theNextFolderFollows`: in `Navigator::enterFolder` (`src/core/navigation.cpp`), `files.front()` and `files.back()` change places in the line that starts with `if (sortedLanding`.
- **Windows:** the full gate, including `folder_grid` and `fs_watch_budget`, which passed on Linux but were not run on Windows for this packet; and `perf_enum` in a short temporary folder. If the times are to be stated more exactly, also `measure()` on a quiet machine.

## Unverified

- Real network drives, FAT and exFAT cards, and a Linux machine at its watch limit. The tests simulate a watcher that sees nothing, one that can't compare the folder, and listings that hang.
- The filmstrip's picture after the list changes: only the model's signal is tested.
- The times leave out decoding, which this packet doesn't change. All were measured on Windows.

## Open questions for the lead

None.
