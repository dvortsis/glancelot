# Review, round 4: a folder that is away, and marks during a look (C2B)

**Verdict: APPROVED, provided that the head is compiled on both systems and the rows under "Runs" come out as listed.** Nothing blocking. By reading only; no run of this head has been seen.

| | |
|---|---|
| Reviewed | `git diff 58ce181f6150defefe56bc8471e46dadc2156ecb 7176763f528494b05f8fdb618a96961400fdbf79` of `claude/marks-portions` (PR 204). The code is that of `bbb209a1d0878804aaa3283032524ac4a80a2f31`; the last commit is only the handoff |
| Before | `MARKS-PORTIONS-REVIEW-R3.md` on `claude/review-marks-portions-r3` |
| Compiled | Not yet. I found no compile error by reading, on either system. The fault patch applies to this head |
| Trial merges | No conflict with `main` (`29b209a3`), `lead/integrate-27` (`64738daf`) or `claude/marks-waiting` (`83e16388`, PR 206). With PR 206 there is still something to change by hand, see point 4 |

Both points of round 3 are corrected: the folder that is away (1, blocking) and the decoded photos (2).

## Not blocking

**1. A photo that comes and goes around a look that was cut short can stay in the grid** (`fs_monitor.hpp:270`, `viewer_controller.cpp:1686-1696`).

- Scenario: the last complete look has photos A and B. During the next look another program adds C. That look ends `Whole` but not `complete`, so it is told as `Unknown`, and the grid lists the folder again, with C. C is deleted before the next look. That look is complete and the same as the last complete one, or differs only in sidecars. So nothing is told, or only the marks are read again, and C stays in the grid until something else changes or F5 is pressed.
- The same happens if a share drops out for a moment after the last names were read. The look then ends `Whole`, although its entries or the folder itself couldn't be read at the end. The grid is told, can't list the folder and says so. If the share is back at the next look, that look equals the last complete one, and the grid keeps its message until "Try again". Marks that couldn't be read then stay unread as well.
- At `58ce181f` the next complete look was always `Seen`, which covered both. `lead/integrate-27`, where this lands, has the same gap today, and so has `main` where the two looks are equal. So nothing gets worse than it was before this packet. It needs a change within seconds of such a look, and no file is at risk.
- Simple remedy: the viewer remembers that a look which wasn't complete was told. At the next complete look it then sends `filesInvalidated()` even if nothing or only sidecars differ, but leaves the decoded photos. Point 2 of round 3 was about those, and one more listing is cheap. The row "the look is told" would then allow two reports. For the second case alone it is enough to set `Whole` only if every entry and the folder at the end could be read.

**2. The comment on `End` says a little too much** (`fs_revision.hpp:188`). "Broken: the folder can't be reached" isn't so when it goes after its last names were read: that is `Whole`. The wait is right all the same, because only `Limit` makes it longer.

**3. A large folder that goes away just before its limit still gets the long wait** (`fs_revision.hpp:216`). `Limit` is set whatever could be read up to there. If a share drops while the last names before the limit are looked at, those fail, the look still ends at its limit, and the time of the failures counts ten times. So the next look can come up to five minutes later. That needs a folder above the limit and a drop within its last batch of names, and a step to another photo or "Try again" looks at once. Remedy: the long wait only if everything up to the limit could be read.

**4. For the join with PR 206,** as in round 3, and still open there at `83e16388`: Git joins the branches without a word, and `lookAtWaiting()` then has `service.reader()`. It should be `service.reader({}, true)`, so that kept marks are checked by a listing of their own.

## The questions

**Is the last complete look the right thing to compare with?** Yes, apart from point 1. A is a complete look, W one that got to the end but isn't complete, L one that ended at its limit, B one that broke off.

| Order | What happens |
|---|---|
| A, W, A | Compared with the first A. W itself is told as `Unknown`, and the folder is listed anew |
| A, L or B, A | `Seen`, through `gap` |
| A, L or B, W, A, and A, W, L or B, A | `Seen`. `gap` stays until a complete look |
| W, A with no complete look before | `Seen`, because `before` is empty |
| The very first look | Says nothing by itself, as before. `newFolder` and the first listing cover it |
| A is made, but the viewer is busy or already at the next photo | `changedFolder` and `folderChange` keep the stronger of the two until the folder is dealt with. `before` stays the last look that was acknowledged, so clearing `gap` in the watcher loses nothing |
| An event during a look | It marks the next look, which comes within about half a second |
| The folder is left and opened again | `gap`, the sum and the accepted look go with the folder. If the watcher never saw the other folder, all of them rightly stay |
| The folder is replaced by another | Its entries have other numbers or times of change, so neither "the same" nor "only sidecars" fits. While the look isn't complete, it is told |
| "Try again", F5 | `forced` reports whatever the comparison says |

**Can a real change be taken for "only marks"?** A new or replaced photo can't: the complete look has it, and its entry differs from the last complete one. That also clears the decoded photos, so none of a changed file is kept. A photo that is gone is found if the last complete look had it. What is left is point 1.

**Is a folder that is away looked at as soon as before?** Yes, apart from point 3. Without `Limit`, `nextWait()` is the expression from before this packet: at most 30 s, counted from the end of the look. That holds for a slow failure and for a listing that breaks off. A wait of up to five minutes from a large folder drops to 30 s at the first look that fails. If a large, slow folder goes away during such a wait, the next step to a photo in it has it looked at once, because that photo can't be found (`nextImage()` returns false).

**Does anything decide about files by this?** No. `Snapshot::end`, `gap` and `folderChange` are used only for the wait and for what is told. The reject action, moves and marks read the files themselves, strictly, and what a command compares with (`seenFiles()`) hasn't changed.

**Generations and threads.** `gap` belongs to the watcher's thread, `folderChange` to the interface thread, next to `changedFolder` and always set with it. A report for an earlier photo of the folder still counts, and one for another folder doesn't.

**Can each new row fail?** By reading, yes.

| Fault | Red | Why |
|---|---|---|
| 24 | `theWaitForTheNextLook`, `aFolderThatIsAwayIsLookedAtAgainSoon` (both) | 300,000 instead of 4,000; the second look comes after 33 s, and the row waits 20 s |
| 25 | `aCompleteLookIsComparedWithTheLastOne` (something was written during a look), `aMarkDuringALookKeepsTheDecodedPhotos` (both) | `Seen` clears the decoded photos and sends one report more |
| 26 | `aMarkDuringALookKeepsTheDecodedPhotos` (the next look comes before it is told) | The `Unknown` that waits then counts for the complete look |

The other three rows of `aCompleteLookIsComparedWithTheLastOne` are about `gap` and the empty `before`. No fault turns them red. Two more would show it: one that never sets `gap` ("it was too large meanwhile", "it was away meanwhile"), and one that leaves out `!before` ("there is no complete one"). "It goes in the middle of its listing" sets `Broken` by hand, so it tests the wait and not how `snapshot()` finds the end.

No unmarked fixed sleep and no deadline under 10 s is added. The files are those of the packet.

## Runs

At `bbb209a1` or later, with the same code.

**Green on both systems, none skipped**

- `fs_watch`, whole. New in it: `theWaitForTheNextLook`, `aFolderThatIsAwayIsLookedAtAgainSoon` (2 rows), `aCompleteLookIsComparedWithTheLastOne` (4), `aMarkDuringALookKeepsTheDecodedPhotos` (2). Of the earlier ones, these touch the changed lines: `aLookSaysOnlyWhatItKnows`, `aLargeFolderIsToldOfOnlyWhenItChanges`, `aLargeFolderThatMovesIsFoundAtOnce`, `aBusyFolderAboveLeavesALargeOneAlone`, `controllerCoalescedIncompleteStillInvalidates`, `controllerPendingPrefersCompleteWorkerBaseline`, `incompleteMonitorObservationRetainsCompleteBaseline`, `permanentlyIncompleteScopeStillRefreshesAutomatically`. A skip that an earlier row has for its file system is no finding.
- `fs_watch_budget`, `fs_watch_ui`, `late_baseline`, `recovery_controller`, `recovery_ux` (its rows with a share are skipped on Windows, as before), `compare_follow`, `marks_portions`, `mark_filter_ui`, `culling_controller`, `culling_large_ui`, `culling_question_ui`.

**Green on Linux as well:** `shown_file_identity` and `step_without_listing`. Both replace the watcher's look by one that isn't complete.

**Red with a fault, on both systems, and no other row of the tests that run:** 24, 25 and 26 as above; 14-18 and 21 as in round 3.

**Linux, left from round 3:** 19 red in the second row of `aChangeDoesntHoldUpTheFilter`, and 22 red there and in `aMarkThatChangedJustBeforeTheReportDecides`.

**Seen on Windows with the code before this fix** (`d749caff`), and not touched by it:

- `culling_ui`, `culling_pairs_ui`, `mark_filter`, `sidecar_write`, `sidecar_tiles_ui`, `kept_marks`, `rating_badge_ui`, `diagnostics` and `path_writes` are green. The full gate runs them again.
- `fs_watch_cost`, which round 3 asked for: a look takes about 75 µs for each file and the sum about 6 µs, so 1.5 s for a look at 20,000 files and 1.1 to 1.2 s for the sum of 200,000. That point is settled. The program always reports a failure, because that is how it shows its times.
- Faults 14-17 and 21 are red in the rows of round 3.

## Unverified

Whether it compiles, every run above, and a real network share that is slow, goes away or drops out for a moment.
