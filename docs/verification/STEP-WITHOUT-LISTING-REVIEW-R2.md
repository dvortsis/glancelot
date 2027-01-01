# STEP-WITHOUT-LISTING review, round 2: PR 123

**Verdict: APPROVED**

- **Reviewer:** a fresh-context Opus subagent. I implemented none of this packet and did not write the first review.
- **Reviewed:** `git diff b0658cd1f3de0d1007da0bfc6741f9ab0774cf6b caf7a25fc72244671269c49bc9681c3cf1cbcc26` on `claude/step-without-listing`, 10 files. The branch has one later commit, `6b8155f6`. I checked that it changes only the handoff, so this verdict covers it too.
- **How:** reading, and runs on the Linux test machine. By the user's rule nothing was built or run on the Windows PC.

## Blocking findings

None.

## The findings of round 1

| Finding | Result |
| --- | --- |
| 1. A listing that breaks off stays the order | Fixed. A failed order counts as outdated, and a listing that fails is repeated by itself after 0.5, 1, 2, 4, 8 and then 10 s. The new listing finds the photo on screen again, also when the broken one had lost it |
| 2. A rename of upper and lower case only | Fixed by reading: `adopt()` and `refresh()` find the photo under the new spelling and take it over. The test runs only on Windows, so this is **unverified until the Windows gate** |
| 3. A change within one time step | Fixed. A folder that changed less than 3 s before its listing is listed once more 3.2 s later |
| 4. A doubt about the new folder is overwritten | Fixed by reading |
| 5. An incomplete look is reused | Fixed by reading: the regular look is no longer postponed after one |
| 7. A folder that is being filled | Fixed for listings of up to 10 s, see note 1 |
| 8. The closing test and the time limit | Fixed |
| 10. `operator[]` that copies | Gone |

Finding 6 is described in the handoff as a limit of the packet, and finding 9 is a line for CLOUD-FILES. Both are right.

## The questions of the brief

**1. Can a photo be missed, passed over or shown twice?**

- **The listing breaks off and comes back:** the rest appears without a step. Notes 3 and 4 name what remains.
- **The drive disappears and returns:** the step that finds it gone takes an empty, failed order, and the count reads 0. The background listing brings the photos and the place back. The watcher reaching the folder again ends the pause.
- **A folder that is being filled:** nothing is lost. Each change seen during a listing leads to one more. The first step can still pass over a photo that has just arrived right behind the current one (finding 6).
- **Coarse times:** covered by the extra listing. A server whose clock is off by more than 3 s isn't, as the handoff says.
- **A stale result:** I found no way for one to replace a newer selection. A listing is dropped if its folder, order or serial number no longer fits, and `nav` is changed on the interface thread only while no navigation job runs or waits.

**2. Speed**

- **Interface thread:** no listing and no file access. An unchanged listing is taken there directly, which is a comparison of pointers.
- **Steps:** a normal step never waits for a listing. On the navigation thread, a step does list the folder at the end of a folder that has changed or broke off, when 32 or more photos are gone, when the folder can't be reached, and once more before it leaves a broken folder. The window stays usable. The base listed at every step.
- **A drive that hangs:** only one background listing of a folder runs at a time, on a thread of its own, so the tries don't pile up.
- **Closing:** at most one second for both worker pools together, plus the 250 ms for the watcher. The repeated tries make it more likely that one hangs at that moment, but it stays at that second.
- **The repeated listing:** see notes 1 and 2.

**3. The last commit**

- `noteStep()` runs before `checkOrder()` compares, and before an unchanged order is adopted. A change that a step saw during a listing therefore asks for one more. It can't loop: `askedStamp` allows one listing for each time of change.
- One more try before leaving a broken folder: right, and limited to one per step. It happens only in "Continue to next folder" mode, see note 3.

**4. The tests:** all 14 mutations were caught (see "What ran"). The fixes of findings 4 and 5 have no test. The new tests also passed three times beside twice as many busy loops as processors. Fixed waits are only where nothing may happen, or simulate the slow drive, and are marked. One test depends on the order in which the file system lists, see note 5.

**5. The merge with PR 114:** see below.

## Notes, not blocking

1. **The pause is too short for very slow listings** (`src/app/viewer_controller.cpp`, `refreshOrder()`). It is as long as the listing, but 10 s at most. A folder of 100,000 photos on a slow network drive that takes 60 s to list, and that keeps changing, is therefore listed about 86 % of the time, not "at most about half" as the handoff says. Raising the limit for listings that succeed to about 60 s keeps the promise. F5 and the app's own changes don't wait for it.
2. **After a failure the pause doesn't look at how long the try took.** A try that fails after 30 s is repeated after 0.5 s, then 1 s, and so on. `max(pause, time taken)` would treat a slow drive better.
3. **"Loop folder" can begin again too early** (`src/core/navigation.cpp`, `maybeMore` in `stepKnown()`). At the end of a broken order that a step has tried in vain, the next step goes to the first photo, even if the drive is back by now. In "Stop" mode it says that the folder ends. The background listing corrects the count within 10 s. The extra try that "Continue" mode has could apply here too. Confirmed with a probe: drive back, 41 photos in the folder, and Next went from `p0032.jpg` 19/19 to `p0000.jpg` 1/19. The same happens if the broken listing lacks the photo on screen after a change of sorting: its place is then taken to be the end.
4. **Opening a photo that the broken listing didn't reach** (`Navigator::open()`). It fails, and `nav` keeps the folder from before or none, so no background listing is asked for the new folder. The photo shows, but its position doesn't, and Next goes on in the earlier folder. F5 repairs it, by reading. **The base has the same gap,** also by reading: its `scan()` falls back in the same way, and its refresh lists the earlier folder. So it is not from this packet. `open()` could add the photo to the failed order, and the repeated listing would do the rest. Worth a row of its own. Confirmed with a probe: 12 s after the drive came back, the position was still 2/5 of the earlier folder, and Next opened that folder's `p0002.jpg`.
5. **`aFolderThatCanBeReadAgainIsNotLeftTooEarly` depends on the order of the file system. Please fix it with the next push.** It writes `p0040.jpg` "so that there is a next photo in any case", but with one byte, and the order is by size, so that photo comes among the first. If the 18 or 19 photos read before the break include both `p0020.jpg` and `p0037.jpg`, the steps end at `p0037.jpg`, which is the last photo of the whole folder, and the test fails although the app is right. On a file system that lists by hash, that is roughly one case in five, and then always on that machine. Writing it with nine bytes makes it the last one in any case. It passed on both file systems tried here, the container's own and tmpfs.
6. **A listing that waits for its pause is forgotten on a change of sorting.** `wanted` in the navigation job's end is `orderBusy||freshOrder`, without `orderDue.isActive()`. The new order is a listing of its own, and what the watcher reports meanwhile is dealt with afterwards or shows in the folder's time. Only a folder on FAT with more than 20,000 entries is left. Adding `||orderDue.isActive()` closes it.
7. **At the end of a broken folder with no next folder,** "Continue" mode lists the folder at every further key press. `navigation.hpp` says "only once for a folder that can't be read". The base did the same, and only the navigation thread waits.

## The merge with PR 114 (`claude/long-paths-2`, `023fe9a2`)

Checked with `git merge-tree`. There is one conflict, and one line that merges silently but wrongly.

1. **`src/app/fs_monitor.hpp`, `nextImage()`: no conflict, must be changed by hand.** The rule is in this file; `viewer_controller.cpp` has no line of it and needs no change.

   ```cpp
   const bool canBeWatched=watchable(latest.image);
   ```

   It replaces `const bool canBeWatched=true;`. The two lines that use it stay as they are:

   ```cpp
   if(nativeEnabled&&canBeWatched&&!watcher.files().contains(latest.image))watcher.addPath(latest.image);
   result.coverage=folderCoverage&&!image.directory&&(!canBeWatched||registered.contains(latest.image));
   ```

   `folderCoverage` is right after the merge without a change, because `wanted.removeIf(...)` from PR 114 stands before the loop that computes it. Linux can't show a mistake here: every ordinary path is watchable there. Without the change, a photo with a path of 260 characters or more reports "Folder monitoring is degraded" at each step on Windows.

2. **`src/core/navigation.cpp`, `entries()`: the conflict.** The merged lines are:

   ```cpp
   const bool otherForm = detail::needsOtherForm(directory);
   // Whoever asks for `failed` wants to tell a folder that can't be read from an empty one.
   fs::directory_iterator it(detail::systemPath(directory), failed ? fs::directory_options::none : fs::directory_options::skip_permission_denied, ec), end;
   ```

3. **`SharedFiles::operator[]`: nothing to change by hand.** PR 114 still has `snapshot.files[0]="photos/replaced.png";` and the `std::swap` in `tests/thumbnail_tests.cpp`, but it never touched them, so the merge takes this packet's lines:

   ```cpp
   snapshot.files={"photos/replaced.png","photos/b.png","photos/c.png"};
   snapshot.files={"photos/b.png","photos/replaced.png","photos/c.png"};
   ```

   No other line of the merged tree writes through `files[...]`. If one is resolved the wrong way, it doesn't compile.

`origin/main` (`aa60bcec`) and `lead/integrate-16` (`7e9ba095`) merge without a conflict.

## What ran

All on the Linux test machine, on `caf7a25f` with the packet's `include` line.

**The lead's targeted run:** 9 of 9 programs passed (`navigation`, `directory_listing`, `thumbnails`, `fs_watch`, `fs_watch_ui`, `b1_followup_opened_ui`, `meta_roles`, `meta_roles_ui`, `step_without_listing`), 245.71 s.

**Mutations,** each switched on by itself, with only the test that has to notice it. All 14 were caught, each at the check that is about it:

| Taken away | Test that failed | Message |
| --- | --- | --- |
| A failed order counts as outdated | `aListingThatBreaksOffIsDoneAgain` | 19 photos, not 40 |
| A failed listing is repeated by itself | `aListingThatFailedIsTriedAgain` | `2/6`, not `2/7` |
| `isRecent()` | `aChangeWithinOneTimeStepIsNotLost`, `aFolderThatHasJustChangedIsListedOnceMore` | 10 photos, not 11; no second listing |
| The pause after a listing | `aFolderThatIsBeingFilledIsListedWithPauses` | 10 in 4062 ms |
| The pause after a failure | `aFolderThatCantBeReadIsNotListedAtEveryStep` (both rows) | 530 in 4577 ms, 583 in 4602 ms |
| A step at the end tries only once | the same (`stop`) | 48 in 4571 ms |
| The longer of two broken listings stays | the same (both rows) | no photos left |
| The last try before leaving the folder | `aFolderThatCanBeReadAgainIsNotLeftTooEarly` | 19 photos, not 41 |
| `noteStep()` | `aChangeDuringAListingNeedsNoFurtherStep` | 5 photos, not 6 |
| An unchanged listing is taken without a job | `aFolderThatHasJustChangedIsListedOnceMore` | `!viewer.navigating()` is false |
| One second for both pools | `closingWaitsOnceForADriveThatHangs` | 2000 ms |
| `checkOrder()` | `aChangeBetweenTwoStepsIsNotLost` | 30 photos, not 31 |
| The right end of the next folder | `theNextFolderFollows` | `p0002.jpg`, not `p0000.jpg` |
| The `SortKeyLease` repair | `aPartialOrderIsCompletedForWhoeverComesLater` | `complete` is 0, not 1 |

The last three were still open from round 1 (its runs 2 to 4).

**Without a mutation:**

```text
stepr2_shm    the whole program on tmpfs   62 passed, 1 failed, 2 skipped   (the failure is my probe for note 3)
stepr2_load   ten new or repaired tests, three times under load             Passed   97.28 sec
```

**Probes** for notes 3 and 4: both failed, as described there.

```text
probe: p0032.jpg 19/19 -> p0000.jpg 1/19
probe: p0020.jpg 0/0 | later p0020.jpg 0/0 | Next p0020.jpg 0/0
probe: p0020.jpg 2/5 | later p0020.jpg 2/5 | Next p0002.jpg 3/5 in the EARLIER folder
```

## Unverified until the Windows gate

- `aNameThatChangesOnlyItsCaseKeepsItsPlace` and `currentCaseOnlyRenameRetainsNavigation`, and with them finding 2.
- That everything compiles with MSVC, and the time of change and the clock on Windows (`isRecent()`).
- Real network drives, FAT and exFAT cards. The tests simulate them.
- Findings 4 and 5 have no test, on any system.
