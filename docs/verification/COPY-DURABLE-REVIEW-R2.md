# COPY-DURABLE review, round 2: a copy counts once the drive has it

**Verdict: APPROVED.** The blocking finding of round 1 is closed, and I found no new one. What only Windows can show stays unverified until the Windows gate.

| | |
| --- | --- |
| PR, branch | 126, `claude/copy-durable` |
| Reviewed | `git diff fafb106dcf8a77886bff3505bcea4a9bf81937e3 5511fe1c6c25a3b8c020ce0e9aa5aa0fb76c3509` |
| Last code commit | `f27cf334`. After it, `915fd268` changes one test and `5511fe1c` the handoff |
| Round 1 | `docs/verification/COPY-DURABLE-REVIEW.md` on `claude/review-copy-durable` |
| Reviewer | Fresh context, implemented nothing here, didn't review round 1 |
| Built or run by me | **Nothing.** I read the code, the tests and the logs of the author's Linux runs |

## Round 1, finding by finding

| Finding | State |
| --- | --- |
| 1 (blocking), a new folder's own name | **Closed.** `copy_move_service.cpp:2142` asks through `isSaved`, the same rule as for files. A move goes on only after a "yes". Nested folders take the same path |
| 2, the first folder flush of an in-place write | Closed: `holdAndReplace` (line 1057) keeps the worse of both answers |
| 3, the replacing routes | Left open on purpose and written down in the handoff. Fine, because `confirmTransfer` refuses Overwrite. It has to be fixed before Overwrite is offered |
| 4 to 10 and the missing tests | Done or answered in the handoff. What is still missing is listed below |

## The questions of this round

**Can the original go, or "done" be reported, while something is unconfirmed?** I found no such path that the app can start, apart from the exception for Windows folders that the contract states.

- *Files:* contents, name and folder are each asked about before the outcome is recorded, before the item is reported, and before the original is removed.
- *Cancel, an error, a full drive, a drive that is pulled out:* the item fails or is cancelled, and the original stays.
- *Closing the app:* the worker is cancelled. If it is abandoned after five seconds, it removes no original that wasn't confirmed.
- *Trying again:* a new paste makes a new plan. Nothing is taken over from the failed attempt.
- *After a crash:* recovery never removes an original. When both files of a move are there, it settles nothing as done.
- *Without the journal:* the order and the questions are the same.

**A move to a drive that can't confirm.** It stops at the first such answer and keeps the originals. The rest is cancelled with the same reason, and the message says that copying works. The words are clear. The cut list is spent by then, so the person has to select the files again to copy them.

**An error that is reported only once.** Each first answer is kept: on the way through a large file (`gaveUp`), for the contents (`saveContents` caches it), and for the name and the folder (the worse one counts). On Windows the handles that are flushed have write access.

**Speed.**

| | Linux | Windows |
| --- | --- | --- |
| Small file | 2 flushes (file, folder) | 2 (the file twice, by the handle that is open anyway) |
| Large file | one more per 1 to 32 MB | the same |
| New folder | 1 | 0 |

The journal adds its batches of up to 64 files and one folder flush per operation. Nothing of this runs on the GUI thread. Note 1 is about Cancel.

**Removing after a failure.** It takes only the item's own temporary, a finished copy that is unchanged while the original is proven to be there, or a folder that this item made and that is empty (`rmdir`). It can't take the only copy.

## Notes, none blocking

### 1. Cancel can take several seconds with many files of up to 32 MB. Worth fixing soon

`copy_move_service.cpp:2335` to 2344

The step between two flushes follows the drive's speed, but only the flushes on the way are measured, not the last one of each file. After a fast start the step can be 32 MB. Every following file up to that size, which includes many RAW files, is then flushed in one go at its end, and the step never shrinks. When a USB stick's fast part is full and it writes about 5 MB/s, such a flush takes about 6 seconds (calculated, not measured). Cancel waits that long, and the progress jumps. Closing the app waits for five seconds at most, so it can then leave the worker behind during an ordinary copy.

**Fix:** measure the final flush too and carry the new step over to the next file. **Test:** several files below the step size with a slow flush; the step has to shrink from the second file on.

### 2. The answer "couldn't be asked" isn't in the contract and has no test

`Saved::NotAsked` (line 359) means that a file or folder couldn't be opened for the question. A move then fails with `NotConfirmed` and goes on with the next item, which is right. A copy is reported as done without the notice that "can't tell" gives. Contract point 9 knows only an error and "can't tell".

**Fix:** give the same notice, and add the answer to the contract. **Test:** see "Missing tests".

### 3. Recovery takes "couldn't be asked" for "yes" on Windows

`operation_journal_reconcile.cpp:97`: when the file can't be opened for writing, for example because it is read-only, `syncName` answers `Yes`. The copy service answers `NotAsked` in the same case. The comment gives the write-through rename as the reason, but `place()` renames through its open handle and flushes afterwards. No original is removed on this path.

**Fix:** answer `CannotTell`, and correct the comment.

### 4. Recovery settles a copy as done without asking for its name

`byPlace` (`operation_journal_reconcile.cpp:436` to 442) asks only while the temporary name is there too. When the app ended between the rename and the flush of the folder, only the final name is left, and a copy with the right size is settled as `Done` without a flush. Contract point 9 asks for one. No original is removed here either, and the journal isn't installed in the app yet.

**Fix:** ask `syncName(intent.target)` before `done(...)` as well, and look again at the next start after an error.

### 5. Items recorded ahead in a stopped folder have no reason in the journal

The contract says that the rest is `Cancelled` "with the same reason". Files inside a folder that were already recorded, but never ran, are closed by `Recording::finish` with an empty message (`mutation_journal.hpp:153`). Pass the reason on, or change the sentence.

### 6. An in-place write that fails half way puts the original back without a flush

`holdAndReplace`, line 1062, POSIX only. Setting the original aside was flushed; putting it back isn't. After a power cut within the next seconds the original could be under its `.~gb` name while the record says that nothing changed. No service calls `replaceInPlace` yet. Flush the folder there before one does.

### 7. Small things

- A folder that was recorded as `Done` and is then removed because the drive can't confirm its files (line 2175) stays `Done` in the record. Undo has to expect a folder that is gone.
- When the drive's answer changes in the middle of a photo with a sidecar, the two can end up in different folders. Nothing is lost.
- `linkCount` answers 0 both for a volume that counts no names and for a file that couldn't be opened (`removeName`, line 69).
- The description of the PR still says that nothing was built, and the queue row is still `planned`. The row also asks for the measured time per file, which is open.

## Missing tests

By reading, the new tests cover these faults, and each would fail without its fix: contents, name and folder for copies and moves; a new and a nested folder; the stop at the first "can't tell", including what the journal says; the first answer of an in-place write; one notice per transfer; the table of flush steps; the journal's own folder; and a file that recovery or the person puts back. Not covered:

1. `NotAsked` in the service. A destination that may be written but not listed (mode 0300, not as root) shows it: the move keeps its original and goes on, and the copy says what was decided for note 2.
2. A folder that was there before, merged into with Overwrite, stays when the flush fails (`created` in line 2140).
3. A folder of which some files were moved before the stop stays, and is reported as incomplete.
4. What the journal says about files of a stopped folder that never ran (note 5).
5. The flush step over several files (note 1).
6. The flush of a finished copy's name in recovery, lines 431 and 510. The tests cover the file that is put back, `restoreBackup`, `saveCopy` and the journal's folder, but not these two.
7. The real order of system calls, for example with `strace`. The tests see it only through the fault hook.

The author's run with one fix reverted at a time is still queued for this round, W11 and `oneLineThatBreaksTheRulesIsEnough` included. I didn't repeat it. Its result should be read before the merge: a fault that no test notices is a missing test.

## What ran

The author's runs on the Linux test machine, checked against their logs.

`e3449b41` didn't compile (a constant lambda with a changing capture); `f27cf334` fixes it. All twelve programs at `f27cf334`:

```text
 1/12 Test #15: file_operation_service ...........   Passed    0.98 sec
 2/12 Test #35: mutation .........................   Passed    0.10 sec
 3/12 Test #36: copy_move ........................   Passed    1.19 sec
 4/12 Test #37: copy_safety ......................   Passed    0.22 sec
 5/12 Test #38: operation_journal ................   Passed   17.87 sec
 6/12 Test #39: operation_journal_service ........***Failed   29.38 sec
 7/12 Test #50: translation_coverage_ui ..........   Passed   21.19 sec
 8/12 Test #57: asset_group ......................   Passed   11.66 sec
 9/12 Test #58: asset_group_ui ...................   Passed   66.00 sec
10/12 Test #76: distinct_names ...................   Passed    0.01 sec
11/12 Test #78: path_writes ......................   Passed    0.07 sec
12/12 Test #95: meta_roles .......................   Passed   16.68 sec
92% tests passed, 1 tests failed out of 12
```

The failure was one row, `aCopyThatTheDriveDidNotSaveIsNeverDone(folder, moving replace)`, with `Totals: 121 passed, 1 failed, 14 skipped`. It was a mistake in the test: its hook let the second replace fail too, so the message was a different one. At `915fd268`:

```text
1/1 Test #39: operation_journal_service ........   Passed   30.27 sec
100% tests passed, 0 tests failed out of 1
```

`git diff --name-only f27cf334 915fd268` names only `tests/operation_journal_service_tests.cpp`. So all twelve ran on the final code, and the program that changed ran again.

**Skipped on Linux.** In `operation_journal_service`, 14 rows: `aLeftoverIsADayOld` (5), `aNameThatEndsInADotIsLeftAlone` (1) and `aProgramThatHasTheCopyOpen` (8). The rows "name, …" and `oneRefusedNameDoesNotStopTheFolder` exist only on Windows. The other logs don't give the number of skipped rows. By reading, they skip some Windows rows, and no program skips everything. The move to another volume uses a memory file system there when the machine has one. It has no drive behind it, so it says nothing about a real flush.

## Merging

- **With `main` (`aa60bcec`):** no conflicts.
- **With PR 114 (`023fe9a2`):** `git merge-tree` reports no conflicts, but in `recordAhead` both PRs add the same question, so it is asked twice. That does no harm. The merged code should keep only 114's line, as the first one in the loop and before `QFileInfo`, which could describe a neighbour's file:

```cpp
const auto [source, target] = at(index);
if (name_guard::ambiguous({source, target})) continue; // refused when its turn comes. One such item would keep all of them from being recorded
const QFileInfo info(source);
if (copy_safety::entersFolder(info)) { if (index == from) ++index; break; }
if ((!info.isFile() && !copy_safety::isShortcut(info)) || ahead.contains(source) || sources.contains(source)
    || copy_safety::presenceOf(target) != copy_safety::Presence::Gone) continue;
```

The first line of `recordAhead` has to ask `!stopWhy.isEmpty()`; `stopped` no longer exists. In `processItem`, 114's `if (!proven && name_guard::ambiguous({src, destPath}))` has to stay as it is. Both are right in the merged text. I didn't compile the merged result. Removing the second question is a change of code, so it needs a look by a reviewer.

## Unverified until the Windows gate

All twelve programs above, at the head that is merged. Most important there:

- `operation_journal_service`: "name, …", `aProgramThatHasTheCopyOpen`, `aLeftoverIsADayOld`, `oneRefusedNameDoesNotStopTheFolder`
- `operation_journal`: `aFilePutBackIsSettledOnceItIsSaved`, and the row "a held name that is the target's in capitals"
- `copy_move`, with `GLANCELOT_CROSS_VOLUME_DIR` set to a folder on another volume
- with PR 114 merged, also `long_paths`, `long_paths_journal` and `long_paths_ui`

Also open: the time per file for many small and a few large files, a real slow USB stick, a network drive without a flush command, and a real power cut.
