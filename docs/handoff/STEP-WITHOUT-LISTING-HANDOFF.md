# STEP-WITHOUT-LISTING handoff

Written for: the lead and the fresh-context reviewer. Implementer: a Claude Code (Opus) subagent. It did not review this packet.

| | |
| --- | --- |
| Branch / PR | `claude/step-without-listing`, PR 123 (draft) |
| Base | `bc17add8c1cc0dc0358b5f927f4221a4e841f683` (integration batch 15). `main` at `e252d4f1` is merged in; it has the same code. |
| Diff without the merge | `git diff e252d4f1 claude/step-without-listing` |
| Reviewed | `b0658cd1`, CHANGES REQUIRED (`docs/verification/STEP-WITHOUT-LISTING-REVIEW.md` on `claude/review-step-without-listing`); `caf7a25f`, APPROVED (`docs/verification/STEP-WITHOUT-LISTING-REVIEW-R2.md` on `claude/review-step-without-listing-r2`); `9ed043c1`, CHANGES REQUIRED (`docs/verification/STEP-WITHOUT-LISTING-REVIEW-R3.md` on `claude/review-step-without-listing-r3`) |
| Code tip | `a548ce1a`; later commits change only this document. It passed a targeted run on the Linux test machine, 11 of 11 programs, and the mutation run (see "Tests"). The changes since `caf7a25f`, which the second review approved, are described in "After the second review" and "After the third review". On Windows, everything since `b0658cd1` is unverified until the gate. |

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

## Fixes for the review

Written by reading only, then passed in the targeted run on the Linux test machine (see "Tests"). "Still to run" lists what is open, above all Windows.

| Finding | Fix | Test |
| --- | --- | --- |
| 1. A listing that breaks off stays the order | A failed order counts as outdated, so the folder is listed again in the background, without waiting for a step. After a failure there is a pause of 0.5, 1, 2, 4, 8 and then 10 s, and never more than one listing at a time. F5, this app's own file operations and the watcher reaching the folder again end the pause. A step at the end of such an order lists the folder itself once, then leaves it to the background; only a step that would leave for the next folder tries once more, if the folder answers. Of two listings that broke off, the longer one stays. | `aListingThatBreaksOffIsDoneAgain`, `aFolderThatCantBeReadIsNotListedAtEveryStep`, `aFolderThatCanBeReadAgainIsNotLeftTooEarly` (these three Linux only), `aListingThatFailedIsTriedAgain` |
| 2. A rename of upper and lower case only loses the place | `adopt()` and `refresh()` compare as `open()` does if the exact name isn't found, and take over the spelling on disk | `aNameThatChangesOnlyItsCaseKeepsItsPlace` (Windows only); `currentCaseOnlyRenameRetainsNavigation` now expects position 1 of 1 |
| 3. A change within one time step | An order whose folder had changed less than 3 s before the listing (`FolderOrder::recent`) is followed by one more listing, 3.2 s later. A folder that keeps changing starts that wait again with each listing, so it gets one extra listing when it has calmed down. If nothing has changed, the new order is taken without a navigation job | `aChangeWithinOneTimeStepIsNotLost`, `aFolderThatHasJustChangedIsListedOnceMore` |
| 4. A doubt about the new folder is lost | The doubt is carried over only if the folder is the same | none: only by reading |
| 5. An incomplete look is reused | The regular look is no longer postponed after an incomplete one | none: only by reading |
| 6. A new photo right behind the current one | Not changed, see "Unverified and known limits" | |
| 7. A folder that is being filled | After a listing there is a pause as long as the listing took, 60 s at most (10 s in `caf7a25f`). So listing takes up at most half of the time as long as one listing takes no more than a minute; beyond that, more | `aFolderThatIsBeingFilledIsListedWithPauses` |
| 8. A test that depends on the machine's speed | `closingWaitsOnceForADriveThatHangs` takes the fastest of up to four closings, and allows 1.9 s. Two separate waits take at least 2 s. The program's time limit is 300 s instead of 120 | |
| 9. CLOUD-FILES | Note for that packet under "Lines for the lead" | |
| 10. `operator[]` copies a shared list | The non-const one is gone. Two lines in `tests/thumbnail_tests.cpp` assign the whole list instead | `aSharedListIsNotCopiedForReading` |
| PR 114 | `nextImage()` keeps "can't be watched" apart from "isn't covered", with the coverage of the folder as a value of its own (`folderCoverage`) | comes with the merge |

Also taken over from the review's probes: `withoutEventsTheRegularLookIsEnough`, `twoWindowsOnOneFolder`, `theLastPhotoIsDeletedInALoop`.

One change goes beyond the findings. The time of change that a step sees now counts like one that the watcher reports. Otherwise, a change during a running listing on a drive without events would have waited for the next step (`aChangeDuringAListingNeedsNoFurtherStep`).

## After the second review

The second review approved `caf7a25f` with notes. These changes follow it. They were first built and run together with the changes after the third review.

| Note | Change | Test |
| --- | --- | --- |
| 1. The pause is too short for very slow listings | After a listing that succeeded, the pause is as long as the listing, up to 60 s | `thePauseBeforeTheNextListing` |
| 2. A failed try's own time doesn't count | After a failure, the pause is the longer of 0.5, 1, 2, 4, 8, 10 s and the time the try took, but never more than 10 s. If an order breaks off during the long pause after a success, the first new try doesn't wait for that pause | the same; `aBrokenFolderDoesNotWaitForTheLongPause` (Linux only) for the last sentence |
| 3. "Loop folder" can begin again too early | Not changed. The cap of 10 s after a failure bounds how long it can happen, see "Unverified and known limits". The case in which the broken listing lacked the photo on screen is gone: the photo now keeps its place | `aPhotoThatABrokenListingMissedKeepsItsPlace` (Linux only) |
| 4. Opening a photo that the broken listing didn't reach | `Navigator::open()` takes the broken order, with the photo added at its place, instead of failing. So the viewer is in the right folder at once, Next opens no photo of the earlier folder, and the background listing brings the rest. A photo that isn't there, or a whole listing that lacks it, still fails as before | `aPhotoThatABrokenListingMissedOpensInItsFolder` (Linux only) |
| 5. A test depends on the order of the file system | `aFolderThatCanBeReadAgainIsNotLeftTooEarly` writes `p0040.jpg` with nine bytes, so it comes last. The test now expects the very next photo of the whole order, not just a later name | |
| 7. A comment in `navigation.hpp` | It says now that each step that would leave a broken folder lists it once more | |

Note 6 (a listing that waits for its pause is forgotten on a change of sorting; only FAT folders of more than 20,000 entries are left) is not changed.

The pause is now a function of its own, `relistPause()` in `navigation.hpp`, so that a test can check it without waiting.

## After the third review

| Finding or note | Change | Test |
| --- | --- | --- |
| Blocking: by date taken or dimensions, the photo on screen moves to the end of a broken order | `takeWith()` keeps the date taken and the dimensions that were known. Time and size are the ones just read | `aBrokenListingLeavesThePhotoAtItsPlace`: date taken, dimensions, size and name, each also reversed; at the start, in the middle, and when the order is reversed at that moment (Linux only) |
| 1. A broken order can still wait up to 60 s | When a listing is dropped because it is older than a broken order, the next one begins at once. Not with `hurryOrder()`, as the review has it: that starts only a listing that is already waiting for its pause, and here there may be none | `aBrokenFolderDoesNotWaitAfterAnOlderListing` (Linux only) |
| 2. The look at the photo can fail | `open()` has just opened the photo, so it takes the broken order also if the look at the file gets no answer. Without its time and size, the photo is last in the orders by those until the whole listing comes. `refresh()` still refuses, and the photo keeps its last known place | `aPhotoThatCanNoLongerBeLookedAtOpensInItsFolder` (Linux only) |
| 3. The first new try after a long pause had no test | A test hook sets that pause to ten minutes, so the test doesn't wait: without the line, the photos never come | `aBrokenFolderDoesNotWaitForTheLongPause` (Linux only) |
| 4. Reports skip the pause while a finished listing waits | The pause is skipped only if no finished listing waits to be taken | none; checked by reading only |
| 5. Opening another photo of a broken folder can shorten the list | Not changed, see "Unverified and known limits" | |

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
9. `push_back` is the only call that changes a `SharedFiles`. It takes a list of its own first if it is shared.
10. A folder that can't be read is tried again for as long as it is open, every 10 s at the slowest. Alternative: giving up after some tries, which would leave a network drive that comes back later at "n of 500" until F5.
11. In "Continue to next folder" mode, a step at the end of a folder that still can't be read to its end goes on to the next folder, after one more try. The base did the same. Alternative: stopping there, which would trap the person in a folder that never reads completely.
12. The extra listing after a recent change costs one background listing for each folder that has changed within the last 3 s. Opening an older folder costs nothing more. A server whose clock is off by more than 3 s isn't recognised.
13. A folder that can be opened but not listed at all (a Linux folder without read permission) now shows its opened photo as 1 of 1 and is tried again in the background. Before, the viewer kept the earlier folder's position.

14. A photo that could be opened is shown in its folder even if the look at the file then gets no answer. Alternative: refusing it, which would leave Next in the earlier folder.
15. `ControllerTestHooks` has `orderRestMs`, the pause after a listing that succeeded. It is compiled only into the test build of the controller, like the hook beside it. Alternative: a test that waits for eight seconds of real time.

## Lines for the lead

Root `CMakeLists.txt`, after `include(cmake/MetaRolesTests.cmake)`:

```cmake
  include(cmake/StepWithoutListingTests.cmake) # STEP-WITHOUT-LISTING
```

**First commit.** `3b2795b2` doesn't compile by itself: `src/core/navigation.cpp` still calls `.data()` on the list there. The next commit, `7fbd7fa2`, fixes that. Mending it would take a force-push, so it stays; a bisect has to skip it.

**Other packets in flight** (compared with their pushed branches earlier on December 25): `claude/b2-slim-b2`, `claude/dialog-frame`, `claude/animation-stream`, `claude/rating-badge` and `claude/about-page` touch none of these files. `claude/long-paths-2` (PR 114) changes `src/app/fs_monitor.hpp`, `src/app/viewer_controller.cpp` and `src/core/navigation.cpp`. Whichever comes second:

- In `nextImage()` in `fs_monitor.hpp`, `const bool canBeWatched=true;` becomes `const bool canBeWatched=watchable(latest.image);`. That merges without a conflict, so it is easy to miss.
- In `entries()` in `src/core/navigation.cpp` there is a conflict. Keep `needsOtherForm(directory)` from there and the `failed ? none : skip_permission_denied` iterator from here.

**CLOUD-FILES** has to change `lookAt()` in `src/core/navigation.cpp` together with `isLink()`. It repeats that function's rule for reparse points. If only `isLink()` accepts cloud files, every step takes them as gone and passes over them.

## Files

`git diff --name-only e252d4f1 claude/step-without-listing` against the grant:

- Granted at first: `cmake/StepWithoutListingTests.cmake`, `include/glancelot/navigation.hpp`, `src/app/fs_monitor.hpp`, `src/app/viewer_controller.cpp`, `src/core/navigation.cpp`, `tests/step_without_listing_tests.cpp`, this document.
- Granted later by the lead: `include/glancelot/contracts.hpp`, `include/glancelot/filmstrip_model.hpp`, `src/app/filmstrip_model.cpp`, `src/app/metadata_keys.cpp`.
- For the review's fixes, named or implied by the lead's list: `tests/fs_watch_tests.cpp` (one check, finding 2) and `tests/thumbnail_tests.cpp` (two lines, finding 10).
- Outside the list, at the lead's request: `tests/b1_followup_opened_ui_tests.cpp` (see "A test that had to change").

## Tests

**Targeted run on the Linux test machine** at `a548ce1a`, with all fixes: 11 of 11 programs passed.

```text
1/9 Test #95: meta_roles_ui ....................   Passed    7.73 sec
2/9 Test  #8: thumbnails .......................   Passed    4.20 sec
3/9 Test #26: fs_watch_ui ......................   Passed    2.66 sec
4/9 Test  #4: directory_listing ................   Passed    1.65 sec
5/9 Test  #3: navigation .......................   Passed    0.17 sec
6/9 Test #96: step_without_listing .............   Passed   66.84 sec
7/9 Test #60: b1_followup_opened_ui ............   Passed   71.60 sec
8/9 Test #45: tabs_recovery ....................   Passed   55.41 sec
9/9 Test #87: failed_open_ui ...................   Passed  191.17 sec
100% tests passed, 0 tests failed out of 9
1/2 Test #23: fs_watch .........................   Passed   77.82 sec
2/2 Test #94: meta_roles .......................   Passed   16.87 sec
100% tests passed, 0 tests failed out of 2
```

At `caf7a25f`, with the fixes for the first review only, 9 of 9 had passed.

**Mutations of the changes after the second and third review,** on the Linux test machine at `a548ce1a`. Each has one thing taken away. All failed as they should, at the check meant for it. The whole test program passed in the same build with nothing taken away (70 s).

| Taken away | Test that failed |
| --- | --- |
| `open()` takes a broken order | `aPhotoThatABrokenListingMissedOpensInItsFolder` |
| `refresh()` keeps the photo in a broken order | `aPhotoThatABrokenListingMissedKeepsItsPlace` |
| The 60 s after a success (10 s as before); the time of a failed try | `thePauseBeforeTheNextListing` (twice) |
| The last try before leaving a folder | `aFolderThatCanBeReadAgainIsNotLeftTooEarly` |
| The known date taken and dimensions | `aBrokenListingLeavesThePhotoAtItsPlace`, the four rows for these keys |
| The size of the photo that is added | the same, the two rows by size |
| The first new try skips the long pause | `aBrokenFolderDoesNotWaitForTheLongPause` |
| The next listing begins at once after an older one was dropped | `aBrokenFolderDoesNotWaitAfterAnOlderListing` |
| `open()` accepts a photo that gives no answer | `aPhotoThatCanNoLongerBeLookedAtOpensInItsFolder` |

The rows of `aBrokenListingLeavesThePhotoAtItsPlace` failed at their first check, the step back from the first photo. So the checks behind it (a photo in the middle, and the reversal) pass, but weren't seen to fail. The rows by name didn't fail with either mutation, because a name needs no key.

For note 5 of the second review, the broken listing returned only `p0020.jpg` and `p0037.jpg`: with one byte in `p0040.jpg` the test failed, with nine it passed.

**Mutations of the fixes,** by the second reviewer at `caf7a25f`: all 14 were caught, among them the three that were still open here (`aPartialOrderIsCompletedForWhoeverComesLater`, `aChangeBetweenTwoStepsIsNotLost`, `theNextFolderFollows`). The table is in the second review.

**The results from here on are older and don't include the fixes for the first review.**

**Windows,** all with the product code of `269f7c87`. The PC was in use, so the times say little.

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
- **Pass on the base,** because they guard what listing every time gave for free: `whatIsGoneIsPassedOver`, `manyGoneArePassedOver`, both `aNeighbour…` tests, `aChangeBetweenTwoStepsIsNotLost`, `theNextFolderFollows`, `anOrderChosenDuringAStepArrives`, `noKeyIsLostAndNoneCountsTwice`, `aFilterLimitsTheSteps`, `aListingIsTakenAlsoIfAPhotoIsOpenedMeanwhile`, `thePhotoOnScreenFindsItsNewPlace`. The mutations below show that they can fail, except `aChangeBetweenTwoStepsIsNotLost` and `theNextFolderFollows`: the second review has since shown that for both.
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

**A repaired test.** `aPartialOrderIsCompletedForWhoeverComesLater` covers the `SortKeyLease` repair (note 1 of A2-REVIEW-R3). It passed in every full run here and in the lead's Linux run. With the repair taken out it failed too, but at an earlier line, before there is a lease, so **that failure proves nothing about the repair.** The cause is in the test: it gave the listing 100 ms, and if the third photo's read hadn't begun by then, nobody read it and the test waited in vain. On a busy machine that could also fail without a mutation. The test now waits until that read has begun, and then ends the listing's wait as a key press does. The app isn't affected: a lease that comes later finds the photo still in the queue and has it read. Builds on the PC had ended by then, so the new version has not run on Windows. It passed in the targeted run on the Linux test machine, and the second review showed that it fails at `complete` without the repair.

**Not caught:**

- *A photo edited on screen, in a folder too large to compare:* taking out the check of the photo alone changes nothing on Windows, because the folder's own event has it listed as well. With both taken out, `thePhotoOnScreenFindsItsNewPlace` fails.
- *A listing for a tab or order that was left:* without the generation check, and also without the comparisons of the sort order, nothing goes wrong in `eachTabHasItsFolder` and `aListingOfAnotherOrderIsDropped`. The comparison of the folder and the listing's serial number, taken before it starts, were still in place and refuse it as well; the serial number has its own test (`olderResultsReplaceNothing`). So no test shows that the generation check is needed. Coming back to a tab whose order is older than the listing was not tried.
- *Looking the photo up a second time after a step:* costs a little time and gives the same photo, so no test fails.

Left out: a lost watcher event was tried only as "the event and the folder's time of change are ignored", not as a mutation inside Qt's watcher.

## Still to run

The user has ended builds and tests on the Windows PC (December 25), so these wait for the Windows test machine. The lead has the patches and the exact commands.

- **Windows:** `step_without_listing`, `fs_watch`, `navigation` and `thumbnails` at the tip. Then `aNameThatChangesOnlyItsCaseKeepsItsPlace` and `currentCaseOnlyRenameRetainsNavigation` with `indexOfRenamed` replaced by `indexOf` in `adopt()`: the first has to fail. The second goes through the watcher, so it may take the new spelling in another way; if it passes, it doesn't cover `adopt()`.
- **Windows:** the full gate, including `folder_grid` and `fs_watch_budget`, which passed on Linux but were not run on Windows for this packet; and `perf_enum` in a short temporary folder. If the times are to be stated more exactly, also `measure()` on a quiet machine.

## Unverified and known limits

- On Windows, the fixes for all three reviews are neither compiled nor run until the test machine or the gate has done it. The tests that break a listing off run on Linux only, so on Windows those paths are compiled but not tested. Not run yet at all: `aNameThatChangesOnlyItsCaseKeepsItsPlace`, which only runs on Windows.
- A new photo that sorts right behind the current one is passed over by the first step if nobody has reported it yet. A step only looks at the neighbour it knows. The listing that follows puts the photo behind the person; Previous reaches it. This follows from what the packet is for.
- In "Loop folder" mode, Next can go from the end of a broken order to the first photo although the drive is back, until the background listing has the rest. That takes at most 10 s and the time of one listing, plus what is left of a listing that was already running. "Stop" says for as long that the folder ends. One more try at each end would close it, but would have the person wait for a listing there each time while the folder can't be read.
- A photo whose date taken or dimensions aren't known yet is last in those orders until a whole listing comes: one that was just opened, or the one on screen after a change from another order.
- If the drive is gone so far that the photo can't be opened at all, `open()` still fails and the viewer keeps the earlier folder's position, as on the base.
- Opening another photo of a broken folder lists the folder again. If that breaks off sooner than before, the list gets shorter ("150 of 300" can become "1 of 1") until the background listing has the rest. The photo itself is right.
- A jump into a neighbouring folder whose listing breaks off before the photo it lands on doesn't happen, and the viewer stays where it is. The next try can work.
- Real network drives, FAT and exFAT cards, and a Linux machine at its watch limit. The tests simulate a watcher that sees nothing, one that can't compare the folder, and listings that hang.
- The filmstrip's picture after the list changes: only the model's signal is tested.
- The times leave out decoding, which this packet doesn't change. All were measured on Windows.

## Open questions for the lead

None.
