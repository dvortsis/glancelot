# B2-SLIM-B2 review, round 2: the services follow the operation journal (PR 106)

**Verdict: APPROVED.** Nothing blocks. Findings 1 to 7 of round 1 are closed. The notes below are for the lead and for part 3.

- Head: `f5410dd1928821d8f6a86a167822626b9b85b13f` (`claude/b2-slim-b2`), code `a27fc4ca`.
- Round 1: `docs/verification/B2-SLIM-B2-REVIEW.md` on `claude/review-b2-slim-b2` (`67affac7`).
- Fix diff: `git diff 91f96df2 f5410dd1`. The tree `91f96df2` is `git merge-tree --write-tree 0b6372b4 c24483a6`.
- Reviewer: fresh context, implemented nothing here. "Tried" means that it ran on Windows, in temporary folders of its own. "Other volume" is the `BeforeRename` test hook, not a second drive.

## Round 1's findings

The last column is the reviewer's own mutation: the fix taken out, the program rebuilt and run.

| Finding | Now | Without the fix |
|---|---|---|
| 1. A sweep by whole path | Closed. Tried: same path, folder renamed, through a junction. The only copy is there each time | `theLastCopyWithoutANameKeepsItsRecord` fails (renamed, another path) |
| 2. The old record closes first | Closed. Tried: no loss at any kill point (below) | `aCopyThatNeedsAnotherNameSurvivesAnyCrash` fails (gone, there) |
| 3. Another program has the copy open | Closed. Tried: copy and move, held 150 and 1000 ms, all four finish | `aProgramThatHasTheCopyOpen` fails (soon, both) |
| 5. A new sidecar replaces one that appeared | Closed. Tried: the other program's file stays, the write fails and says why | `aNewSidecarNeverReplacesOne` fails |
| 6. Plans by reference | Closed in all five places, by reading | `aWithdrawnPlanCanStillBeRead` fails (transfer; the other places were not mutated) |
| 7. Speed | Closed, see "Speed" | |

4 (read-only files) was a decision. Tried: a copy is read-only, a move's copy is too and its original goes. When the original can't be removed, the message says so (test).

## The sweep

Each line is one leftover-like item and one sweep. Tried, on NTFS:

| Item | Result |
|---|---|
| Ours, 25 hours old by the clock hook | removed |
| Ours, 23.9 hours; or this PC's clock 48 hours behind | stays |
| Creation and change time set back 30 hours, no clock hook | removed |
| The same, then renamed to our name just now | stays |
| Nine similar names (`.~gb`, capitals, one digit more or less, another ending) | all stay |
| Read-only | stays |
| A second name (hard link) of a photo | that name goes, the photo stays |
| A folder or a junction with our name | stays, and so does its content |
| Open elsewhere for writing, whatever it shares | stays |
| Open elsewhere for reading, not sharing deletion | stays |
| Rewritten with the same size and modified time, swapped, or made read-only between the look and the removal | stays |

By reading:

- **Windows:** the file, its times and its attributes are compared on the handle that also removes it. That handle doesn't share writing, so a running copy of any process refuses it, also over a share that enforces sharing modes, and also from an older version, which had its file open for writing too.
- **Linux:** the comparison is on the descriptor, with `O_NOFOLLOW` and an exclusive `flock`. The name is looked at again right before `unlink`. The moment between the two can't be closed on POSIX; the name is random, so another file getting it there isn't realistic. An older version takes no `flock`, and some shares may not pass it on. There, a copy that was paused for a day could lose its unfinished file. It then fails, and its original stays.
- **Records** are read after the listing, and an intent is durable before its file exists. So a later record can't be about a file that was already a day old.

## The thread

By reading, and with the tests `closingInTheMiddleOfASweep` and `theProgramEndsInTheMiddleOfASweep`:

- The task owns the folder name, the stop token and a function that owns the journal's path. It touches no service and no journal object.
- The shared objects it may reach (mutex, set of running copies, name pattern, both hooks) are never destroyed; the two counters are plain atomics.
- A pool whose thread still hangs after 1 s is left behind, not deleted. The stop flag is looked at again after the wait, so a late answer removes nothing.
- Closing: the window position is written before the services are destroyed, so a hanging drive can't lose it.
- The sweep is started from the copy worker. The GUI thread meets it only when closing, for 1 s at most.

## What survives a crash

The program ended itself at every step of the copy and journal hooks. After each one the probe checked the disk, reconciled twice, pruned and swept at +25 hours.

```
copy 51, xmove 84, samemove 29, xgroup 87, copyfolder 127, xfolder 185, samefolder 59, xmove-taken 99, xmove-gone 99,
xmove-gonenoname 65, rename 15, case 21, folder 12, trash 14, sidecar 35, sidecar1177 35:  1,017 kill points, with problems=0
The same with the copy closed before its rename (RenameOpen fails): xmove-gone 98, xmove-taken 98, copy 54:  250, with problems=0
```

Round 1 had six problems in `xmove-gone`; there are none now. With two open records for one copy, reconcile answers "unknown" and keeps the copy when the original is gone, and removes the unfinished copy when the original is there.

For the moves to another volume, the copy, the group, the folder and the same-volume move, the probe ran again with a stricter check, and with a foreign file exactly as long as the photo whose name it takes: every file recorded as done must have the photo's own content under its recorded name, and a move's original must be gone.

```
TOTAL kills=222 with problems=0, Done items checked=198
TOTAL kills=412 with problems=0, Done items checked=311
TOTAL kills=196 with problems=0, Done items checked=146    (closed before the rename)
```

## Speed

Twelve rounds, all versions in turn, 4,000-byte files, performance cores. Other builds ran at times. Median in ms (spread); the ratio is the median within a round.

| | Copy 1,000 files | Move 600, same volume | Move 200, file by file | 1 file into a folder of 10,000 |
|---|---|---|---|---|
| Base | 2614 (1882-3533) | 528 (338-1173) | 656 (501-982) | 4 (3-9) |
| This head, no journal | 2922 (2611-4477), 1.08 | 588 (502-883), 1.20 | 1010 (874-1284), 1.58 | 5 (3-8) |
| This head, with a journal | 3789 (2891-4361), 1.29 | 966 (758-1425), 1.70 | 1222 (1004-1476), 1.68 | 32 (27-111) |
| Round 1's head, no journal | 3050 (2423-3643), 1.18 | 528 (371-633), 0.91 | 1060 (841-1216), 1.56 | 31 (26-49) |

Copying is within the lead's limits, without and with a journal. The file-by-file move pays for the flush that stays by decision. The same-volume move's code didn't change in this round, so its 1.20 is probably noise.

## Tests

On the unchanged head, Windows: `operation_journal_service_tests` 84 passed, `copy_move_tests` 27, `copy_safety_tests` 11, `asset_group_tests` 228, none failed.

Hosted run 51836523572 on this head: `guard`, `fuzz-smoke`, both `core` jobs and `linux-viewer` passed. This round's Linux code was compiled and run there:

```
 36/100 Test  #36: copy_move .........................   Passed    0.68 sec
 37/100 Test  #37: copy_safety .......................   Passed    0.11 sec
 38/100 Test  #38: operation_journal .................   Passed    3.89 sec
 39/100 Test  #39: operation_journal_service .........   Passed   11.93 sec
 57/100 Test  #57: asset_group .......................   Passed    8.38 sec
 58/100 Test  #58: asset_group_ui ....................   Passed   44.18 sec
100% tests passed, 0 tests failed out of 100
```

The hosted Windows `viewer` job was still running when this was written. It isn't part of this verdict; `ci-ok` needs it.

Mutations of the sweep and what is near it, besides those in the first table (`operation_journal_service_tests` and `copy_move_tests`):

| Mutation | Tests that failed |
|---|---|
| N1: the age is not looked at again at the removal | none; a changed file already differs |
| N2: the file is not compared again | `aLeftoverIsLookedAtAgainBeforeItGoes` |
| N3: the removal shares writing | `aRunningCopyOfAnotherWindowIsNoLeftover` |
| N4: own running copies are not looked up at the removal | none; the open file refuses it on Windows |
| N5: nor in the listing | `testOverwriteSweepSkipsInFlightTemporaryInAnyCase` |
| N6: links and folders are not told apart | none; the listing leaves folders out. A link to a file would go itself, not its target |
| N7, N8: only the creation time, or only the change time, counts | **none** |
| N9: one hour is enough | **none** |
| F3b: the open copy isn't renamed through its handle, but closed first | none. The copy is still opened with the right to delete, which is what keeps other programs out in the row "never"; the handoff's Q5 takes that away too |
| N10: no stop right before the removal | `closingInTheMiddleOfASweep` and 2 more |
| N11: backups count as temporaries | `testOverwriteTemporaryNaming` and 5 more |
| N12: the last copy gets a free name without a record | **none** |
| N13: a journal folder that can't be opened counts as none | `aFullJournalKeepsThePartialsItNames` |
| N14: a damaged record is passed over | `aFullJournalKeepsThePartialsItNames` |
| N16: cancelling doesn't end the waiting | none |
| N17: a stopped look at the records answers with what it has | none; the stop is looked at again before each removal |

Round 1 asked for tests, or reasons, for three mutations that survived. All three are caught now:

| Mutation | Tests that failed |
|---|---|
| M1: the new name is not flushed before the original goes | `anUnrecordedMoveToAnotherDriveIsVerifiedFirst` |
| M3: a failure is recorded after its copy went | `aFailureIsRecordedBeforeItsCopyGoes`, `aProgramThatHasTheCopyOpen` |
| M6: the operation goes on after outcomes were lost | `nothingRunsAfterOutcomesWereLost` |

No fixed sleeps without a reason in the new tests. They clean up after themselves.

## Not blocking

1. **For the lead, before part 3 calls `install()`:** the sweep asks only the journal of its own account on its own computer. Tried: a kept copy without a name of its own, recorded in another journal, was removed after 24 hours, as one without any record is. The rule of December 24 says "only when it is sure that nothing points to it", so this needs a decision, or a sentence in the contract and the handoff. It doesn't block this part: no journal is installed yet, and age alone deciding without one was accepted. One cheap way to mark a kept copy for everyone: make it read-only when it can't get a name. The sweep already leaves read-only files alone on Windows; Linux would need the check.
2. **Tests for the age limit:** N7, N8 and N9 survive, because every test jumps 25 hours. The contract's test list has "a temporary younger than 24 hours survives", so near the edge that line has no test. The behaviour is right (table above). A test with 23 hours, and one with an old creation time and a fresh change time, belong in part 3 or earlier. The same goes for N12.
3. When the last copy gets a free name after the original is gone, its new intent has no size or identity. A crash right after that is reported as unknown, although the copy is complete. That errs on the safe side.
4. In the root of a drive, the message shows two separators before the temporary name (`folderOf` already ends in one there). By reading.

The new messages in `TransferFlow.qml` are understandable without knowing the program: what happened, where the copy is, what to do.

## Merging with the open branches

`git merge-tree` has no conflicts with `lead/integrate-15b` (`88ae0c87`), `claude/long-paths-2` (`53324f9c`) and `claude/a2-background` (`a235b026`). What the later one must do:

**`lead/integrate-15b`** (also part of `long-paths-2`): `path_writes_tests` will fail. By running its rules over the merged tree, 23 lines of `copy_move_service.cpp` have neither a guard nor a reason, and three entries no longer match:

- No longer there: `MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH`, `if (!released_) QFile::remove(path_);`, `if (QFile::remove(path)) ++removed;`.
- `replaceWithoutMerge`: three `MoveFileExW` lines (called by `replaceFileAtomically`, which asks).
- `TemporaryCopy`: `create` on both systems, its clean-up, and the three removals in `discard`. It is a file of our own, and `processItem` asked about its folder.
- `whyNot` (opens with `DELETE`, changes nothing), `makeReadOnly`, `syncName`, `giveName` on both systems, and `renameOpen`. Source and target were asked about by `processItem`. `placeNewFile`, which a sidecar write will use, reaches `giveName` without that question; there `recordIntents` refuses such a path.
- The sweep's `removeLeftover` on both systems, in a folder that `processItem` asked about, and the POSIX rename to a backup name.

**`claude/long-paths-2`**: planning uses `detail::readTarget`, but the journal's `intentFor` and `identityAt` in `copy_move_service.cpp` still use `snapshotTarget`, which doesn't find paths of 260 or more characters. A copy from such a path would be recorded without size and identity. By reading, nothing is lost, but after a crash it is "unknown", and its unfinished copy stays. Both must use `readTarget`, with a test. Reconcile's own look uses the `\\?\` form and is fine.

**`claude/a2-background`**: nothing in the shared files. Run the UI tests of both on the merged head.

## Not verified

- Power loss, a real second volume, FAT, exFAT, and real network shares, including `flock` and sharing modes on them.
- Cloud placeholder files. One with the offline attribute and our name is removed like any other. The name is ours.
- A symbolic link with our name on Windows: this account may not create one. By reading it stays, because it is opened as itself and refused.
- A drive that really hangs. The tests hold the thread at a hook.
- Linux beyond the hosted run: the existing WSL has no Qt, and nothing was installed.
- The merged trees were not built.
