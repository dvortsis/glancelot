# B2-SLIM-B1 handoff: what the services need from the journal

Part 1 of 3 of B2-SLIM-B. It settles everything the queue row lists under "To settle before a service uses the journal", in the engine, the contract and their tests. No service calls the journal yet, so the app behaves as before.

| | |
| --- | --- |
| Branch, PR | `claude/b2-slim-b1`, PR 100 |
| Base | `a3df49fc` (`main`) |
| Code tip | `ed79b61c`; the commits after it change documents only |
| Size | 493 lines added and 225 removed in code, 495 added and 14 removed in tests; documents not counted |
| Next | `claude/b2-slim-b2` (the services), `claude/b2-slim-b3` (the notice and the restart report), stacked on this |

## What changed, point by point

| Asked for | Done | Test |
| --- | --- | --- |
| Discard for the six kinds that can't be pruned or dismissed | `discard`, `keptCopies` and `saveCopy`. The seven data rows below cover the six kinds of `B2-SLIM-A-REVIEW-R3.md` and an empty record that still has a copy. A full journal refuses `begin`, and accepts it after the discard | `discardRemovesWhatNothingElseCan`, `keptCopyCanBeSaved` |
| `OriginalDisplaced` recorded before the partial is removed | Rule in the contract and header. The engine also proves results by content, so a service that gets the order wrong still can't lose a copy | `foreignFileAfterAFailedReplaceIsNotOurs` |
| Measuring no longer blocks `list()` and other windows | `Core::withRoom` reads records and deletes files without a lock. `journal.lock` is held for a folder listing, what changed since, and the small write that uses the room | `measuringBlocksNobody` |
| Cut records | Reported like damaged ones, with the held path; the contract describes them | `damagedRecordNamesTheHeldFile` (cut) |
| An Unknown failed replace, then another program's file at the name | Never Done, never pruned (seed 7237 of round 3) | `foreignFileAfterAFailedReplaceIsNotOurs`, eight rows |
| A held original edited before it is put back | The protection existed without a test (M11 of round 3) | `originalEditedWhileHeldKeepsItsPreimage` |
| Pruning of reconciled operations | They count as history when nothing is held or unknown | `resolvedOperationsArePruned`, `failedMoveBackIsReportedNotRetried` |
| A drive that never returns | Reported once, and again when what is out of reach changes. A cancelled start doesn't count as having reported it | `heldFileOnAnAbsentDriveIsReportedOnce`, `offlineFolderIsLookedAtAgain` |
| The leftover backup beside a finished operation | `recordOutcomes` looks at the item's held names | `leftoverBackupIsNoticed`, `originalOnAPulledCardIsPutBack`, `leftoverOfAFailedReplaceIsDescribed` |
| `list()` keeps old Corrupt operations | `max` bounds finished history only | `pruningKeepsWhatIsNeeded` |
| A read-only source moved across drives | Engine half: a read-only partial can be removed. Keeping the attribute on the copy and removing the read-only source is `CopyMoveService`, in part 2 | `readOnlyPartialIsRemoved` (Windows) |

### The six kinds of kept records

| Round 3 row | Data row of `discardRemovesWhatNothingElseCan` |
| --- | --- |
| File gone, final Unknown | `file gone` |
| Record cut short | `cut short` |
| Record damaged in the middle | `damaged` |
| Partial that can't be deleted | `partial that can't go`. A read-only one now goes, so a folder with the partial's name stands for the ones that still can't |
| Drive that never comes back | `drive gone` |
| Preimage that can never be read | `preimage unreadable` |
| (not in the table) an empty record beside a copy | `empty` |

The seventh row of that table, "interrupted, everything resolved", is pruned now.

`discard` refuses a running operation, a newer version's record, and a record whose file is still at a held name. All three are tested.

## Format and released readers

**Nothing was ever shipped.** The repository has no tag and no GitHub release, the app target doesn't compile the journal, and no service calls it. So no user has a journal. The format stays version 1 all the same: every change is an extra key on an existing record type, which the reader of B2-SLIM-A ignores.

- `preimage.result`: the checksum of the new content. A record without it can't prove Done, so such an item becomes Unknown and its copy stays.
- `state.waiting`: which items were out of reach when that was last reported.
- A `preimage` line without a copy (empty `sha256`, `bytes` 0) for a new sidecar.

`BackupState::RecordDamaged` is only ever reported, never written.

## Decisions taken

1. **Results are proven by content.** `sealPreimage` now runs after the new content is complete at its temporary name, hashes it, and records the checksum. Done needs exactly that content at the name. The alternative was a finer list of circumstances in which other content may count as ours; three review rounds each found a hole in such a list. Cost: one hash of a sidecar and no extra sync. For a transform of a 10 MB photo it is one extra read in the worker.
2. **A new sidecar is sealed too,** without a copy and without a sync. If a power cut loses that line, the item is reported as unknown, and nothing of the user's depends on it.
3. **`discard` refuses while a file is at a held name,** because the record is the only pointer to it. The user puts it back or trashes it first; for a damaged record they move it by hand. A drive that can't be read doesn't block it, so the confirmation in part 3 has to name the path.
4. **Damaged and cut records stay untouched,** and are reported at every start until they are discarded. Acting on their intact lines was rejected: a lost later line may have said something else.
5. **`recordOutcomes` looks at held names itself** instead of reconcile searching finished operations, which would wake every drive they touched at each start. If the item isn't Done and its own name isn't proven present, it is recorded as `OriginalDisplaced`, so the next start looks and puts it back.
6. **Deleting runs under the operation's lock only.** Two windows that prune at the same time may each drop one more finished operation than needed. That loses history, never a needed copy.
7. **`list(max)` puts attention first.** The result can be longer than `max` when more operations than that need attention.
8. **A read-only partial's attribute is cleared only while it has one name,** and is set again if the file still can't be removed.
9. **Messages** name the hidden file when a photo's folder was renamed meanwhile, and no longer say "preimage".
10. **A resumed scan** (only the added lines of a record) is used only when it ends exactly at the end of a healthy record. Anything else is read again in full.

## Open question for the lead

**Discard can become unreachable for the records that fill the journal.** An item whose result stays unknown is reported once, and the decision of December 21 says that the report can't be reopened. My proposal for part 3: when `begin` or `sealPreimage` answers `LimitExceeded`, show the kept records again, with Save a copy and Discard. The engine provides what that needs (`list().needsAttention`, `keptCopies`). It doesn't change this PR.

## For parts 2 and 3

- `sealPreimage` and `begin` still do I/O on the calling thread, so they stay off the GUI thread.
- An item removes its own held file before its outcome is recorded; otherwise it is reported as a leftover.
- `Reconciled::unreachable` counts held files too. A held file on an absent drive is reported as a finding, not as an operation.
- "Displaced" can be out of date for one start (round 3, point 5): the report should look before it says that a file is hidden.

## Fail-before evidence

One place in the engine changed at a time, rebuilt, `operation_journal_tests` run, source restored. The unmutated run passes. Each row lists the tests that failed.

| Protection removed | Tests that failed |
| --- | --- |
| A1: any other content counts as the result | `editAfterACutReconcileIsNotOurs`, `foreignFileAfterAFailedReplaceIsNotOurs` |
| A2: any new sidecar counts as ours | `editAfterACutReconcileIsNotOurs` |
| A3: seal without the new content | `changedFileIsNotSealed` |
| A4: seal over a sidecar that appeared | `sidecarThatAppearedIsNotSealed` |
| A5: in-place write without a partial | `unsafeIntentsAreRefused` |
| B1: leftovers not looked for | `leftoverBackupIsNoticed`, `leftoverOfAFailedReplaceIsDescribed`, `originalOnAPulledCardIsPutBack` |
| B2: an away original is only a leftover | `leftoverBackupIsNoticed`, `originalOnAPulledCardIsPutBack` |
| B3: out of reach is only a leftover | `originalOnAPulledCardIsPutBack` |
| B4: the finding repeats the item message | `leftoverOfAFailedReplaceIsDescribed` |
| C1: hidden name not in the message | `strandedOriginalIsNamed` |
| C2: read-only partial stays | `readOnlyPartialIsRemoved` |
| D1: interrupted ones never pruned | `failedMoveBackIsReportedNotRetried`, `resolvedOperationsArePruned` |
| D2: unknown ones pruned | `discardRemovesWhatNothingElseCan`, `onlyPointerToAPartialIsNotPruned`, `strandedOriginalIsNamed` |
| E1: damaged not reported | `damageInTheMiddleIsNeverActedOn`, `damagedRecordNamesTheHeldFile` |
| E2: damaged: held file not named | `damagedRecordNamesTheHeldFile` |
| E3: damaged: lost items not unknown | `damageInTheMiddleIsNeverActedOn` |
| F1: discard ruled by the pruning rule | `damagedRecordNamesTheHeldFile`, `discardRemovesWhatNothingElseCan` |
| F2: discard ignores a held file | `damagedRecordNamesTheHeldFile`, `discardRemovesWhatNothingElseCan` |
| F3: discard of a newer record | `discardRemovesWhatNothingElseCan` |
| G1: copy into the journal folder | `keptCopyCanBeSaved` |
| G2: unchecked copy not said | `keptCopyCanBeSaved` |
| G3: half copy stays | `keptCopyCanBeSaved` |
| H1: records read under the lock | `measuringBlocksNobody` |
| I1: list drops old records that need attention | `pruningKeepsWhatIsNeeded` |
| I2: list drops old damaged records | `damageInTheMiddleIsNeverActedOn`, `discardRemovesWhatNothingElseCan`, `pruningKeepsWhatIsNeeded` |
| J1: unreachable reported at every start | `heldFileOnAnAbsentDriveIsReportedOnce`, `offlineFolderIsLookedAtAgain` |
| J2: waiting not recorded | `heldFileOnAnAbsentDriveIsReportedOnce`, `offlineFolderIsLookedAtAgain` |
| J3: held file away repeated | `heldFileOnAnAbsentDriveIsReportedOnce` |
| J4: a cancelled start counts as reported | `heldFileOnAnAbsentDriveIsReportedOnce` |
| K1: resumed scan ends early | `displacedOriginalIsPutBackNextStart`, `failedMoveBackIsReportedNotRetried`, `heldFileGoesToTheGivenTrash` and 12 more |
| K2: resumed scan judges damage | `readingOnlyTheNewPartChangesNothing` |
| M11: an original put back in this pass counts as proof that our write never landed | `originalEditedWhileHeldKeepsItsPreimage` |

A4, all B, I and K rows ran on the code tip `ed79b61c`; the others ran on `b9b83bc6`, one small fix earlier. `M11` ran on the base's engine, because the test documents a protection that existed.

## Test output

```
$ ctest -R '^(operation_journal|contract_headers|copy_safety)$'     (Windows, Release, offscreen)
1/3 Test #37: copy_safety ......................   Passed    0.94 sec
2/3 Test #38: operation_journal ................   Passed   28.50 sec
3/3 Test #46: contract_headers .................   Passed    0.06 sec
100% tests passed out of 3

operation_journal_tests: Totals: 130 passed, 0 failed, 1 skipped, 0 blacklisted, 36603ms
```

One skip on Windows: the POSIX hard-link case.

## Grant check

`git diff --name-only a3df49fc..HEAD`:

```
docs/WORK-QUEUE.yaml
docs/contracts/OPERATION-JOURNAL.md
docs/handoff/B2-SLIM-B1-HANDOFF.md
include/glancelot/operation_journal.hpp
src/app/operation_journal.cpp
src/app/operation_journal_format.cpp
src/app/operation_journal_internal.hpp
src/app/operation_journal_reconcile.cpp
tests/operation_journal_tests.cpp
```

`include/glancelot/operation_journal.hpp`, `src/app/operation_journal*`, the contract and `tests/operation_journal_tests.cpp` were granted by the lead for this part. In the queue only the packet's own row changed.

## Unverified

- Real power loss. Kills of a child process stand in for it, as in part A.
- Network shares, and real volumes without a file index (a test seam stands in).
- macOS. Linux: the hosted `linux-viewer` job; I have no local run.
- That deleting happens without `journal.lock` has no test of its own; `measuringBlocksNobody` covers reading.
