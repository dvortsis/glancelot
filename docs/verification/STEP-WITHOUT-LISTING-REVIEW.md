# STEP-WITHOUT-LISTING review: PR 123

**Verdict: CHANGES REQUIRED.** Two findings block, both found by reading: photos can stay missing after a listing that broke off, and on Windows a rename that changes only upper and lower case loses the photo's place. Nothing was compiled or run for this review.

- **Reviewer:** a fresh-context Opus subagent. I implemented none of this packet.
- **Reviewed:** `git diff e252d4f1 b0658cd1f3de0d1007da0bfc6741f9ab0774cf6b` on `claude/step-without-listing`, 12 files.
- **How:** reading only, in a detached worktree at the head, plus `git merge-tree`. By the user's rule nothing is built or run on the Windows PC. The runs are listed below and are open.

## Blocking

### 1. A listing that breaks off halfway stays the order

`src/core/navigation.cpp:466` (`open`), `:696` (`refresh`), `include/glancelot/navigation.hpp:118` (`orderStale`), `src/app/viewer_controller.cpp` (`checkOrder`)

`listFolder()` marks an order as `failed` when reading the folder ends in an error, and keeps the files read so far. `adopt()` and `openKnown()` refuse such an order, but `open()`, `refresh()` (sort change, end of folder, many files gone) and `enterFolder()` take it. After that nothing asks for another listing: `orderStale()` looks at `stale_` and `amended` only, and the folder's time of change equals the order's stamp.

**Failure:** a folder of 3,000 photos on a network drive is opened or sorted, and the connection drops for a moment after 500 entries. The drive comes back. The viewer says "n of 500" and stepping ends at the 500th photo, until something changes in the folder or the person presses F5. On the base the next step listed the folder again.

**Fix:** let `orderStale()` also be true for a failed order. `checkOrder()` then asks once per serial number, and a background listing that fails again is retried at the next step or report, as now. Needs a test (probe `probeAListingThatBreaksOffIsDoneAgain`).

### 2. Windows: a rename that changes only upper and lower case loses the photo's place

`src/core/navigation.cpp:599` (`openKnown`), `:630` (`adopt`), `:373` (`indexOf`)

1. The photo on screen is renamed from `photo.jpg` to `PHOTO.jpg`, in the app or by another program. The controller opens the new name.
2. `openKnown()` doesn't find that spelling, finds the entry by a comparison that ignores case, and makes the **old** spelling current.
3. The background listing brings the new spelling. `adopt()` looks for `current` with an exact comparison, finds nothing, and sets the row to -1.

**Failure:** the position reads 0 of N, the filmstrip marks no photo, and Previous can land on the same photo. It stays so until the person steps, presses F5 or opens a photo. The base listed the folder again in `open()` and took the spelling on disk. `currentCaseOnlyRenameRetainsNavigation` in `tests/fs_watch_tests.cpp` can't catch it, because it checks `currentIndex()>=0`, which is always true.

**Fix:** when the exact name isn't found, `adopt()` and `refresh()` compare as `open()` does (`sameComponent`), and `take()` then sets the spelling on disk. Needs a test (probe `probeANameThatChangesOnlyItsCaseKeepsItsPlace`), and the old test should expect 1.

## Should be fixed in the same round

### 3. A change within one time step of the folder can be lost

`src/app/viewer_controller.cpp` (`noteFolder`, `checkOrder`), `src/core/navigation.cpp:324`

If a photo arrives after the listing and before the watcher's first look, the watcher has nothing to compare it with, so only the folder's time of change can tell. If that time didn't move, nothing does. The base found the photo at the next step.

- **Where:** 1 to 2 s steps, such as FAT and exFAT cards on Linux and some network servers; a few milliseconds on ext4. Decision 1 of the handoff covers only file systems whose change time is 0, which is Windows with FAT.
- **How likely:** low. The last file of a running copy has to fall into that gap. On a slow network drive the gap lasts as long as the first look, which can be seconds.
- **The same gap** exists for folders of more than 20,000 entries on a drive without events, at any time, because the watcher doesn't compare those.

**Fix:** if the stamp was less than about 3 s old when the listing began, one more listing is due when the folder is first watched, as for FAT.

## Not blocking

4. **A doubt can be overwritten.** When another folder is taken while the old one is still being listed, `orderDoubt` is set to the old folder (after `dropOrderRefresh()` in `submitNavigation`). A doubt about the new folder that came in meanwhile is lost. This matters for FAT on Windows and folders too large to compare. Set it only if the folder is the same.
5. **An incomplete look at the folder is reused.** `Monitor::nextImage()` (`src/app/fs_monitor.hpp:476`) also passes on a look that was cut short because the folder was changing. "Folder monitoring could not obtain a complete snapshot" can then stay for up to 10 s of steady stepping. The base looked again at each step. Not postponing the regular look while the last one is incomplete would do.
6. **A new photo right after the current one is passed over** by the first step if the watcher hasn't reported it yet. The next listing puts it behind the person. This follows from the packet's outcome ("check only the neighbour"), but the handoff doesn't say so.
7. **Large folders that are being filled** are listed in the background again and again, one listing at a time. The base did so only while stepping. Worth a look at 100,000 files.
8. **`closingWaitsOnceForADriveThatHangs`** expects less than 1,800 ms, of which up to 1,250 ms are planned waits. A loaded machine can break it. The program's `TIMEOUT` of 120 s is about twice its run time of 55 s.
9. **CLOUD-FILES has to change `lookAt()` too.** It repeats the rule of `isLink()` for reparse points. If only `isLink()` learns to accept cloud files, every step will take them as gone and pass over them.
10. **`SharedFiles::operator[]` that isn't const copies the whole list** if it is shared, also on `viewer.snapshot().files[i]`. No product code does this today.

## The questions of the brief

| Question | Result by reading |
| --- | --- |
| Order against the grid's | The place of a changed file is found with the comparison that sorts the listing. Ties, missing values, both directions and names agree. Late sort keys lead to a new listing, and the photo stays |
| Gone, replaced by a folder, filtered out, wrap-around, first and last | Same results as the base's `step()`. A deleted photo keeps its place also under a filter, which is better than the base |
| Generation check on background listings | **No wrong photo without it.** Coming back to a tab always lists afresh, so an older listing has a lower serial number and is refused. A result with a higher number did begin later and may be used. The check still does something: without it, the end of a dropped listing marks the running one as ended, two can run at once, and the older can replace the newer before it is taken. Keep it; a surviving mutation is acceptable |
| `aChangeBetweenTwoStepsIsNotLost` | Should fail if `checkOrder()` does nothing (run 3) |
| Interface thread | No listing and no file access per step. The look at the neighbour and at the folder run on the navigation thread |
| A drive that hangs | A step waits for up to two system calls there. The window stays usable and up to 32 key presses wait. Opening another photo also waits, as on the base |
| Linux at its watch limit | The regular look goes on every 2 to 30 s and compares up to 20,000 entries; each step checks the folder's time |
| Memory | Orders are not kept per tab. At most about three exist: the known one, one waiting, one being listed. The base copied the list for every job |
| Lifetime of `SharedFiles` | Sound as used: shared lists don't change, and the thread that frees one owns nothing else |
| Watcher keeps its knowledge | The baseline is kept only for the same folder, and is replaced when a report has been dealt with. Grid and thumbnails hear of changes that the base missed; I found no repeated reports |
| `SortKeyLease` | The repair is right, and `complete` can't be called twice for one read |
| The changed drop test | Still checks what it is for |
| The test never compiled | I expect it to compile with GCC and MSVC. `SortKeyScope` has a user-provided default constructor, so the `const` object is allowed. The third read implies that the wait has begun, so `endSortKeyWait()` can't come too early. If a check fails early, the future ends before the gate goes |

## Merging

- **`lead/integrate-16` (`456c1878`):** no conflict, and no use of the changed types in its files. Root `CMakeLists.txt` still needs the packet's `include` line.
- **`claude/long-paths-2` (`023fe9a2`):** one conflict, in `entries()` in `src/core/navigation.cpp`. Keep `needsOtherForm(directory)` from there and the `failed ? none : skip_permission_denied` iterator from here.
- **Whoever lands second also changes `nextImage()`**, which merges without a conflict but wrongly. `watchable()` before `addPath()` is not enough. A photo that can't be watched must not count against `coverage`, and neither must a folder or parent that can't be watched. Otherwise each step in a long path reports "Folder monitoring is degraded" until the next full look. `covered` must stay false there, because it also postpones that look. So `nextImage()` needs a second value: the coverage of the folder without the photo, with unwatchable paths left out, as the full look has it.

## Still to run

The probe and mutation patches are with the lead. Each applies to `b0658cd1` by itself; the probes and mutations need the `include` line too.

| # | Where | What | Expected |
| --- | --- | --- | --- |
| 1 | Linux | Compile; all of `step_without_listing_tests`, `b1_followup_opened_ui`, `fs_watch`, `meta_roles`, `navigation` | pass |
| 2 | Linux | `aPartialOrderIsCompletedForWhoeverComesLater`, 20 times; then with `if (pass_->queued)` only | pass; fails at `complete` |
| 3 | Linux | `aChangeBetweenTwoStepsIsNotLost` with `checkOrder()` switched off | fails at the count |
| 4 | Linux | `theNextFolderFollows` with the two ends swapped | fails |
| 5 | Linux | `eachTabHasItsFolder`, `aListingOfAnotherOrderIsDropped`, `olderResultsReplaceNothing` without the generation check | pass |
| 6 | Linux | `probeAListingThatBreaksOffIsDoneAgain` | **fails** (finding 1) |
| 7 | Linux | `probeAChangeWithinOneTimeStepIsNotLost` | **fails** (finding 3) |
| 8 | Linux | `probeWithoutEventsTheRegularLookIsEnough`, `probeTwoWindowsOnOneFolder`, `probeTheLastPhotoIsDeletedInALoop` | pass |
| 9 | Windows | `probeANameThatChangesOnlyItsCaseKeepsItsPlace` | **fails** with 0/5 (finding 2) |
| 10 | Windows | The full gate, with `folder_grid`, `fs_watch_budget`, and `perf_enum` in a short temporary folder | pass |

## Unverified

- Every finding and every expected result above: they come from reading.
- The handoff's times, test results and mutations. I ran none of them again.
- Real network drives, FAT and exFAT cards, a real watch limit, and memory at 100,000 photos.
- The filmstrip's picture after the list changes.
