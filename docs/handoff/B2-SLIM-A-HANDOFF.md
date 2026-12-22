# B2-SLIM-A handoff: the operation journal engine

The engine of `docs/contracts/OPERATION-JOURNAL.md`, limited to what `docs/decisions/2026-12-21-b2-slim.md` marks as 1.0 part A. No service calls it yet, so the app behaves as before. It is tested against fakes and generated files.

| | |
| --- | --- |
| Branch, PR | `claude/b2-slim-a`, PR 38 |
| Original base | `af4b1a3` |
| `main` merged in at | `c26891d` |
| Code tip | `d5db06a` (review diff: `git diff c26891d d5db06a`; the handoff is the only other change). Production code is unchanged since `548624e` |
| Size | 10 files, 2,677 lines added and 1 removed, 1,192 of them tests, without this handoff |

## What is there

| File | Content |
| --- | --- |
| `src/app/operation_journal.cpp` | `OperationJournal` and `Operation`: locks, begin, intents, preimage sealing, outcomes, listing, pruning |
| `src/app/operation_journal_format.cpp` | Records, checksums, the append-only log, the read-back scan |
| `src/app/operation_journal_reconcile.cpp` | The file system looks, the held-file table, the per-kind table, and the actions Put back and Move to Trash |
| `src/app/operation_journal_internal.hpp` | Private declarations and the test hooks |
| `src/app/copy_safety.hpp` | Test seam only: `noFileIndexHookForTesting` and `reportsNoFileIndex()` |
| `include/glancelot/operation_journal.hpp` | Comment on `reconcile` only (R3-N8) |
| `cmake/ViewerSources.cmake`, `cmake/OperationJournalTests.cmake`, `CMakeLists.txt` | Source list, test target, one include line |
| `tests/operation_journal_tests.cpp` | Tests 1 to 13 of the decision |

### Order of writes

1. `begin`: the header is written and synced before any intent.
2. `recordIntents`: up to 64 intents, then one sync. The caller may change only items whose call returned `Ok`.
3. `sealPreimage`: the copy is written and synced, then its checksum record is written and synced. Only then may the item touch the original.
4. `recordOutcomes`, then `setState`: each is synced before it returns.
5. Reconcile removes partials before it records the outcome, and preimages after. A crash between the steps repeats safe work and never loses the last copy.

A failed sync makes that log refuse further writes. A failed write is cut off again, so it can't damage the record.

### Threads and I/O

**Every public call blocks on disk I/O and must run on a worker thread, never the UI or render thread.** That includes `open`, `list` and `items`. `begin`, `recordIntents`, `sealPreimage`, `recordOutcomes` and `setState` sync. `reconcile` also opens files on the user's volumes, which can be slow or offline; it checks its stop token between items and resumes at the next start. It does not hold the journal-wide lock while it looks at those volumes.

### For B2-SLIM-B

- A target that compiles the journal sources also needs `file_operation_service.cpp`, for `platform_trash::make()`.
- `replaceFileAtomically` does not take the recorded `backupPath` yet. That plumbing, and its kill test, is test 16 in part B. The children here do the replace steps by hand on the recorded names. One Windows test calls the real `ReplaceFileW`.

## Test output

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

## Fail-before evidence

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

`git diff --name-only c26891d d5db06a` lists the ten files above and this handoff, nothing else. All are in the packet's grant. The queue row is not touched. There is no new third-party library, no network use and no UI, so the UI design skills did not apply.

## Decisions taken

**Records**

- "Not started" is recorded as `Outcome::Pending`. `notStarted` also counts items without an intent, `Skipped` and `Cancelled` ones, and the undecided items of an operation that is still running.
- Outcome records carry one extra field, `held`, with the backup state. That is how "tried once, then only reported" survives a restart.
- A Corrupt operation is listed as `Interrupted` with `reconciled` false; `items` returns its good part with `Corrupt`. A file that holds only a torn header is not listed, and pruning removes it.
- A failed sync ends that log. The alternative, trying again, can report success for data that was lost.
- Intents that could endanger a file are refused up front, for example a partial with the same path as the source.

**Reconcile: when in doubt, keep the file and say so**

- "Gone" needs proof: a folder above it was opened on the recorded volume. Without that it is unreachable and is looked at again at the next start.
- A partial is kept, and the item stays Unknown, when its source is gone or replaced. This is stricter than the contract's row, because the partial may then be the only copy.
- An original that is gone after an in-place write, or a preimage that is missing or damaged, stays Unknown, and the preimage is kept if there is one.
- A copied folder that is present stays Unknown, because there is no size to compare. A moved or renamed folder whose source is gone is Done.
- Intents with `overwritten`, and `BatchRename`, stay Unknown. They are 1.1 work.
- The extra name left by a crash in a move back is removed only when the file has at least two names. On POSIX, folders and volumes without hard links use a rename that can't replace.
- `sealPreimage` refuses a file that changed since the plan.
- An operation that ended but has undecided items is resolved too. Its state is not reopened.

**Limits**

- Interrupted operations are never pruned, as the contract says, even after they are reconciled. See question 1.

## Open questions for the lead

1. Reconciled operations stay `Interrupted`, are never pruned, and 1.0 shows no Dismiss. They pile up slowly and count toward the 1 GiB limit. May pruning take reconciled ones that hold no file and have nothing unknown? I recommend yes. It changes one line and needs the contract's agreement.
2. An item on a drive that never comes back is reported as unknown at every start. Is that acceptable for 1.0, or should part B's report offer a way to end it?
3. The PR is about 2,670 lines, over the 1,500 aim and under the 3,000 limit. I kept it whole, because most of the tests need the record format and reconcile together.

## Unverified

- Real power loss. The tests trace the order of the syncs and kill processes; they don't cut power.
- Real network shares and real volumes without a file index. Both are injected.
- macOS. The code has POSIX paths, but nothing was built there.
- A POSIX volume whose device number changes across a restart. It would read as unreachable, so nothing would be touched.
- A copy to a POSIX mount point that is not mounted at the next start. The destination's volume is not recorded, so the target can read as absent.
- Speed with 100,000 items.
- Reconcile reads an operation's record only after it takes that operation's lock. `twoProcessesResolveOnce` covers the outcome, but no mutation isolates that order.
- The cases added in `dbba34c` and `d5db06a` were run on Windows. The Linux container run is from before them, so their Linux result is hosted `linux-viewer` on this PR's head, pending when this was written.
