# COPY-DURABLE handoff: a copy counts once the drive has it

A copy is recorded as done, reported as finished and counted as reason enough to remove its original only once its contents and its name are on the drive. This holds with and without a journal. The journal is still not switched on in the app (`install()` comes with part 3 of B2-SLIM-B).

| | |
| --- | --- |
| Branch, PR | `claude/copy-durable`, PR 126 |
| Exact base | `claude/b2-slim-b2` at `b5ad5d48` (PR 106, approved in round 4), merged in |
| To see only this packet | `git diff b5ad5d48 HEAD` |
| Reviewed so far | round 1 at `fafb106d` (`docs/verification/COPY-DURABLE-REVIEW.md` on `claude/review-copy-durable`): changes required. Round 2 at `5511fe1c` (`COPY-DURABLE-REVIEW-R2.md` on `claude/review-copy-durable-r2`): approved |
| Still to review | only the last round: `git diff 5511fe1c HEAD` |

## Where this stands: paused on December 26, 2026

- **Code tip `a7fd96f8`.** Built on Linux, and all eleven programs of point 4 passed there. **Rounds 2 and 3 have never been built or run on Windows.**
- **Open runs:** none is waiting. The Windows run of the stack (at `bbdf2112`, before this round) had not happened yet.
- **Next steps, in this order:** (1) a Windows build and run of the programs in point 4 at this head, and fix what it finds; (2) the run with one fix taken away at a time, for rounds 2 and 3, and its rows in point 1; (3) a review of `git diff 5511fe1c HEAD`; (4) the pull request becomes ready, then the full gate.

## What changed

- **Order:** write the contents, flush them, give the file its name, flush the name, record the outcome, report the item. The name is flushed by flushing the file again on Windows, and its folder elsewhere. New folders of a planned copy follow the same rule. Copies, "Keep both", replacing copies and in-place writes through `replaceInPlace` share the code.
- **Large files are flushed on the way,** first after 1 MB, then after what the drive takes in within about a tenth of a second (between 1 and 32 MB). So the progress doesn't run ahead of a slow drive, and Cancel doesn't wait for a whole file. A cancelled copy isn't flushed.
- **When the drive reports an error,** the item fails with "Could not save the copy to disk. Source preserved." and the new file is removed again while the original is proven to be there. After a replace the new file stays and the item is reported as unconfirmed. `replaceInPlace` then leaves the held original where it is.
- **When the drive has no such command,** as some network drives, a copy counts as done, because no error was reported, and one notice says so. A move stops there and keeps the originals that aren't moved yet.
- **A name that Windows can't keep apart from another** (`notes` and `notes.`) is refused for that item only. With a journal it stopped the whole transfer.
- **The path rules for recording also hold for reading.** A record with a line that breaks one counts as damaged, and no file of it is touched.
- **Recovery** marks a partial also when the target's name can't be read, or when the record can't be opened for writing. It also marks one on a file system that counts no names (link count 0).

## Round 2: what the review asked for

| Finding | What was done |
| --- | --- |
| 1 (blocking) | A new folder is asked about by the same rule as a file. A move goes on only when the drive confirmed it |
| 2 | `holdAndReplace` keeps the first answer and returns the worse of the two |
| 3 | Not changed, see "For B2-UNDO" |
| 4 | A new folder that isn't saved is removed again, if this item made it and it is empty |
| 5 | `removeName` refuses only more than one name |
| 6 | Stricter checks of records: see "Damaged and cut records" in the contract |
| 7 | A move stops at the first "can't tell" and says that copying works. A copy there says once that the drive can't confirm it |
| 8 | The amount between two flushes follows the measured speed (changed again in round 3) |
| 9, 10 | The contract says for which file systems the sentence holds, and notes the folders made outside of a plan |

Recovery now also saves its results before it goes on.

## Round 3: the notes of the second review

| Note | What was done |
| --- | --- |
| 1, Cancel on slow drives | The step starts at 1 MB and is about 0.1 s of the measured speed. Each file's last flush is measured too, and the next file goes on with the result. It grows only after a whole step; a short end of a file doesn't count, because most of its time is what any flush takes. At a steady 1 MB/s Cancel waits about a second. After a sudden slowdown one flush can take longer: up to about fifty times slower stays within the five seconds that closing waits |
| 1, closing during such a flush | `closingWhileTheDriveDoesNotAnswer`: closing gives up after five seconds and the program ends. The item has no result, the original is there, and the next start removes the unfinished copy, or reports both files when the copy was finished |
| 2, an item that couldn't be checked | In the contract. A copy is done, with the small notice. In a move only that item fails, its original stays, and the message says that it can be tried again (lead decision, December 26, 2026) |
| 3, recovery on Windows | A file that can't be opened counts as "can't tell". For a folder there is nothing to ask |
| 4, recovery settles by place | Fixed in PR 129 (`b7e0686e`), not built yet |
| 5 | Done |
| 6 | Not changed: no service writes in place yet. **For the packet that does:** `holdAndReplace` has to flush the folder after it put the original back |
| Missing tests 1 to 5 | Added. 6 is in PR 129. 7, the order of the system calls with `strace`, is open |

The small notice now says "Copied, but Glancelot couldn't confirm that every file is saved", which is true in both cases.

### For B2-UNDO (finding 3)

Overwrite isn't offered in 1.0. Before it is, `replaceFileAtomically` has to return the `Saved` answer instead of a text, because three routes need it:

- `inPlace()` turns `CannotTell` into plain success. A move must keep its original there.
- A move on one drive that replaces a file ignores the text in `replaceError` and reports success.
- On Windows the old file is deleted even when the flush of the new name failed. It should stay, as in `replaceInPlace`. That changes the Windows rows "name, replace" of `aCopyThatTheDriveDidNotSaveIsNeverDone` and needs a message of its own, because two files are there then.

## Pre-handoff checklist

**1. Fail-before evidence.** One place changed at a time, rebuilt, the tests of this packet run, the source restored. **These rows are from round 1. For rounds 2 and 3 there are none yet:** the run was taken back when the work was paused. The table after this one lists what to run.

| Change | Tests that failed |
| --- | --- |
| W1: contents flushed only for moves | `aCopyIsOnTheDriveBeforeItCounts`, `aCopyThatTheDriveDidNotSaveIsNeverDone`, `aLargeFileIsSavedOnTheWay` |
| W2, W3: a failed flush of the name, or of the folder, is ignored | `aCopyThatTheDriveDidNotSaveIsNeverDone` |
| W4: a replace whose name wasn't flushed counts as done | `aCopyThatTheDriveDidNotSaveIsNeverDone` |
| W5: a move trusts a drive without the command | `aDriveThatCannotConfirmASave` |
| W6: a copy fails there | `aDriveThatCannotConfirmASave` |
| W7, W8: no flush on the way, or its error is ignored | `aLargeFileIsSavedOnTheWay` |
| W9: a cancelled copy is flushed too | `aCancelledCopyIsOnlySavedToKeepIt` (added after this change had passed all tests) |
| W10: the state from before the read-only mark | `aCopyThatTheDriveDidNotSaveIsNeverDone` |
| W11: a kept copy isn't flushed | **Not shown yet.** It passed the older tests. The row "it is kept" was written for it and passes on the unchanged code; the change itself belongs to the open run |
| W12: one refused name stops the folder | `oneRefusedNameDoesNotStopTheFolder` |
| Y1, Y2: a partial isn't marked when the target, or the record, can't be used | `aPartialIsMarkedWhateverElseCannotBeRead` |
| Y3: an original that is away is settled for good | `anOriginalThatWasAwayIsLookedAtAgain` |
| No path rules when reading (the code before that commit) | all 9 rows of `aRecordThatBreaksTheRulesIsDamaged` that change a path; the two unchanged rows pass |

`oneLineThatBreaksTheRulesIsEnough` hasn't been run in either form.

**To run for rounds 2 and 3,** each with the test that should fail. `oneLineThatBreaksTheRulesIsEnough` belongs to the last row of the table above:

| Change | Test |
| --- | --- |
| A new folder is asked about, and the answer ignored | `aMoveNeedsTheNewFolderConfirmed` |
| A move accepts "can't tell" for the name | `aMoveNeedsItsNameConfirmed` |
| `replaceInPlace` removes what it held after an error | `anInPlaceWriteThatWasNotSavedKeepsWhatItHeld` |
| The notice comes with every copy | `aDriveThatCannotConfirmASave` |
| A move goes on after "can't tell" | `aMoveStopsWhereNothingCanBeConfirmed` |
| An empty new folder stays after a stop, or after an error | `aFolderThatCannotBeConfirmedLeavesNothing`, `aNewFolderThatWasNotSavedGoesAgain` |
| Each of the path rules for reading, left out by itself | `aRecordThatBreaksTheRulesIsDamaged` |
| Links on the way are followed | `aLinkedFolderIsNotFollowed` |
| An error is ignored when a file is put back, by recovery or by the person | `aFilePutBackIsSettledOnceItIsSaved`, `whatTheUserPutsBackIsSettledOnceItIsSaved` |
| A saved copy never says that it wasn't confirmed | `aSavedCopyThatIsNotConfirmedSaysSo` |
| The journal ignores an error of its own folder, at the start or for a kept copy | `aRecordIsOnTheDiskBeforeAnythingStarts` |
| The dialog shows the notice as a list | `aCopyThatTheDriveCannotConfirmIsSaidOnce` |
| The last flush of a file isn't measured; the step starts anew with every file | `theStepGoesOnFromFileToFile` |
| No notice for a copy that couldn't be checked; a move stops there, or removes the original | `aCopyThatCannotBeChecked` |
| The reason isn't passed on at the end | `aMoveThatStopsInTheMiddleOfAFolder` |
| The answer for a new folder is ignored, or the folder stays | `aNewFolderCountsOnceItIsSaved` |
| A folder that was there before is removed as well | `aFolderThatWasThereBeforeStays` |

**2. Grant check.** `git diff --name-only b5ad5d48 HEAD`: `docs/contracts/OPERATION-JOURNAL.md`, `src/app/copy_move_service.cpp`, `src/app/copy_safety.hpp`, `src/app/mutation_journal.{cpp,hpp}`, `src/app/operation_journal.cpp`, `src/app/operation_journal_{format,reconcile}.cpp`, `src/app/operation_journal_internal.hpp`, four test files, this document, and the wording of the packet's own queue row. All belong to B2-SLIM-B or were granted with this packet. Round 2 adds `ui/TransferFlow.qml` (two reasons and one notice, from the lead's answer to finding 7), its three entries in `translations/glancelot_en_XA.ts`, `tests/asset_group_ui_tests.cpp` and `tests/path_writes_tests.cpp`. Round 3 adds `src/app/mutation_service.cpp`, a file of B2-SLIM-B. No shared header and no CMake.

**3. Exact base.** `b5ad5d48`, the tip of PR 106.

**4. Tests.** On the Linux test machine (Ubuntu 24.04, GCC, Release, off screen), round 2 at `f27cf334`:

```text
file_operation_service, mutation, copy_move, copy_safety, operation_journal (17.9 s), translation_coverage_ui,
asset_group, asset_group_ui (66.0 s), distinct_names, path_writes, meta_roles: passed
operation_journal_service: 1 row failed, aCopyThatTheDriveDidNotSaveIsNeverDone(folder, moving replace)
```

Round 3 at `a7fd96f8`:

```text
operation_journal 19.1 s, operation_journal_service 43.5 s, asset_group 13.4 s, asset_group_ui 67.8 s, translation_coverage_ui 20.5 s,
file_operation_service, copy_move, copy_safety, mutation, path_writes, distinct_names: passed (11 of 11)
```

`meta_roles`, the twelfth program, last passed at `f27cf334`; round 3 doesn't touch what it tests.

Skipped on Linux: in `operation_journal_service` the rows of `aLeftoverIsADayOld` (5), `aNameThatEndsInADotIsLeftAlone` (1) and `aProgramThatHasTheCopyOpen` (8); `oneRefusedNameDoesNotStopTheFolder` and the rows "name, …" exist only on Windows. `aCopyThatCannotBeChecked` exists only on POSIX and skips itself for root, as in the Docker image. `distinct_names` runs only the cases about how such a name is written.

About `f27cf334`: that row was a fault of the test: its hook was meant to fail only the first replace, and failed the second one too. Fixed in `915fd268`, where the program passes (30.3 s).

Round 1 on Windows (MSVC, Release, off screen, targeted), one small step before its code tip. **Rounds 2 and 3 haven't been built or run on Windows.**

```text
mutation                    11 passed, 0 failed, 0 skipped
file_operation_service       9 passed, 0 failed, 3 skipped
copy_move                   27 passed, 0 failed, 1 skipped
copy_safety                 11 passed, 0 failed, 1 skipped
operation_journal          187 passed, 0 failed, 1 skipped
operation_journal_service  122 passed, 0 failed, 1 skipped
asset_group                228 passed, 0 failed, 2 skipped
```

**5. Measured** with 1,000 files of 60 KB and 20 files of 8 MB on this PC's SSD, five rounds in turns, median per file. The PC was in use, so read them as orders of magnitude.

| | Before | After |
| --- | --- | --- |
| 60 KB, with a journal | 4.9 ms (2.9 to 7.4) | 10.3 ms (5.4 to 13.1) |
| 60 KB, without | 4.7 ms (2.6 to 5.8) | 7.9 ms (5.0 to 12.3) |
| 8 MB, with a journal | 15 ms (9 to 16) | 39 ms (23 to 81) |
| 8 MB, without | 17 ms (12 to 31) | 45 ms (19 to 61) |

An earlier, quieter run of the first version gave 2.06 and 3.65 ms for 60 KB with a journal. **Open:** the time per file is measured on the test machines later.

## Decisions taken

1. **One file at a time, no flush workers.** Measured without the rest of the service: 60 KB files took 3.23 ms with both flushes, 2.06 ms with two workers and 2.09 ms with four. 8 MB files took 51 ms, 61 ms and 52 ms. The gain for small files is about a second per thousand, and it would need an order between workers, results and Cancel. *Alternative:* two workers, later, behind the same functions.
2. **A copy to a drive without a flush command is done.** *Alternative:* fail it; then nothing could be copied to such a drive.
3. **A move there stops and keeps the originals,** since no copy can be confirmed (lead decision). The copy is removed again.
4. **A rename on one drive isn't flushed.** After a power cut the file has its old name or its new one.
5. **The other backup of a finished Overwrite is still removed** when only the name's flush failed. Overwrite isn't offered in the app.
6. **When recovery puts a file back and the drive can't tell,** it goes on. Otherwise nothing could ever be put back on such a drive. Only an error stops it.
7. **A file or folder that can't be opened to ask for the flush** isn't the same as a drive without the command. The item fails as unconfirmed, and the move goes on with the next one.
8. **A partial isn't marked while the lock of its operation can't be taken,** because then it can't be told whether the operation is still running.

## Unverified

- **Still to run on Windows,** when its test machine is ready: all twelve programs of point 4, and the times above. The Windows rows of the tests ("name, …") have never run since round 1. `copy_move` needs `GLANCELOT_CROSS_VOLUME_DIR` for `testOverwriteMoveCrossVolume`.
- **Linux:** what flushing the folder costs there isn't measured. The order of the flushes is checked through the fault hook, not with `strace`.
- **Real slow or odd drives:** USB sticks, and network drives without a flush command. Tests simulate both through the fault hook.
- **A real power cut.** The kill tests end the program, not the PC.
- **Link count 0:** no such file system here; checked by reading.

## Open questions for the lead

- `src/core/selection_export.cpp` writes path lists with its own code and without a flush. Out of this packet; no photo is involved.
- Folders that are created outside of a plan (missing parents of a typed destination) aren't flushed on their own.
