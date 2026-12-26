# COPY-DURABLE handoff: a copy counts once the drive has it

A copy is recorded as done, reported as finished and counted as reason enough to remove its original only once its contents and its name are on the drive. This holds with and without a journal. The journal is still not switched on in the app (`install()` comes with part 3 of B2-SLIM-B).

| | |
| --- | --- |
| Branch, PR | `claude/copy-durable`, PR 126 |
| Exact base | `claude/b2-slim-b2` at `b5ad5d48` (PR 106, approved in round 4), merged in |
| To see only this packet | `git diff b5ad5d48 HEAD` |
| Code tip | `13f5a788`; the commits after it change documents only |

## What changed

- **Order:** write the contents, flush them, give the file its name, flush the name, record the outcome, report the item. The name is flushed by flushing the file again on Windows, and its folder elsewhere. New folders of a planned copy follow the same rule. Copies, "Keep both", replacing copies and in-place writes through `replaceInPlace` share the code.
- **Large files are flushed on the way,** first after 8 MB and then about once a second (between 1 and 256 MB at a time). So the progress doesn't run ahead of a slow drive, and Cancel doesn't wait for a whole file. A cancelled copy isn't flushed.
- **When the drive reports an error,** the item fails with "Could not save the copy to disk. Source preserved." and the new file is removed again while the original is proven to be there. After a replace the new file stays and the item is reported as unconfirmed. `replaceInPlace` then leaves the held original where it is.
- **When the drive has no such command,** as some network drives, a copy counts as done, because no error was reported. A move keeps its original and fails.
- **A name that Windows can't keep apart from another** (`notes` and `notes.`) is refused for that item only. With a journal it stopped the whole transfer.
- **The path rules for recording also hold for reading.** A record with a line that breaks one counts as damaged, and no file of it is touched.
- **Recovery** marks a partial also when the target's name can't be read, or when the record can't be opened for writing. It also marks one on a file system that counts no names (link count 0).

## Pre-handoff checklist

**1. Fail-before evidence.** One place changed at a time, rebuilt, the tests of this packet run, the source restored.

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
| W11: a kept copy isn't flushed | **Not shown yet.** It passed the older tests. The row "it is kept" was written for it and passes on the unchanged code; the change itself hasn't been run against it |
| W12: one refused name stops the folder | `oneRefusedNameDoesNotStopTheFolder` |
| Y1, Y2: a partial isn't marked when the target, or the record, can't be used | `aPartialIsMarkedWhateverElseCannotBeRead` |
| Y3: an original that is away is settled for good | `anOriginalThatWasAwayIsLookedAtAgain` |
| No path rules when reading (the code before that commit) | all 9 rows of `aRecordThatBreaksTheRulesIsDamaged` that change a path; the two unchanged rows pass |

`oneLineThatBreaksTheRulesIsEnough` hasn't been run in either form.

**2. Grant check.** `git diff --name-only b5ad5d48 HEAD`: `docs/contracts/OPERATION-JOURNAL.md`, `src/app/copy_move_service.cpp`, `src/app/copy_safety.hpp`, `src/app/mutation_journal.{cpp,hpp}`, `src/app/operation_journal.cpp`, `src/app/operation_journal_{format,reconcile}.cpp`, `src/app/operation_journal_internal.hpp`, four test files, this document. All belong to B2-SLIM-B or were granted with this packet. No shared header, no CMake, no UI text except the message above, which is an existing kind of service message and isn't translated.

**3. Exact base.** `b5ad5d48`, the tip of PR 106.

**4. Tests** (Windows, MSVC, Release, off screen, targeted). They ran one small step before the code tip. **Not built or run since:** after that step the rule check was made to cover the whole record instead of one line (`operation_journal_reconcile.cpp`, `operation_journal_internal.hpp`), and `oneLineThatBreaksTheRulesIsEnough` was added.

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

An earlier, quieter run of the first version gave 2.06 and 3.65 ms for 60 KB with a journal. **To be measured again on a quiet machine.**

## Decisions taken

1. **One file at a time, no flush workers.** Measured without the rest of the service: 60 KB files took 3.23 ms with both flushes, 2.06 ms with two workers and 2.09 ms with four. 8 MB files took 51 ms, 61 ms and 52 ms. The gain for small files is about a second per thousand, and it would need an order between workers, results and Cancel. *Alternative:* two workers, later, behind the same functions.
2. **A copy to a drive without a flush command is done.** *Alternative:* fail it; then nothing could be copied to such a drive.
3. **A move there fails and keeps the original,** since the copy can't be confirmed. The copy is removed again.
4. **A rename on one drive isn't flushed.** After a power cut the file has its old name or its new one.
5. **The other backup of a finished Overwrite is still removed** when only the name's flush failed. Overwrite isn't offered in the app.
6. **A partial isn't marked while the lock of its operation can't be taken,** because then it can't be told whether the operation is still running.

## Unverified

- **Still to run on Windows:** everything in point 4 on the code tip, and `distinct_names`, `path_writes` and `meta_roles`, which last passed before the path rules for reading. Then W11 and the times above.

- **Linux:** not compiled or run yet. What flushing the folder costs there isn't measured.
- **Real slow or odd drives:** USB sticks, and network drives without a flush command. Tests simulate both through the fault hook.
- **A real power cut.** The kill tests end the program, not the PC.
- **Link count 0:** no such file system here; checked by reading.

## Open questions for the lead

- The queue row still says "flushed in groups". Each file is flushed on its own, see decision 1.
- `src/core/selection_export.cpp` writes path lists with its own code and without a flush. Out of this packet; no photo is involved.
- Folders that are created outside of a plan (missing parents of a typed destination) aren't flushed on their own.
