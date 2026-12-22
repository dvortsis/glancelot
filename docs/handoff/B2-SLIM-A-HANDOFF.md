# B2-SLIM-A handoff: the operation journal engine

The engine of `docs/contracts/OPERATION-JOURNAL.md`, limited to what `docs/decisions/2026-12-21-b2-slim.md` marks as 1.0 part A. No service calls it yet, so the app behaves as before. It is tested against fakes and generated files.

| | |
| --- | --- |
| Branch, PR | `claude/b2-slim-a`, PR 38 |
| Original base | `af4b1a3` |
| `main` merged in at | `c26891d`, then `98455c1` after the round 3 fix (merge `3ab753c`, no conflicts) |
| Round 1 code tip | `d5db06a`, reviewed at `99e6227` |
| Round 2 code tip | `0fef051`, reviewed at `6261600` |
| Round 3 code tip | `c68aef8` (fix range: `git diff 6261600 c68aef8`) |
| Size | 3,197 lines added in code and tests, 1,577 of them tests; docs not counted |

## Round 3: the second review's findings

Review: `docs/verification/B2-SLIM-A-REVIEW-R2.md` on `claude/review-b2-slim-a-r2`.

| Finding | Fix |
| --- | --- |
| R2-1: a start that couldn't read the file forgot that our write never landed | An unresolved verdict records nothing, so `OriginalDisplaced` stays. The one exception adds knowledge to an item that is still open: a held file was found, or the original was just put back but couldn't be checked |
| R2-2: Dismiss deleted preimages that a cut record no longer mentions | `Core::mayRemove` looks at the preimages on the disk. Each must belong to an item with a known result, for Dismiss and pruning alike. Reconcile, Put back and Move to Trash treat a cut record as `Corrupt`, Dismiss returns `Conflict`, and its "not started" items are listed as unknown |
| Missing test: outcome before preimage | `preimageGoesOnlyAfterTheOutcomeIsWritten` |
| Slow near the size limit | With many interrupted operations, an item that waits for a measurement is about 3 to 7 times faster; with finished ones, about 1.4 times. It still happens on the calling thread; see below |

Checking every other place that writes a state from incomplete knowledge changed three more:

- A preimage that exists but can't be opened was recorded as "missing or damaged". Now the item is looked at again later. The same goes for a seal record that can't be read.
- A judged Unknown was not marked `final` when the service had already recorded Unknown, so a later start with other knowledge could judge it again. It is now always marked (`neededPreimageIsNeverDeleted`, "recorded as unknown").
- `remove` ignored a preimage it couldn't delete and removed the record anyway (the reviewer's note 2). Now the record stays, for another try, and Dismiss returns `Busy` (`preimageThatCannotGoKeepsItsRecord`, Windows).

### Deletions by input state

| Deletion | The record is cut short | A hash or file can't be read | Two starts with different knowledge |
| --- | --- | --- | --- |
| Pruning | The final state is the last line and is lost first, so it isn't pruned. A preimage that no intent names blocks it too | The item stays undecided or displaced, so the operation isn't prunable | A final Unknown and a displaced original stay as recorded |
| `dismiss` | Refused while a preimage belongs to no known result (`cutRecordKeepsItsPreimages`) | Refused, for the same reason (`unreadableFileLeavesTheRecordAsItIs`) | The record is read again under its lock, never from the index |
| Reconcile, sealed preimage | Without the seal record it counts as unsealed: next row | Nothing is recorded or deleted | "Not started" is synced first (`preimageGoesOnlyAfterTheOutcomeIsWritten`) |
| Reconcile, unsealed preimage | Goes only if the original has its recorded identity, size and time | Unreachable: nothing happens | The original is looked at again at each start |
| Reconcile, partial | Without its intent nothing names it, so it stays | Unreachable source or folder: it stays | It goes before the result is recorded: see "Evidence used up" below |
| Reconcile, extra hard link | Without its intent it stays | It stays unless both names can be read | The remaining name is the file itself |
| `trashBackup` (the user's action) | Refused as `Corrupt` if a preimage shows the cut | An original whose content can't be proven leaves the item Unknown, with its preimage | If the result can't be recorded, the next start finds the file gone and keeps the preimage |
| `begin` and `sealPreimage` failures | Not affected: they remove only what the same call created | The copy is dropped; the original is untouched | Not affected |
| `Log::open`, `Log::append` | Cut off a torn last line, or the bytes of the failed write; never a complete line | The log refuses to open or to write | Only under the operation's lock |
| Lock files, `probe.tmp`, `index.json` | No user data. No deletion is decided from the index | The index is rebuilt | The index is rebuilt |

Three limits remain:

- **Evidence used up.** Reconcile removes a partial, or moves an original back, before the result is on the disk. If it dies in between and the user then edits the file, the next start reads the edit as our result (Done). The preimage is then the version that the user replaced; the edited file is never touched. This is the open case of round 2 again, and the same file index evidence narrows it. An editor that saves by replacing the file changes the index, so that evidence doesn't cover everything.
- **A cut record is left alone as a whole.** Its intact items aren't resolved either, so an original held by one of them isn't put back automatically. The contract already treats a damaged record this way ("shown, never acted on"), but doesn't mention a cut one yet.
- **Lost lines that leave no trace.** If synced lines are lost at the end and no preimage points to them, nothing shows that the record is cut. If a line that marked an Unknown as `final` is lost, the next start judges that item again.

### Sealing speed, before and after

Single runs on the shared PC, inside a build slot. "Before" is `6261600`. The journal held 60 interrupted operations of 64 items; then one operation sealed 512 more items of 4 KiB. The less room is left, the more of the last items are refused.

| Room left | Refused | Items 1-400, slowest | | Items 501-512, average | | Slowest of all | |
| --- | --- | --- | --- | --- | --- | --- | --- |
| | | before | after | before | after | before | after |
| 3.06 MB | 25 | 1,156 ms | 401 ms | 2,261 ms | 506 ms | 2,798 ms | 924 ms |
| 3.09 MB | 18 | 1,172 ms | 220 ms | 2,283 ms | 314 ms | 2,763 ms | 439 ms |
| 3.12 MB | 11 | 1,227 ms | 201 ms | 2,340 ms | 333 ms | 3,335 ms | 479 ms |
| 3.15 MB | 3 | 1,396 ms | 208 ms | 1,373 ms | 224 ms | 2,673 ms | 428 ms |

With 60 finished operations and 1,000 items, the slowest item went from 429 ms to 299 ms. Items that don't wait for a measurement take 4 to 6 ms, as before. Two changes did this: an unchanged record isn't read again (`sealingDoesNotSlowDown`), and preimage sizes come from the folder listing.

**What is left for part B.** No running total was built: other processes add and remove files too, so keeping it right needs its own design. A measurement still makes one item wait, on the worker thread that calls `sealPreimage`. In a full journal each refused item still costs up to two measurements. The time grows with the number of records and preimages in the journal. The refusal rule is unchanged. A folder listing can show an old size for a file that another process still has open, but a running operation is charged for its whole grant, which is written before the copy starts. So the limit holds as before.

### Round 3 fail-before evidence

One protection removed at a time, rebuilt, run, restored. The last two rows ran with the tests of `c68aef8`, the others at `7e7ef6d`; production code is the same.

| Protection removed | Failing cases | Test functions |
| --- | --- | --- |
| An unresolved verdict records nothing | 4 | `unreadableFileLeavesTheRecordAsItIs` (all three causes), `restoredFileThatCannotBeReadIsNotDoneLater` |
| A file just put back is noted as "did not land" | 1 | `restoredFileThatCannotBeReadIsNotDoneLater` |
| An unreadable preimage is not a damaged one | 1 | `unreadableFileLeavesTheRecordAsItIs` |
| The outcome is written before the preimage goes | 1 | `preimageGoesOnlyAfterTheOutcomeIsWritten` |
| A preimage without an intent blocks deletion, and a cut record is not claimed | 6 | `cutRecordKeepsItsPreimages` |
| A cut record is not claimed | 6 | `cutRecordKeepsItsPreimages` |
| A cut record's items are shown as unknown | 6 | `cutRecordKeepsItsPreimages` |
| An Unknown item's preimage blocks deletion | 8 | `neededPreimageIsNeverDeleted`, `cutRecordKeepsItsPreimages` |
| An empty record with preimages is kept (both checks) | 1 | `fullJournalRefusesInsteadOfDeleting` |
| An unchanged record is not read again | 1 | `sealingDoesNotSlowDown` |
| A judged Unknown is always final | 1 | `neededPreimageIsNeverDeleted` |
| A preimage that can't be deleted keeps its record | 1 | `preimageThatCannotGoKeepsItsRecord` |

One mutation survived: judging an item whose name was taken during the move back. It is the first of two checks; the later one never lets a write that did not land be Done.

### Round 3 test output

Windows 11, MSVC, Release, at `3ab753c` (with `main` merged in):

```text
1/2 Test #37: copy_safety ......................   Passed    0.69 sec
2/2 Test #38: operation_journal ................   Passed   22.19 sec
operation_journal: Totals: 100 passed, 0 failed, 1 skipped, 0 blacklisted, 22129ms
```

The skip is `crashBetweenLinkAndUnlink`, which is POSIX-only.

## Round 2: the review's findings

Review: `docs/verification/B2-SLIM-A-REVIEW.md` on `claude/review-b2-slim-a`.

| Finding | Fix |
| --- | --- |
| B1: pruning and Dismiss could delete the last copy | Pruning takes only finished operations in which every item has a known result. `dismiss` returns `Conflict` while an Unknown item has a preimage. Both go through one function, `Core::mayRemove`, which reads the operation file itself |
| B2: Put back on another file | Refused with `Conflict`, and nothing changes. If the file is the original but was edited while held, it is put back and the item stays Unknown, with its preimage |
| A write that never landed read as Done | With the partial still there it is Unknown, and the partial and preimage stay |
| Sealing slowed with every item | Room is granted ahead and written to the record. Figures below |
| A message promised a copy that may not exist | It is said only when a sealed copy exists |
| A swapped card could be judged | Each intent records the volume of its target's folder (`folderVol`). On another volume the item is looked at again later |
| A source edited after the crash lost its partial | Size and time are compared too before a partial is removed |
| Mutations M2, M5, M11 | `changedCopyIsNotDone`, `nameTakenDuringTheMoveBackIsKept`, `foreignEditIsNotOurResult` |

Following every deletion turned up three more ways to lose a last copy, all fixed:

- After a failed replace whose held file vanished, another program's file at the name was judged Done, which made the preimage prunable. A write known not to have landed is now never Done, and that Unknown is marked `final`, so no later start judges it again.
- Move to Trash on a file that was not the original recorded Failed, with the same effect. It is now Unknown.
- A record left empty by the file system counted as "never started", and pruning deleted its preimages. It is now shown as damaged and kept.

### What the journal deletes, and on what proof

Round 3 adds one condition to pruning and `dismiss`: every preimage on the disk must belong to an item with a known result.

| Where | What goes | Proof needed | Test |
| --- | --- | --- | --- |
| Pruning by count | Record and preimages of the oldest finished operations | The operation finished, every item has a known result, no file is held | `neededPreimageIsNeverDeleted`, `onlyPointerToAPartialIsNotPruned`, `displacedOriginalIsPutBackNextStart`, `failedMoveBackIsReportedNotRetried` |
| Pruning by size | The same | The same. If that is not enough, the new operation or item is refused with `LimitExceeded` and nothing is deleted | `fullJournalRefusesInsteadOfDeleting`, `sizeLimitHolds` |
| `dismiss` | Record and preimages of one operation | The user asked, it is finished or reconciled, no file is held, and no Unknown item has a preimage | `neededPreimageIsNeverDeleted`, `killPoints` |
| Reconcile, sealed preimage | One preimage | The original's checksum equals the preimage's, and "not started" is on the disk first | `killPoints`, `preimageOutlivesACrashInReconcile` |
| Reconcile, unsealed preimage | One incomplete copy | The original still has its recorded identity, size and time | `killPoints` (sidecar, copied), `foreignEditIsNotOurResult` (before the seal) |
| `sealPreimage` fails | The copy it was making | Nothing may touch the original before the seal succeeds | `changedFileIsNotSealed`, `sizeLimitHolds` |
| `begin` fails | The new record | No intent was accepted, so nothing was changed | `failedWriteNeverDamagesTheRecord`, `refusedWithoutAJournal` |
| Record without a header | The record | `begin` never returned, and there are no preimages for it. With preimages it is kept as damaged | `fullJournalRefusesInsteadOfDeleting` |
| Reconcile, partial (beside the user's file) | One partial | The source is unchanged by identity, size and time, or the partial is a second name of the placed file | `killPoints`, `changedCopyIsNotDone`, `partialIsKeptWhenItsSourceIsGone` |
| Reconcile, extra hard link | One name | Both names are proven to be one file with at least two links | `crashBetweenLinkAndUnlink` (POSIX) |
| After an undo | Nothing in 1.0 | There is no undo in 1.0. In 1.1 the undone operation is finished, so the pruning rule covers it | None |

**One case the evidence can't settle:** the process dies right after the seal, before a partial exists, and another program then edits the file. Reconcile still reads that as Done, as the contract's table says. If the operation had also recorded a final state, its preimage can be pruned. Part B settles it; see "For B2-SLIM-B".

### Sealing 1,000 items

One operation, 4 KiB files, batches of 64, measured on the shared PC from inside one build slot. Average milliseconds per item, syncs included:

| Items | Seal | | Items | Seal |
| --- | --- | --- | --- | --- |
| 1-100 | 4.88 | | 501-600 | 4.56 |
| 101-200 | 4.88 | | 601-700 | 4.93 |
| 201-300 | 4.46 | | 701-800 | 7.73 |
| 301-400 | 5.72 | | 801-900 | 4.97 |
| 401-500 | 4.70 | | 901-1000 | 5.13 |

The review measured 42 ms for items 1-100 and 233 ms for items 301-400. The journal is now measured about once per doubling of the bytes sealed, instead of once per item. `sealingDoesNotSlowDown` counts the measurements, not the time. When the journal is nearly full, it is measured once per batch, and once or twice per item only when a whole batch no longer fits. The measuring code is not in the repository, to keep the PR under its size limit.

### Round 2 fail-before evidence

| Protection removed | Failing cases | Test functions |
| --- | --- | --- |
| Pruning skips Unknown items | 7 | `neededPreimageIsNeverDeleted`, `onlyPointerToAPartialIsNotPruned` |
| `dismiss` refuses while an Unknown item has a preimage | 6 | `neededPreimageIsNeverDeleted` |
| Put back moves only the original | 1 | `neededPreimageIsNeverDeleted` |
| An edited original is not "not started" | 1 | `neededPreimageIsNeverDeleted` |
| Trashing another file keeps the item Unknown | 1 | `neededPreimageIsNeverDeleted` |
| A write that did not land is never Done | 2 | `neededPreimageIsNeverDeleted` |
| A final Unknown is not judged again | 1 | `neededPreimageIsNeverDeleted` |
| An empty record with preimages is kept | 1 | `fullJournalRefusesInsteadOfDeleting` |
| A partial still there means the replace did not land | 2 | `foreignEditIsNotOurResult` |
| A copy of another size is not Done (M2) | 1 | `changedCopyIsNotDone` |
| A move back never replaces (M5) | 1 | `nameTakenDuringTheMoveBackIsKept` |
| A file edited before the seal is noticed (M11) | 1 | `foreignEditIsNotOurResult` |
| A partial is kept when its source was edited | 1 | `changedCopyIsNotDone` |
| Another volume at the same path is not judged | 1 | `otherVolumeAtTheSamePlaceIsNotJudged` |
| The message matches what is kept | 3 | `foreignEditIsNotOurResult` |
| Room is granted ahead | 1 | `sealingDoesNotSlowDown` |
| Granted room counts for others | 1 | `sealingDoesNotSlowDown` |
| The held file's identity is checked | 2 | `otherFileAtTheHeldNameStays`, `neededPreimageIsNeverDeleted` |
| The pass is recorded | 36 | `killPoints`, `twoProcessesResolveOnce`, `replacedSourceStaysUnknown`, `cancelledReconcileContinuesNextStart` and 5 more functions |
| Dismiss and pruning skip held files | 4 | `killPoints`, `displacedOriginalIsPutBackNextStart`, `vanishedHeldFileIsNoFinding`, `failedMoveBackIsReportedNotRetried` |
| Pruning skips interrupted operations | 2 | `failedMoveBackIsReportedNotRetried`, `sealingDoesNotSlowDown` |

These ran at `b9907fd`, except the message, interrupted, held-file and "did not land" rows, which were rerun after the later test changes. Production code is the same in all of them. The sealing figures are from the same code.

One mutation survived: `mayRemove` alone accepting a record without a header that has preimages. It is the second of two checks for the same thing, and removing the first one makes `fullJournalRefusesInsteadOfDeleting` fail.

### Round 2 test output

Windows 11, MSVC, Release, at `0fef051`:

```text
1/2 Test #37: copy_safety ......................   Passed    1.10 sec
2/2 Test #38: operation_journal ................   Passed   38.82 sec
operation_journal: Totals: 85 passed, 0 failed, 1 skipped, 0 blacklisted, 38734ms
```

The skip is `crashBetweenLinkAndUnlink`, which is POSIX-only.

## What is there

| File | Content |
| --- | --- |
| `src/app/operation_journal.cpp` | `OperationJournal` and `Operation`: locks, begin, intents, preimage sealing, outcomes, listing, pruning |
| `src/app/operation_journal_format.cpp` | Records, checksums, the append-only log, the read-back scan |
| `src/app/operation_journal_reconcile.cpp` | The file system looks, the held-file table, the per-kind table, and the actions Put back and Move to Trash |
| `src/app/operation_journal_internal.hpp` | Private declarations and the test hooks |
| `src/app/copy_safety.hpp` | Test seam only: `noFileIndexHookForTesting` and `reportsNoFileIndex()` |
| `include/glancelot/operation_journal.hpp` | Comments only: `reconcile` (R3-N8), and `restoreBackup` and `dismiss` for the round 2 decisions |
| `cmake/ViewerSources.cmake`, `cmake/OperationJournalTests.cmake`, `CMakeLists.txt` | Source list, test target, one include line |
| `tests/operation_journal_tests.cpp` | Tests 1 to 13 of the decision |

### Order of writes

1. `begin`: the header is written and synced before any intent.
2. `recordIntents`: up to 64 intents, then one sync. The caller may change only items whose call returned `Ok`.
3. `sealPreimage`: when the granted room is used up, a new grant is written and synced. Then the copy is written and synced, then its checksum record is written and synced. Only then may the item touch the original.
4. `recordOutcomes`, then `setState`: each is synced before it returns.
5. Reconcile removes partials before it records the outcome, and preimages after. A crash between the steps repeats safe work and never loses the last copy.

A failed sync makes that log refuse further writes. A failed write is cut off again, so it can't damage the record.

### Threads and I/O

**Every public call blocks on disk I/O and must run on a worker thread, never the UI or render thread.** That includes `open`, `list` and `items`. `begin`, `recordIntents`, `sealPreimage`, `recordOutcomes` and `setState` sync. `reconcile` also opens files on the user's volumes, which can be slow or offline; it checks its stop token between items and resumes at the next start. It does not hold the journal-wide lock while it looks at those volumes.

### For B2-SLIM-B

- **Leftover backup beside a finished item.** The engine looks for a held file only while an item is undecided or displaced, or its operation was interrupted. The service must remove the backup before it records Done or Failed, or record Unknown or `OriginalDisplaced`.
- **`list()` can drop old Corrupt operations.** It returns the newest 200 by default, and kept operations can exceed that. The restart report must ask for more.
- **Pruning reconciled interrupted operations** with no file held and nothing unknown is part B's, with its own condition in `mayRemove`.
- A target that compiles the journal sources also needs `file_operation_service.cpp`, for `platform_trash::make()`.
- **The lead's answers.** (1) The report offers "Save a copy", and "Discard" behind a confirmation. (2) The open case reads as Unknown when an unchanged file index proves that our replace never landed, with the contract change. (3) An unreachable drive is reported once, and again only when its state changes.
- **The second reviewer's notes:**
  1. An original stays hidden under its held name after its folder is renamed and then gets its name back. The item is a final Unknown, so there is no finding, and the message doesn't name the hidden file. After a case-only rename, Dismiss removes the only pointer to it. Name the held path, or look again.
  2. Dismiss could leave a preimage behind. Fixed in round 3.
  3. A read-only partial is never cleaned up. It is looked at again at every start, and Dismiss refuses.
  4. Messages: Put back on an edited file promises a preimage even if there is none. "Preimage" is not a word for users. With the seal record cut off, the text can say that there is no copy of the earlier content while the copy is on the disk.
  5. The contract's Copy and Move table still says that a partial is removed when its source is gone or edited. The code keeps it.
  6. This handoff was wrong about a partial with the source's path. Corrected under "Decisions taken".
- **Sealing speed:** see "What is left for part B" in round 3.
- `replaceFileAtomically` does not take the recorded `backupPath` yet. That plumbing, and its kill test, is test 16 in part B. The children here do the replace steps by hand on the recorded names. One Windows test calls the real `ReplaceFileW`.

## Round 1 test output

Windows 11, MSVC, Release, at `d5db06a`:

```text
$ ctest -R '^(operation_journal|copy_safety)$'
1/2 Test #37: copy_safety ......................   Passed    0.70 sec
2/2 Test #38: operation_journal ................   Passed   19.67 sec
100% tests passed out of 2

operation_journal: Totals: 69 passed, 0 failed, 1 skipped, 0 blacklisted, 19606ms
SKIP : crashBetweenLinkAndUnlink() Windows moves the file back in one step (MoveFileExW); the link and unlink pair exists only on POSIX.
```

Linux, GCC, Release, `548624e`, in the project's Docker build image as a user without root rights:

```text
PASS   : killPoints(case killed at intent)
PASS   : killPoints(case killed at away)
PASS   : killPoints(case killed at mutated)
SKIP   : windowsReplaceKeepsTheRecordedFileAsBackup() ReplaceFileW exists only on Windows.
PASS   : crashBetweenLinkAndUnlink()
PASS   : refusedWithoutAJournal()
Totals: 69 passed, 0 failed, 1 skipped, 0 blacklisted, 4536ms
```

The first six lines are an excerpt. `crashBetweenLinkAndUnlink` is the POSIX part of test 11.

Hosted CI on `548624e` is green: `guard`, `core` on Ubuntu and Windows, `viewer` (MSVC, full suite), `linux-viewer` (full suite) and `ci-ok`. Its Linux log names only whole test programs, not single cases.

### Where each acceptance test is

| Decision test | Cases in `operation_journal_tests.cpp` |
| --- | --- |
| 1 Format | `recordsRoundTrip`, `tornLastLineIsCutOffByReconcileOnly`, `damageInTheMiddleIsNeverActedOn`, `futureVersionIsReadOnly`, `tooLargeIsRefusedBeforeAnything`, `failedWriteNeverDamagesTheRecord`, `indexIsOnlyACache` |
| 2 Reading items | `itemsArePaged`, `freshProcessListsInterruptedOperations` |
| 3 Durability order | `killPoints`, `everythingIsSyncedBeforeTheCallerGoesOn`, `unsafeIntentsAreRefused` |
| 4 Restart | `runningOperationIsLeftAlone`, `twoProcessesResolveOnce`, `replacedSourceStaysUnknown`, `finishedWithoutAnOutcomeIsResolved`, `cancelledReconcileContinuesNextStart`, `killPoints` (trash) |
| 5 CreateFolder, Rename | `killPoints` (folder, rename, case) |
| 6 No file index | `volumeWithoutFileIndex`, `heldFileWithoutFileIndexIsKept` |
| 7 Offline volume | `offlineFolderIsLookedAtAgain`, `missingNeedsProof`, `partialIsKeptWhenItsSourceIsGone` |
| 8 Held files | `displacedOriginalIsPutBackNextStart`, `occupiedNameIsReported`, `otherFileAtTheHeldNameStays`, `vanishedHeldFileIsNoFinding`, `failedMoveBackIsReportedNotRetried`, `unrecordedHeldFileIsNeverTouched` |
| 9 Reported, not retried | `failedMoveBackIsReportedNotRetried`, `occupiedNameIsReported`, `heldFileGoesToTheGivenTrash` |
| 10 Preimages | `killPoints` (sidecar, new-sidecar), `damagedPreimageStaysUnknown`, `changedFileIsNotSealed`, `preimageOutlivesACrashInReconcile`, `volumeWithoutFileIndex`, `sizeLimitHolds` |
| 11 In-place replace | `killPoints` (sidecar, away), `windowsReplaceKeepsTheRecordedFileAsBackup`, `crashBetweenLinkAndUnlink` (POSIX) |
| 12 Bounds | `pruningKeepsWhatIsNeeded`, `sizeLimitHolds`, `displacedOriginalIsPutBackNextStart` (finished, holds a file), `failedMoveBackIsReportedNotRetried` (reconciled, interrupted) |
| 13 Refusal | `refusedWithoutAJournal` |

The crash cases start a child process that ends itself with `TerminateProcess` or `SIGKILL` at a named step. The parent checks that it really was killed there.

## Round 1 fail-before evidence

The engine is new, so the evidence is the reverse: one protection is removed at a time, the test program is rebuilt and run, and the source is restored. Each line names the protection removed and the cases that then fail.

| Protection removed | Failing cases | Test functions |
| --- | --- | --- |
| Intents are written before the change | 55 | `recordsRoundTrip`, `tornLastLineIsCutOffByReconcileOnly`, `futureVersionIsReadOnly`, `failedWriteNeverDamagesTheRecord`, `indexIsOnlyACache` and 19 more functions; the program then ends on an uncaught exception |
| Each append is synced | 2 | `failedWriteNeverDamagesTheRecord`, `everythingIsSyncedBeforeTheCallerGoesOn` |
| The preimage's record is written | 6 | `recordsRoundTrip`, `killPoints`, `everythingIsSyncedBeforeTheCallerGoesOn`, `volumeWithoutFileIndex`, `occupiedNameIsReported` |
| The preimage is synced before its record | 2 | `recordsRoundTrip`, `everythingIsSyncedBeforeTheCallerGoesOn` |
| Held files are looked for | 14 | `killPoints`, `twoProcessesResolveOnce`, `volumeWithoutFileIndex`, `heldFileWithoutFileIndexIsKept`, `offlineFolderIsLookedAtAgain` and 6 more functions; the program then ends on an uncaught exception |
| The held-file table runs before the content table | 5 | `killPoints`, `offlineFolderIsLookedAtAgain`, `occupiedNameIsReported`, `vanishedHeldFileIsNoFinding` |
| Partials are removed | 4 | `killPoints` |
| A partial is kept when its source is gone | 1 | `partialIsKeptWhenItsSourceIsGone` |
| A case-only rename reads the name's real spelling | 2 | `killPoints` |
| "Gone" needs proof | 1 | `missingNeedsProof` |
| Unreachable is not "gone" | 3 | `offlineFolderIsLookedAtAgain` |
| A move back is tried once | 1 | `failedMoveBackIsReportedNotRetried` |
| The held file's identity is checked | 1 | `otherFileAtTheHeldNameStays` |
| POSIX: an extra name is recognised | 1, on Linux | `crashBetweenLinkAndUnlink` |
| An occupied name is not replaced | 1 | `occupiedNameIsReported` |
| The trash's answer is checked | 1 | `heldFileGoesToTheGivenTrash` |
| Preimages go only after the outcome is recorded | 1 | `preimageOutlivesACrashInReconcile` |
| The preimage's checksum is checked | 1 | `damagedPreimageStaysUnknown` |
| Size and time match where there is no file index | 5 | `volumeWithoutFileIndex` |
| A replaced source is noticed | 1 | `replacedSourceStaysUnknown` |
| The pass is recorded | 32 | `killPoints`, `twoProcessesResolveOnce`, `replacedSourceStaysUnknown`, `cancelledReconcileContinuesNextStart`, `offlineFolderIsLookedAtAgain` and 2 more functions |
| The stop token is honoured | 1 | `cancelledReconcileContinuesNextStart` |
| A running operation is left alone | 2 | `runningOperationIsLeftAlone`, `twoProcessesResolveOnce` |
| A torn last line is cut off | 1 | `tornLastLineIsCutOffByReconcileOnly` |
| A failed write is cut off | 1 | `failedWriteNeverDamagesTheRecord` |
| Damage in the middle is Corrupt | 1 | `damageInTheMiddleIsNeverActedOn` |
| A newer version is read-only | 1 | `futureVersionIsReadOnly` |
| `begin` checks the size | 1 | `tooLargeIsRefusedBeforeAnything` |
| Dismiss and pruning skip held files | 4 | `killPoints`, `displacedOriginalIsPutBackNextStart`, `vanishedHeldFileIsNoFinding`, `failedMoveBackIsReportedNotRetried` |
| Dismiss and pruning skip unfinished work | 5 | `runningOperationIsLeftAlone`, `finishedWithoutAnOutcomeIsResolved`, `offlineFolderIsLookedAtAgain` |
| At most 200 finished operations, and no fewer without need | 6 | `damageInTheMiddleIsNeverActedOn`, `offlineFolderIsLookedAtAgain`, `failedMoveBackIsReportedNotRetried`, `pruningKeepsWhatIsNeeded` |
| The size limit holds | 1 | `sizeLimitHolds` |
| Unsafe intents are refused | 1 | `unsafeIntentsAreRefused` |
| A file changed while it is sealed is refused | 1 | `changedFileIsNotSealed` |
| `begin` reports a failed write | 1 | `failedWriteNeverDamagesTheRecord` |
| `begin` needs the journal lock | 1 | `refusedWithoutAJournal` |
| A finished state is final | 1 | `recordsRoundTrip` |
| Only recorded names are removed (mutation: every `.~gl*` beside the target) | 1 | `unrecordedHeldFileIsNeverTouched` |
| Pruning skips interrupted operations, reconciled ones too | 1 | `failedMoveBackIsReportedNotRetried` |
| A file can match its record at all | 41 | `recordsRoundTrip`, `tornLastLineIsCutOffByReconcileOnly`, `failedWriteNeverDamagesTheRecord`, `killPoints`, `everythingIsSyncedBeforeTheCallerGoesOn` and 17 more functions |

All 40 make at least one case fail: 39 on Windows, and the hard-link one on Linux, since that code is POSIX-only. The Linux failure:

```text
FAIL!  : crashBetweenLinkAndUnlink() 'report.backups.empty()' returned FALSE. ()
Totals: 68 passed, 1 failed, 1 skipped, 0 blacklisted, 4752ms
```

Two gaps came up on the way, and both are closed:

- With the second look at a file being sealed removed, all tests still passed. `dbba34c` adds that case.
- No test pruned past a finished operation that still holds a file, or past a reconciled interrupted one. `d5db06a` adds both, in `displacedOriginalIsPutBackNextStart` and `failedMoveBackIsReportedNotRetried`.

The mutations these cases concern, and the two about recorded names and matching, were run with the new cases. The others ran at `548624e`. Production code is the same in all of them.

## Grant check

Round 3 changes only `src/app/operation_journal*.{hpp,cpp}`, `tests/operation_journal_tests.cpp` and this handoff. `git diff --name-only 98455c1 3ab753c` lists the ten files under "What is there", this handoff and `docs/contracts/OPERATION-JOURNAL.md`, which was granted for the round 2 decisions together with the header's comments. The queue row is not touched. There is no new third-party library, no network use and no UI, so the UI design skills did not apply.

## Decisions taken

**Records**

- "Not started" is recorded as `Outcome::Pending`. `notStarted` also counts items without an intent, `Skipped` and `Cancelled` ones, and the undecided items of an operation that is still running.
- Outcome records carry one extra field, `held`, with the backup state. That is how "tried once, then only reported" survives a restart.
- A Corrupt operation is listed as `Interrupted` with `reconciled` false; `items` returns its good part with `Corrupt`. A file that holds only a torn header is not listed, and pruning removes it.
- A failed sync ends that log. The alternative, trying again, can report success for data that was lost.
- Intents that could endanger a file are refused up front. A partial with the same path as the source is not among them; reconcile refuses to delete the source itself, which it can tell on volumes with a file index.

**Reconcile: when in doubt, keep the file and say so**

- "Gone" needs proof: a folder above it was opened on the recorded volume. Without that it is unreachable and is looked at again at the next start.
- A partial is kept, and the item stays Unknown, when its source is gone, replaced or edited. This is stricter than the contract's row, because the partial may then be the only copy.
- An original that is gone after an in-place write, or a preimage that is missing or damaged, stays Unknown, and the preimage is kept if there is one.
- A copied folder that is present stays Unknown, because there is no size to compare. A moved or renamed folder whose source is gone is Done.
- Intents with `overwritten`, and `BatchRename`, stay Unknown. They are 1.1 work.
- The extra name left by a crash in a move back is removed only when the file has at least two names. On POSIX, folders and volumes without hard links use a rename that can't replace.
- `sealPreimage` refuses a file that changed since the plan.
- An operation that ended but has undecided items is resolved too. Its state is not reopened.

**Limits**

- Interrupted operations are never pruned, as the contract says, even after they are reconciled. Part B changes that.

## Open questions for the lead

None. The three from round 2 are answered, and the answers are under "For B2-SLIM-B".

## Unverified

- Real power loss. The tests trace the order of the syncs and kill processes; they don't cut power.
- Real network shares and real volumes without a file index. Both are injected.
- macOS. The code has POSIX paths, but nothing was built there.
- A POSIX volume whose device number changes across a restart. It would read as unreachable, so nothing would be touched.
- Speed with 100,000 items.
- Reconcile reads an operation's record only after it takes that operation's lock. `twoProcessesResolveOnce` covers the outcome, but no mutation isolates that order.
- Round 3 on Linux. The local Ubuntu has no CMake or Qt, so round 3 was built and run on Windows only. Hosted `linux-viewer` was green on round 2 (`6261600`) and pending for round 3 when this was written.
- A real swapped card. The test changes the volume in the record instead.
- Sealing times on a quiet PC, on slow disks and with large files.
