# B2-SLIM-A handoff: the operation journal engine

The engine of `docs/contracts/OPERATION-JOURNAL.md`, limited to what `docs/decisions/2026-12-21-b2-slim.md` marks as 1.0 part A. No service calls it yet, so the app behaves as before. It is tested against fakes and generated files.

| | |
| --- | --- |
| Branch, PR | `claude/b2-slim-a`, PR 38 |
| Original base | `af4b1a3` |
| `main` merged in at | `c26891d` |
| Code tip | `548624e` (review diff: `git diff c26891d 548624e`; this handoff follows it) |
| Size | 10 files, 2,659 lines added and 1 removed, 1,174 of them tests |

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

Windows 11, MSVC, Release, at `548624e`:

```text
$ ctest -R '^(operation_journal|copy_safety)$'
1/2 Test #37: copy_safety ......................   Passed    0.65 sec
2/2 Test #38: operation_journal ................   Passed   19.00 sec
100% tests passed out of 2

operation_journal: Totals: 69 passed, 0 failed, 1 skipped, 0 blacklisted, 18945ms
SKIP : crashBetweenLinkAndUnlink() Windows moves the file back in one step (MoveFileExW); the link and unlink pair exists only on POSIX.
```

Linux, case by case: **still running** in a container. Until it is here, only the whole `operation_journal` pass in hosted `linux-viewer` covers Linux.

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
| 12 Bounds | `pruningKeepsWhatIsNeeded`, `sizeLimitHolds` |
| 13 Refusal | `refusedWithoutAJournal` |

The crash cases start a child process that ends itself with `TerminateProcess` or `SIGKILL` at a named step. The parent checks that it really was killed there.

## Fail-before evidence

The engine is new, so the evidence is the reverse: one protection is removed at a time, the test program is rebuilt and run, and the source is restored. Each line names the protection removed and the cases that then fail.

The run with case names is **still in progress**; the list goes here.

## Grant check

`git diff --name-only c26891d 548624e` lists the ten files above and nothing else. All are in the packet's grant. The queue row is not touched. There is no new third-party library, no network use and no UI, so the UI design skills did not apply.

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
3. The PR is 2,659 lines, over the 1,500 aim and under the 3,000 limit. I kept it whole, because most of the tests need the record format and reconcile together.

## Unverified

- Real power loss. The tests trace the order of the syncs and kill processes; they don't cut power.
- Real network shares and real volumes without a file index. Both are injected.
- macOS. The code has POSIX paths, but nothing was built there.
- A POSIX volume whose device number changes across a restart. It would read as unreachable, so nothing would be touched.
- A copy to a POSIX mount point that is not mounted at the next start. The destination's volume is not recorded, so the target can read as absent.
- Speed with 100,000 items.
