# Review, round 3: the watcher and large folders (C2B)

**Verdict: CHANGES REQUIRED.** One blocking point: a folder that couldn't be reached is asked about again after up to five minutes instead of 30 seconds. The rest of the fix holds. By reading, and from the logs of the runs; nothing was built or run for this review.

| | |
|---|---|
| Reviewed | `git diff 48e627e73f485815dc089282bc39fb83f7f47c32 58ce181f6150defefe56bc8471e46dadc2156ecb` of `claude/marks-portions` (PR 204). The app's code is that of `ed580473cfd9bb9ab22db1500d4b8a9e729995e0`; after that only tests and the handoff changed |
| Before | `MARKS-PORTIONS-REVIEW-R2.md` on `claude/review-marks-portions-r2` |
| Compiled | Linux: this head's code and tests, at `b5c4b851`. Windows: the same app code, at `d749caff`, with the earlier versions of `marks_portions` and `mark_filter_ui` |
| Trial merges | No conflict with `main` (`29b209a3`), `lead/integrate-27` (`64738daf`) or `claude/marks-waiting` (`83e16388`, PR 206) |

## Blocking

**1. A folder that is away is looked at again too late** (`src/app/fs_monitor.hpp:244`).

`if(!current->complete)retryDelay=std::max(retryDelay,std::min<qint64>(300000,(lastProbe-now)*10));` is meant for a large folder on a slow drive. But a look is also incomplete when the folder can't be reached, whatever its size, and then the time that it took is the system's network timeout.

- Scenario: a folder on a network share is open, and the share goes away. The look needs 30 s to fail. The next one comes 300 s later; before this change it came after 30 s at most. The share is back after one minute. Nothing is watched any more, so no event shortens the wait.
- For the person: `lookedReach` changes only with a real look (`noteFolder()`), and `followFolder()` goes by it. So "It opens by itself when the folder is back" and "The message goes by itself" (E4) come up to five minutes late. "Try again" still works at once.
- No run shows it. In `recovery_ux` the rows with a share are skipped on Windows, and elsewhere the look fails at once. They allow 45 s for the return, which fits the earlier 30 s.
- Decision 11 in the handoff speaks only of slow looks, not of failed ones.

The longer wait should apply only when the look ended at its limit of files or bytes. `readable` alone isn't quite enough: a share that goes in the middle of a listing still has `revision.known`. A flag in `Snapshot`, set at the two places in `snapshot()` where the limit ends it, says it exactly and also helps with point 2. For the test, the wait can be a small function of its own (time taken, at the limit or not, last wait), so that no test has to wait.

## Not blocking

2. **Marks that are written while a small folder is looked at cost the decoded photos.** A sidecar that is written during a look changes the folder's time, so the look is incomplete. The next complete one is then `Seen`, because `last->complete!=current->complete` (`fs_monitor.hpp:188`). With that, `reconcileObservation()` leaves out `onlySidecars()` and runs `cache.clear()`, lists the folder again and reads its marks again. Before, this second look was compared with the last complete one and led only to `sidecarsChanged()`. Nothing is wrong on screen, but going back to a photo that was just shown decodes it again, and so does the first photo of the next folder. The longer a look takes, the more often it happens, so most in folders of some thousand photos while somebody marks quickly. With the flag of point 1: after an incomplete look that did not end at the limit, a complete one needs no `Seen` if there is an accepted complete one to compare with. I recommend to fix it in the same change.
3. **The checksum on Windows sees a little less than two complete looks.** It has what the folder's listing says, and NTFS brings that up to date when a file is closed, and only under the name by which it was opened. A file that is still being written shows later. One that is changed through a hard link in another folder doesn't show. The comment says that only the count of links is missing. One more sentence there is enough.
4. **While somebody steps from photo to photo without a pause, the checksum never gets to its end** in a very large folder on a slow drive. New, removed and renamed files are still found, by the folder's own time. A file that was only rewritten is found at the first pause. That is acceptable, and the handoff could say so.
5. **Readings that wait keep their list.** A reading now ends with its portion, not at once. Each report until then makes another `Folder` with all paths, and it keeps them until its turn. With 200,000 files that is some tens of MB each. On an ordinary drive a portion takes seconds, so there are few. A reading that hasn't begun could be replaced instead.
6. **For the join with PR 206:** Git joins the branches without a word, and `lookAtWaiting()` then still has `service.reader()`. It should be `service.reader({}, true)`, as in round 2.
7. The handoff's table of faults leaves out that 1 and 6 also turn both rows of `aReadingGoesOnAfterAChange` red. That is right, because the test counts listings and reads.

## The questions

**Can a change be missed for good?** Not for what decides about files, and for the view only in the cases below.

| What | How it is found |
|---|---|
| A file is added, removed or renamed, also only in upper and lower case | The folder's own time, and the name in the checksum |
| Replaced with the same size and time | Time of change, time of creation, and the number where numbers last |
| A sidecar is written | As a new file, or by its size and times. On Windows there is an event too |
| A look is cut short | `Change::Later` keeps the earlier sum, so the next look finds it. On the very first look there is no sum, and the next one says `Unknown`, which is reported |
| A change while the sum is made | It is in this sum or in the next one. Both differ from the one before |
| A change while the report is being dealt with | The sum was dropped, so the next look reports once more. Where the checksum itself found the change, its sum is older than the new listing |
| Two changes that cancel out | Each file's facts are mixed in one chain that begins with its name, and only the results are added. Two files that exchange their names come to another sum. What is left is chance, at 64 bits |
| The folder is replaced by another of the same name | `isAsBefore()` compares number, times and the entry itself. Then the whole look follows at once |
| A network drive without events | The regular look, after 30 s, or after ten times as long as the look took |
| The report comes between two steps | `changedFolder` in the viewer keeps it until somebody has been told |

What stays unseen until something else changes: a file that is only rewritten, without an event, between the folder's listing and the first sum (decision 10), and point 3.

**Can it report again and again without a change?** No, if everything can be read. After a change there is one more report, on purpose. If an entry can never be read, each look is `Unknown` and is reported, as before; on Windows less often, because no file is opened.

**Does anything decide by old marks?** No. `settle()` and the check of kept marks are strict. A strict read goes neither by the listing nor by what the pass remembers (`inPass` in `readMarks()`), and fault 18 shows that. The filter can say that it is complete while the second look is still to come. The question then has the photos that are shown, and each is read again before it counts.

**Interface thread and memory at 200,000 files.** The look, the sum and the comparison run on the watcher's thread, the lists on the reading thread. What a report costs the interface thread is as before (a copy of the list, and judging all photos for a filter, once more than before), and there are fewer reports. It isn't measured at that size. Memory: one number for the sum, 64 KB while it is made, at most 100,000 remembered sidecars, and point 5.

**Threads.**

- The earlier reading belongs to the next one (`before`). The next one takes its results on the same single thread, when the earlier job has ended, and then lets it go.
- Both have one stop source, so leaving the folder or closing the app ends both. Results of the folder before are refused by `first`.
- `SidecarPass::memory` has no lock and needs none: only a read with a pass that isn't strict touches it, and all reads run on the one reading thread.
- `setScope()`, `refresh()` and the end of the monitor stop the sum under the same lock under which it begins, so no request is lost in between.

**Windows-only code.** It is right by reading. The entries are aligned, the result of the last call is read before the handle is closed, a stop isn't taken for the end of the list, and a drive that can't give this kind of listing is asked file by file. `fs_watch` is green there with all new rows (109 passed, none skipped). But these rows would also pass if every file were asked by itself. Only the time shows that the names bring it all, so `fs_watch_cost` has to run on Windows once.

**The two corrected tests.** The reasons hold.

- `aReadingGoesOnAfterAChange`: the diagnosis shows `p0700.xmp` read once by itself, for the photo's header, and once in the second look. The count is still exact.
- `aPhotoThatStaysKeepsItsSidecar`: both sidecars were read strictly twice, before the question and when it was confirmed. The list had one row at first in 2 of 12 runs. The test now compares the files of the question and the result at once, and waits only for the rows. It isn't weaker than before.

No fixed sleep and no deadline under 10 seconds is added, apart from the marked one in the helper process.

## Runs

Seen:

- Linux, `ed580473`: 33 of 35 programs green. The two red ones are green at `b5c4b851`, five times each.
- Linux, faults 14-17 and 21 at `ed580473`, and those of the marks at `b5c4b851`: red in the rows below.
- Windows, `d749caff`: the first 20 of 22 programs are green, among them `fs_watch`, `fs_watch_budget`, `recovery_ux`, `diagnostics`, `sidecar_write`, `kept_marks`, `mark_filter`, the earlier `mark_filter_ui`, and the `culling_*` programs. `marks_portions` isn't in the log yet. `cloud_files` is red there in `theViewerLooksAheadOnlyAtPhotosThatAreHere` and where a photo of a synced folder is downloaded. Both are known causes that the run of the batch below had too, and both are repaired elsewhere; this change has no part in them.

These have to be so at the head with the fix.

- **Green, Linux:** the 35 programs of the handoff, with no exception.
- **Green, Windows:** `fs_watch`, `fs_watch_budget`, `fs_watch_ui`, `late_baseline`, `recovery_controller`, `recovery_ux`, `compare_follow`, `marks_portions`, `culling_controller`, `culling_ui`, `culling_large_ui`, `culling_pairs_ui`, `culling_question_ui`, `mark_filter`, `mark_filter_ui`, `sidecar_write`, `sidecar_tiles_ui`, `kept_marks`, `rating_badge_ui`, `diagnostics`, `path_writes`. In `fs_watch` no row from `theChecksumSeesWhatTwoLooksWouldSee` to `aBusyFolderAboveLeavesALargeOneAlone` may be skipped. `fs_watch_cost` only measures: the sum has to take clearly less time for each file than the look.
- **New:** a row for point 1 that is red without its fix, and one for point 2 if it is fixed.
- **Red with a fault, Linux,** and nothing else among the rows that run:

| n | Red |
|---|---|
| 1 | As in round 2, and `aReadingGoesOnAfterAChange` (both) |
| 2-5, 7, 8, 10-13 | As in round 2 |
| 6 | As in round 2, and `aReadingGoesOnAfterAChange` (both) |
| 9 | As in round 2, and `aReadingGoesOnAfterAChange` (both) |
| 14 | `aLargeFolderIsToldOfOnlyWhenItChanges` |
| 15 | `aBusyFolderAboveLeavesALargeOneAlone` |
| 16 | `theChecksumSeesWhatTwoLooksWouldSee` (size; time; another file), `aLargeFolderIsToldOfOnlyWhenItChanges`, `aLookSaysOnlyWhatItKnows` |
| 17 | `aLargeFolderThatMovesIsFoundAtOnce` (moved away, replaced, back again) |
| 18 | `aMarkThatChangedJustBeforeTheReportDecides`, `aFolderIsListedOnce` (all three) |
| 19 | `aReadingGoesOnAfterAChange` (both), `aChangeDoesntHoldUpTheFilter` |
| 20 | `aReadingGoesOnAfterAChange` (both) |
| 21 | `aLookSaysOnlyWhatItKnows` |
| 22 | `aReadingGoesOnAfterAChange` (both), `aChangeDoesntHoldUpTheFilter`, `aMarkThatChangedJustBeforeTheReportDecides` |
| 23 | `aChangeDoesntHoldUpTheFilter` (both), `aReadingGoesOnAfterAChange` (both) |

  19 and 22 ran out of time after the first row of `aChangeDoesntHoldUpTheFilter`. Its second row, and `aMarkThatChangedJustBeforeTheReportDecides` for 22, haven't been seen red. They need a run of their own with only these tests. For this fix, 14-18 and 21 decide.

## Unverified

A real network share, both one that is slow and one that goes away; what the sum costs on Windows; the interface thread with 200,000 files; the corrected tests on Windows; and the rows of 19 and 22 named above.
