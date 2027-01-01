# COPY-DURABLE review, round 3: the last round

**Verdict: APPROVED, by reading only.** I found no way to lose or duplicate a file, or to report an unsafe copy or move as done, in what this round changed. Finding 1 is about speed. It should be measured before the merge, because it can make large copies much slower on some drives.

| | |
| --- | --- |
| PR, branch | 126, `claude/copy-durable` |
| Reviewed | `git diff 5511fe1c6c25a3b8c020ce0e9aa5aa0fb76c3509 846db7cb310b964b8e0de5a329d568b323fdd18e` |
| Code tip | `a7fd96f8`. The two commits after it change only documents |
| Earlier rounds | `COPY-DURABLE-REVIEW.md` and `COPY-DURABLE-REVIEW-R2.md`; not repeated here |
| Reviewer | Fresh context, implemented nothing here, reviewed neither earlier round |
| Built, run or measured by me | **Nothing.** The Linux results are the author's, from the handoff; I haven't seen their logs. The PR has no hosted checks |

## The claims of this round

| Claim | By reading |
| --- | --- |
| Cancel waits about a second on slow drives | Holds at a steady speed of 1 MB/s or more. The last flush of each file counts, and the step goes on to the next file. The price is finding 1, a gap is finding 3 |
| An item that couldn't be checked fails alone | Holds. In a move, "couldn't be asked" fails this item and doesn't stop the rest; "can't tell" still stops it. A copy is done, with the notice. For the message on Windows see finding 2 |
| A new folder's name is confirmed | Holds in a transfer and in `startCreateFolder`: flush the parent, record the outcome, and only then remove the folder after an error. `rmdir` takes only an empty one |
| Closing during a flush leaves the original and a recoverable item | Holds. For one sentence of the contract see finding 5 |
| Missing tests 1 to 5 of round 2 | Added. By reading, each fails without its change |

**Order.** Contents, name, folder, then the removal of the original, the record and the report: unchanged. Only "yes" lets a move go on. The new measuring happens after an answer was taken and changes none. The first answer about the contents is still kept.

**GUI thread.** The new flush of a folder's parent runs only in the worker of `startCreateFolder`. That service gives up on its worker after five seconds when it closes, as before.

**Record of a stopped move.** `finish` passes the reason on only for items that never ran. It is empty in every other case.

## Findings, none blocking

### 1. Medium: large copies can become much slower where a single flush takes long

`src/app/copy_safety.hpp:87` to 95, `src/app/copy_move_service.cpp:2301`

`nextFlushBytes` treats all of the time as writing. But a flush also has a fixed cost, whatever its size. The function says so for the short end of a file, and not for a whole step. With 0.1 s as the aim instead of 0.5 s, that cost weighs five times as much. When it reaches about 0.1 s, the step falls to 1 MB and can't grow again: each 1 MB takes longer than 0.1 s, so the result is "1 MB" every time.

Calculated, not measured, for a drive that writes 100 MB/s:

| Fixed cost of a flush | Before (0.5 s) | Now (0.1 s) |
| --- | --- | --- |
| 2 ms, a typical SSD | 99 MB/s | 98 MB/s |
| 20 ms | 94 MB/s | 80 MB/s |
| 50 ms | 86 MB/s | 50 MB/s |
| 100 ms | 76 MB/s | 9 MB/s |
| 200 ms | 60 MB/s | 5 MB/s |

**Scenario:** a 10 GB video goes to a network drive whose server writes to hard disks and needs 0.1 s for each flush. It takes about 18 minutes instead of about 2. Hard disks, SD cards, USB sticks and network drives are the candidates. Which of them really cost that much is open.

The time also includes reading the original (`sinceSaved` runs from flush to flush). So a slow card makes the steps to a fast drive small, too. That costs little where a flush is cheap.

**Fix, if the measurement confirms it:** keep the fixed cost apart from the speed. For example, try 2 MB after 1 MB; when the time hardly grows, the cost is fixed and the step may go on growing, as long as one flush stays below about a second. **Test:** a row, or a small model, for a drive with 100 MB/s and 0.1 s per flush, where the step has to leave 1 MB. The row "a hard disk" has no fixed cost, so it can't show this. The handoff should also list the 0.1 s under "Decisions taken", with the alternative.

### 2. Low: on Windows, the new "try again" message may not appear where it is most likely needed

`src/app/copy_move_service.cpp:2399` to 2413

On Windows, "couldn't be asked" means that another program has the finished copy open. The same program can also keep `removeIfUnchanged` from removing it. The person then reads "It wasn't fully copied, and the unfinished copy couldn't be removed", although the copy is whole and only its check is missing. The original stays and the copy stays, so nothing is lost, but trying again finds the name taken.

**Fix:** a message of its own for a whole copy that is left behind, as `InUse` has with `CopyInUse`. **Test:** a Windows row in which another handle keeps the copy open, without sharing writes or deletion, from its new name on. `aCopyThatCannotBeChecked` exists only on POSIX.

### 3. Low: many files below 1 MB don't show that the drive became slow

`src/app/copy_safety.hpp:90`

The end of a file below 1 MB counts only from 0.5 s on. **Scenario:** the step is 32 MB; then come many photos of 900 KB at 2 MB/s, each 0.45 s, and the step stays. The next file of 32 MB is flushed in one go, and Cancel waits about 16 s, once. After that the step is right.

### 4. Low: a folder that can be written but not read costs a full copy per file

`src/app/copy_move_service.cpp:1892`, POSIX only

There the answer is about the folder, so it is the same for every file. A move copies each file completely, removes it again and goes on with the next. "You can try again" doesn't help there; "copy it there instead" does. Going on is the lead's decision and right for Windows. A stop for the POSIX folder would be a later improvement.

### 5. Low: one sentence of the contract says too much

`docs/contracts/OPERATION-JOURNAL.md`, point 9, "Closing waits"

"Its original is still there" holds as long as the drive doesn't answer. If it confirms the name after the five seconds and before the program has ended, the thread goes on and removes the original, since nothing asks for Cancel after the name. That is safe, because the copy is confirmed then, and the next start finds "target there, original gone" and settles it as done. Only the sentence needs a change.

### 6. Notes

- **Recovery on Windows** (`operation_journal_reconcile.cpp:96`): right, but no test fails without it. Every caller except `saveCopy` treats only an error differently from a "yes", so its only effect is `saveCopy`'s message.
- `aNewFolderCountsOnceItIsSaved`, row "the drive can't tell", never reaches its hook on Windows, where there is nothing to ask. The other row works on both.
- A new folder in a transfer whose parent can't be read has no test of its own.
- `ui/Main.qml:2273` says that TransferFlow sends only refusals to the notice. It also sends the one about unconfirmed copies.

## Words and layout

The two changed messages were read with application-interface-design. They say what happened and what to do, name no cause that isn't known, and the notice is now true for both reasons. Both places wrap their text, so the longer sentences fit by reading. The pseudo translation has both. Not looked at on a screen.

## What the test machines must still show

My verdict depends on 1, 2 and 3 of this list. The table in finding 1 depends on 5.

**1. Windows, build and run at the head that is merged.** Rounds 2 and 3 have never been compiled with MSVC. All twelve programs: `file_operation_service`, `mutation`, `copy_move` (with `GLANCELOT_CROSS_VOLUME_DIR` on another volume), `copy_safety`, `operation_journal`, `operation_journal_service`, `translation_coverage_ui`, `asset_group`, `asset_group_ui`, `distinct_names`, `path_writes`, `meta_roles`. Most important in `operation_journal_service`: `closingWhileTheDriveDoesNotAnswer` (both rows), `theStepGoesOnFromFileToFile`, `aNewFolderCountsOnceItIsSaved`, `aFolderThatWasThereBeforeStays`, `aMoveThatStopsInTheMiddleOfAFolder`, `aProgramThatHasTheCopyOpen`, `aLeftoverIsADayOld`, `oneRefusedNameDoesNotStopTheFolder` and the rows "name, …".

**2. Linux, the same twelve programs** at that head, not as root, so that `aCopyThatCannotBeChecked` runs.

**3. One change taken away at a time.** None of this has run for rounds 2 and 3. For this round, on Linux, and on Windows where the test exists there:

| Change | Test that has to fail |
| --- | --- |
| `measureFlush()` after the last flush is left out | `theStepGoesOnFromFileToFile` |
| `flushEvery` starts anew with every file | `theStepGoesOnFromFileToFile` |
| `nextFlushBytes` with 500 instead of 100; without the rule for a short end; without the limit for less than a step | `aSlowDriveGetsSmallSteps` |
| `isSaved` without `NotAsked` for the notice | `aCopyThatCannotBeChecked(copy)` |
| `NotAsked` stops the move, or counts as "yes" | `aCopyThatCannotBeChecked(move)` |
| `finish` without `stopWhy` | `aMoveThatStopsInTheMiddleOfAFolder` |
| `saveNamesIn` is ignored in `makeFolder`; or its `rmdir` is left out | `aNewFolderCountsOnceItIsSaved(the drive reports an error)` |
| `removeNewFolder` without `created` | `aFolderThatWasThereBeforeStays` |
| The destructor waits without a limit | `closingWhileTheDriveDoesNotAnswer` |
| The old words of the notice, or of `NotConfirmed` | `asset_group_ui` |

For round 2, the rows of the handoff's table "To run for rounds 2 and 3", and the two that are still open from round 1: W11 (`aCancelledCopyIsOnlySavedToKeepIt`, row "it is kept") and `oneLineThatBreaksTheRulesIsEnough`.

**4. A normal end of the program while the thread is left behind.** The test ends the program hard right after the service is gone. A run of the app, closed during a flush that takes longer than five seconds, should end without a crash and leave the original or a confirmed copy.

**5. Times, before and after** (`5511fe1c` against the head): files of 60 KB, 3 MB, 30 MB and 1 GB, to an SSD, a hard disk, a USB stick or SD card, and a network drive on hard disks. Also the time from Cancel to the end on the slowest of them.

**6. Still open from before:** the order of the system calls with `strace`, a network drive without a flush command, and a real power cut.

## Merging

The head conflicts with `main` (`feed893e`) in `docs/WORK-QUEUE.yaml` only. So the head has to change before the merge, and it then needs a new `fresh-review` status. A merge that touches only the queue row and brings no conflict in code needs no new review; a fix for finding 1 does.
