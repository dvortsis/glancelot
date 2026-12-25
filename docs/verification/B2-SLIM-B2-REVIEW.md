# B2-SLIM-B2 review: the services follow the operation journal (PR 106)

**Verdict: CHANGES REQUIRED.** The review isn't finished: error injection at every step, timings and five mutations are still open.

- Head: `0b6372b485614eb86bf6dc35440592da2deae177` (`claude/b2-slim-b2`)
- Base: tree `0d3dc94016dfc5fa95f33120bf7ccff5b6c3f1a6`, from `git merge-tree --write-tree f8eb9f72 0b60bfa4`. Part 1 (`f8eb9f72`) is approved separately.
- Reviewer: fresh context, implemented nothing here.
- Everything marked "tried" ran on Windows, in temporary folders, with the reviewer's own probe programs. "Other volume" is the existing `BeforeRename` test hook, not a second drive.

## Blocking

### 1. The sweep deletes an unfinished copy that a record names, when its folder has another path

`unnamedFiles` (`operation_journal_reconcile.cpp`) looks for the whole path in the records. The same file under another path counts as unnamed.

Reproduction (tried):

1. With a journal installed, move `a.jpg` to another volume. At `FaultPoint::Place`, remove the original (as another program would) and return true, so that no name works. The complete copy stays as `.~gl*.tmp`, and the record names it.
2. Restart the journal and reconcile. Rename the parent folder, or make a junction to the folder.
3. Set `sweepClockAheadForTesting` to 25 hours and copy any other file into the folder by its new path.

```
same path:          [.~gl*.tmp, other.jpg], the only copy of the photo is there
folder renamed:     [other.jpg], the only copy of the photo IS GONE
through a junction: [other.jpg], the only copy of the photo IS GONE
```

A changed drive letter or a network path should do the same; not tried.

Fix (lead decision): the random file name is the identity, whatever the folder's path is now.

### 2. The old record closes before the new one is on disk

`claim` in `copy_move_service.cpp` (lines 1684-1685) settles the old item as Collision, "it goes on under another name", and only then records the new intent. If the process ends in between, the copy's only record is closed. Reconcile doesn't look at it again. Once the record is pruned, the sweep deletes the copy.

Reproduction (tried): enqueue a cross-volume move with `RenameBoth`. At the first `Place` of `a.jpg`, remove the original and create another file named `a.jpg` in the target. End the process at kill points 31 to 36 (journal Sync, MakeRoom, Scan, Append, Sync, Append). Then reconcile, set `retained` to 0, begin and complete another operation, and sweep at +25 hours.

```
xmove-gone #31 journal Sync | crash: to/.~gl*.tmp, to/a.jpg | reconcile: done 0 not started 2 unknown 0 | PROBLEM after prune+sweep: LOST a.jpg
```

Fix (lead decision): the new intent is durable before the old record closes.

### 3. A program that briefly has the new file open makes the copy fail (worse than main, without a journal too)

The rename to the photo's name fails when another program has the unfinished copy open without `FILE_SHARE_DELETE`. Removing the unfinished copy fails for the same reason, and nothing says so.

Reproduction (tried, no journal): at the first `AfterChunk`, open the new file with `GENERIC_READ` and `FILE_SHARE_READ | FILE_SHARE_WRITE`, and close it 150 ms or 1000 ms later. All four cases (copy and move, both times) gave the same:

```
base: p00000.jpg ok -> [p00000.jpg]
head: p00000.jpg FAILED Cannot open destination file for writing. -> [.~gl6e4bb8d3.tmp], original still there
```

Fix (lead decision): a short, bounded retry off the interface thread, a true message, and nothing left behind without a word.

### 5. `replaceInPlace` for a new sidecar overwrites a file that appeared meanwhile

With an empty `backupPath`, a sidecar that another program creates between the seal and the replace is replaced, and nothing of it is kept. No service calls this yet; C1B will.

Reproduction (tried): record a `SidecarWrite` intent for a sidecar that doesn't exist, seal it, and write a file under its name at `FaultPoint::Replace`.

```
replaceInPlace=1 | a.xmp='rating=4'   (the other program's content is gone)
```

Fix (lead decision): never overwrite a file that appeared meanwhile.

### 6. The plan signals hand out a reference to state that a receiver can free (use after free)

`CopyMoveService::planTransfer` ends with `emit transferPlanReady(id, d->ready->summary)`. Main passed a local copy. A receiver may answer by withdrawing or confirming the plan, which destroys `d->ready`; the next receiver then reads freed memory.

Hosted Linux on this head: 96 of 97 passed. `asset_group_ui` crashed twice, both times in `movingWithinOneFolderIsANoticeNotADialog` ("malloc_consolidate(): unaligned fastbin chunk detected", then a segmentation fault). In that test `TransferFlow.qml` answers the signal with `discardPlan()`, and the test's `QSignalSpy` is the next receiver. Seven earlier Linux jobs passed the test, one of them on part 1's head.

Reproduction (tried, Windows, MSVC address sanitizer): connect one receiver to `transferPlanReady` that calls `planTransfer` with an empty list, and a `QSignalSpy` after it. The same works for `renamePlanReady` and `planRename`.

```
transfer: heap-use-after-free, freed by planTransfer, called from the emit at copy_move_service.cpp:1498
rename:   heap-use-after-free, freed by planRename, called from the emit at mutation_service.cpp:313
```

The app has one receiver per signal, the QML flow, so users probably don't meet it today.

Fix: emit a local copy in all five places: `copy_move_service.cpp` 1498 and 1542, `mutation_service.cpp` 313 and 344, `file_operation_service.cpp` 434 (1542, 344 and 434 are from reading). Add a test in which the first receiver withdraws the plan and a second one reads the argument.

## Decided

### 4. Read-only files

| | Base | Head |
|---|---|---|
| Copy | the copy is writable | the copy is read-only |
| Move to another volume | the copy is writable, the original stays (`SourceKept`) | the copy is read-only, the original is removed |

Lead decision: accepted. The handoff and a test must name both, and a removal that fails must say so. The handoff names only the move.

## Not blocking

7. When the last copy gets a free name in `keepCopy`, the record still names the first target, and its message has no path. The file has a photo's name, so the sweep doesn't touch it. From reading.
8. Without a record, a last copy that can't get any name is swept after 24 hours. The handoff says so.
9. A same-volume folder move counts the whole tree for the record's size limit, though it records one rename. From reading.
10. On Linux file systems without `renameat2` and hard links, a crash can leave an empty file under the photo's name. From reading.
11. For the trash, a failed item is recorded with its batch of 64, not at once as the handoff says. From reading.
12. When an unfinished copy can't be removed, the message names the folder but not the file, which now has a temporary name.

## What survives a crash

The process ended itself at every call of the copy and journal test hooks: 1,002 kill points. After each one the probe checked the disk, reconciled twice, pruned the records and swept at +25 hours. 996 were clean; the 6 others are finding 2. "Clean" means that every photo and sidecar had a complete copy under its own name or a recorded one, and nothing unfinished had a photo's name. Power loss was not tried.

| Killed | On disk | After reconcile |
|---|---|---|
| Before the intents are durable | originals only | nothing to do |
| Intents durable, nothing started | originals only | not started |
| While copying | original, and an unfinished `.~gl*.tmp` that the record names | not started, unfinished copy removed |
| Copy: named, outcome not recorded | original and copy | done |
| Move to another volume: named, original still there | both | unknown, both stay |
| Move to another volume: original removed | copy | done |
| Original gone, name taken, new intent not durable | complete `.~gl*.tmp`, closed record | **can be swept later (finding 2)** |
| Original gone, no name works | complete `.~gl*.tmp`, open record | unknown, copy stays |
| Case-only rename, between its steps | the file under its recorded middle name | not started, old name back |
| Rename, new folder, same-volume move: done, not recorded | the new name | done |
| Trash: done, not recorded | in the (test) trash | done |
| Sidecar replaced, not recorded | new sidecar, old one under its backup name | done |
| Sidecar replace half done (1177, simulated) | old one under its backup name, new one as `.~gl*.tmp` | not started, old sidecar back |

RAW + JPEG + sidecar groups and folders were killed at every step too, with the same results per file. Cancelling at each of 396 steps (copy, and moves of files, a group and a folder to another volume) was clean.

## Tests

The four test programs on the unchanged head: `operation_journal_service_tests` 52 passed, `copy_move_tests` 27, `copy_safety_tests` 11, `asset_group_tests` 228, none failed.

The changed tests in `asset_group_ui_tests` and `b1_followup_ui_tests`: the change is right by reading. An unfinished copy no longer has the photo's name, so the old fault could not happen any more. The checks of the messages are unchanged.

| Mutation | Tests that failed |
|---|---|
| M1: the new name is not flushed before the original goes | none |
| M2: the folder is not synced before the original goes | `aMoveIsOnTheDiskBeforeItsSourceGoes` and 4 more |
| M3: the failure is recorded after the unfinished copy is removed | none |
| M4: the last copy goes when its name is taken | `theLastCopyNeverKeepsATemporaryName` |
| M5: the sweep judges age by the modified time | `testOverwriteRemovesCrashLeftover` |
| M6: items go on after outcomes were lost | none |
| M7: a finished copy replaces what has its name | `aNameTakenDuringTheCopyIsNotReplaced` and 3 more |
| M8: items that never ran are left open | `cancelDuringACopy` |
| M9: a taken backup name is reused | `aGivenBackupNameIsUsedAndNeverReused` |
| P9 (author's): a copy starts without its own record | `foldersAreRecorded`, `withoutAConfirmedNameItTakesTheNextOne` |

M1, M3 and M6 need a test, or a reason why there is none.
