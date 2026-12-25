# B2-SLIM-B2 review: the services follow the operation journal (PR 106)

**Verdict: CHANGES REQUIRED.** Findings 1, 2, 3, 5, 6 and 7 must be fixed; 4 is decided. This is the finished first round.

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

The crashing test itself passes under the sanitizer, because only Qt's own libraries, which aren't instrumented, touch the freed summary there. With one more line in that test that reads the spy's argument, the sanitizer reports the same fault; with a local copy in the emit, the same run is clean. The Linux crash itself was not reproduced, since there is no Linux build here, but "unaligned fastbin chunk" fits a reference count changed in a freed block.

The app has one receiver per signal, the QML flow, so users probably don't meet it today.

Fix: emit a local copy in all five places: `copy_move_service.cpp` 1498 and 1542, `mutation_service.cpp` 313 and 344, `file_operation_service.cpp` 434 (1542, 344 and 434 are from reading). Add a test in which the first receiver withdraws the plan and a second one reads the argument.

### 7. Copying many small files is slower than main

Lead's limit without a journal: about 20 %. Measured on Windows: six rounds, base and head in turn, 4,000-byte files, median with the spread in brackets, in ms. Other sessions were building at the same time, so the spread is wide.

| | Copy 1,000 files | Move 600, same volume | Move 200, file by file | Copy 1 file into a folder of 10,000 |
|---|---|---|---|---|
| Base | 2888 (2340-4186) | 631 (369-847) | 948 (572-1313) | 8 (4-13) |
| Head, no journal | 4324 (3974-5160) | 811 (525-1442) | 1332 (1120-2648) | 48 (33-125) |
| Head, journal installed | 4742 (3535-5850) | 1114 (739-1524) | 1979 (1128-2673) | 78 (67-192) |
| Head without the final rename | 2887 (2195-3540) | 537 (437-605) | 954 (780-1223) | 34 (30-50) |
| Head without `keepReadOnly` | 3416 (2671-4084) | 637 (529-919) | 1285 (1032-2203) | 42 (27-76) |
| Head without the sweep | 3792 (3493-5488) | 768 (439-1730) | 1542 (1156-1923) | 6 (5-13) |
| Head without the flush of the new name | 3650 (3153-5160) | 624 (515-792) | 1092 (676-1566) | 32 (29-57) |

- **Copy:** head took 1.23 to 1.85 times as long as base in the same round (median 1.39), slower in all six. With the journal the median was 1.69.
- **The step that costs it is the final rename.** Without it, the median equals base. The variant writes to the final name directly, so it also leaves out the second name. `keepReadOnly` may cost something too, but the spread is too wide to say.
- **One file into a large folder:** the sweep lists the whole folder for every copy, which main did only for Overwrite. That is about 40 ms for 10,000 files, and is gone without the sweep.

The rename is what keeps an unfinished file from having the photo's name, so it can't just go. Cheaper ways to try: rename through the handle that is already open (`SetFileInformationByHandle`), and list only `.~gl*.tmp` in the sweep. Not tried.

## Decided

### 4. Read-only files

| | Base | Head |
|---|---|---|
| Copy | the copy is writable | the copy is read-only |
| Move to another volume | the copy is writable, the original stays (`SourceKept`) | the copy is read-only, the original is removed |

Lead decision: accepted. The handoff and a test must name both, and a removal that fails must say so. The handoff names only the move.

## Not blocking

8. When the last copy gets a free name in `keepCopy`, the record still names the first target, and its message has no path. The file has a photo's name, so the sweep doesn't touch it. From reading.
9. Without a record, a last copy that can't get any name is swept after 24 hours. The handoff says so.
10. A same-volume folder move counts the whole tree for the record's size limit, though it records one rename. From reading.
11. On Linux file systems without `renameat2` and hard links, a crash can leave an empty file under the photo's name. From reading.
12. For the trash, a failed item is recorded with its batch of 64, not at once as the handoff says. From reading.
13. When an unfinished copy can't be removed, the message names the folder but not the file, which now has a temporary name.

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

RAW + JPEG + sidecar groups and folders were killed at every step too, with the same results per file. Cancelling at each of 396 steps (copy, and moves of files, a group and a folder to another volume) was clean. So was an injected error at each of 569 steps (copy, both kinds of move, a group, a folder, rename, case-only rename, trash). At two steps in each, nothing had been touched and the probe saw no end of the batch within 4 seconds. That fits the service asking again, which the author's `...AsksOnceWhenItCannotBeRecorded` tests check; the probe didn't check it. The move whose original disappears had no such step.

Unfinished copies in the folder view, from reading: the name starts with a dot and `.tmp` isn't an image type, so one is never listed as a photo; with hidden files shown it is listed as a file. The watcher compares whole snapshots, so the finished name shows up as a new file.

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
| P10 (author's): the last copy is taken back | `aFailedCopyIsTakenBackOnlyWhileTheSourceIsThere` |
| P11 (author's): the last copy keeps its temporary name | `theLastCopyNeverKeepsATemporaryName` and 2 more |
| P13 (author's): a move whose original stayed counts as done | `aMoveWithFailures` |
| P17 (author's): a failure is not written at once | `aFailureIsRecordedBeforeTheNextItem` |
| P18 (author's): the replace deletes what it set aside | `aGivenBackupNameIsUsedAndNeverReused`, `anEditBetweenTheSealAndTheReplaceSurvives` |

P6 and P30 make no test fail. The author's reasons are right by reading: `recordOutcomes` checks the displaced original itself, and `removeBackup` refuses unless the new content is at its name.

M1, M3 and M6 need a test, or a reason why there is none. They don't block by themselves, but round 2 needs an answer.

## Hosted run

Run 51777975439 on this head: `guard`, `fuzz-smoke` and both `core` jobs passed. `linux-viewer` failed (finding 6). The Windows `viewer` job was cancelled during its tests, so it says nothing.

## Not verified

- Power loss, and a real second volume, network drive, FAT or exFAT drive.
- `ReplaceFile` error 1177 for real. By Microsoft's documentation the replacement then already has the target's attributes and streams; the simulation leaves that out. The handling of the names is right.
- Anything on Linux beyond the hosted log.
- `asset_group_ui` and `b1_followup_ui` as a whole on Windows. The 20 plain repeats of `asset_group_ui` were not run, because the sanitizer had found the fault.
- A full disk: only injected write errors and journal append errors were tried.
- Hard links and symbolic links: no probe of the reviewer's. A junction was tried only for finding 1.
- Without a journal, the order of results, progress and messages were not compared with main one by one. The existing `copy_move_tests` and `asset_group_tests` pass.
- Commits after `0b6372b4`.

## For round 2

Repeat the reproductions of findings 1, 2, 3, 5 and 6, all kill points of the moves whose target name is taken (with and without the original), and the timings. After the fix of finding 2, two open records name the same unfinished copy for a moment; reconcile must handle a crash there.
