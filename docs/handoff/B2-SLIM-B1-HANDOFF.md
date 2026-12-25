# B2-SLIM-B1 handoff: what the services need from the journal

Part 1 of 3 of B2-SLIM-B. It settles everything the queue row lists under "To settle before a service uses the journal", in the engine, the contract and their tests. No service calls the journal yet, so the app behaves as before.

| | |
| --- | --- |
| Branch, PR | `claude/b2-slim-b1`, PR 100 |
| Base | `a3df49fc` (`main`) |
| Code tip | `03f933c2`; the commits after it change documents only. First review: `cd7b2346` |
| Size | 843 lines added and 236 removed in code, 1,003 added and 18 removed in tests; documents not counted. Since the first review: 892 added, 49 removed |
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

### Changes after the first review (`B2-SLIM-B1-REVIEW.md`)

| Finding | Done | Test |
| --- | --- | --- |
| B1: damage before an intent hides a held original | Reading goes on past the damage, and paths are taken from a damaged line too. What can't be made out is reported with a finding that has no path, and `discard` refuses | `damageNeverHidesAFile`, six rows |
| B2: `discard` skips its check when the record can't be opened | "Can't be read now" is a state of its own: `Busy`, never "damaged". Nothing is deleted before the record and every copy can be | `recordInUseLosesNothing`, four rows |
| B3: the service removes another program's edit | `Operation::removeBackup` compares and removes through one handle. An in-place write of an existing file must name a `backupPath` | `anotherProgramsEditSurvivesTheReplace`, six rows; `unsafeIntentsAreRefused` |
| 1: a partial that is all that is left | It counts as a kept copy: `Conflict` | `lastPartialIsNotDiscarded` |
| 2: a damaged copy is only "not checked" | A text of its own | `damagedCopySaysSo` |
| 3: looking can't be cancelled | It takes the stop token | `lookingForHeldFilesCanBeCancelled` |
| Found while fixing: a damaged **last** line counted as torn and was dropped, so the only pointer to a file could go | Only a last line without its end is torn. A file that ends in zeros after a power cut has no line end either, so it stays torn. Zeros in front of a line end that is there are damage; the contract says why | `damagedLastLineIsNotTorn`, four rows |
| Asked for: the list of kept files must be complete at any time | `stillHeld`. It searches like `discard`, so the two can't disagree, and it changes no byte of the journal | `stillHeldOnlyLooks`, `stillHeldSaysWhetherItCanGoBack`, `stillHeldIsBounded` |
| Asked for: a damaged record blocks nothing else | No change needed | `damagedRecordBlocksNothingElse`: a sidecar write, a copy, a rename and a trash beside a damaged record |
| Not blocking: `backupsNotListed` counts too low | The search has no limit of its own any more | none |

**All header changes since the first review** (`include/glancelot/operation_journal.hpp`, granted by the lead):

1. `enum class DiscardConsent { Safe, AcceptUnreadable }`, the second parameter of `discard`, `Safe` by default.
2. The third, optional parameter of `discard`: `found`, the files that made it refuse.
3. `Operation::removeBackup(index)`, the shared helper for contract step 7.
4. `struct StillHeld` and `stillHeld(operation, status, cancel)`, `const` and read-only: what an operation still keeps, asked at any time. Part 3's list of kept files needs it: `reconcile` runs once per start and reports a file on an absent drive only once, and `items` returns nothing past damage.
5. Comments: `backupPath` is required for an in-place write of an existing file; `RecordDamaged` can have an empty `backupPath`; a saved copy that doesn't match its checksum says so.

The reasoning for the second answer is in the contract under "Discard". `acceptUnreadableLooksOnceMore` tests what it doesn't override. The second look goes through the folders that the readable part of the record names, not their subfolders, and lists at most `kMaxBackupFindings` files.

Not taken up: copies without a record that count for ever, and a record whose version digit was damaged. Neither loses anything, and the journal never causes the first one itself. A read-only held file isn't removed by `removeBackup`; it is reported.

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

`discard` refuses a running operation, a newer version's record, and a record whose file is still there. The rows `cut short`, `damaged`, `empty` and `drive gone` need the second answer.

## Format and released readers

**Nothing was ever shipped.** The repository has no tag and no GitHub release, the app target doesn't compile the journal, and no service calls it. So no user has a journal. The format stays version 1 all the same: every change is an extra key on an existing record type, which the reader of B2-SLIM-A ignores.

- `preimage.result`: the checksum of the new content. A record without it can't prove Done, so such an item becomes Unknown and its copy stays.
- `state.waiting`: which items were out of reach when that was last reported.
- A `preimage` line without a copy (empty `sha256`, `bytes` 0) for a new sidecar.

`BackupState::RecordDamaged` is only ever reported, never written.

## Decisions taken

1. **Results are proven by content.** `sealPreimage` now runs after the new content is complete at its temporary name, hashes it, and records the checksum. Done needs exactly that content at the name. The alternative was a finer list of circumstances in which other content may count as ours; three review rounds each found a hole in such a list. Cost: one hash of a sidecar and no extra sync. For a transform of a 10 MB photo it is one extra read in the worker.
2. **A new sidecar is sealed too,** without a copy and without a sync. If a power cut loses that line, the item is reported as unknown, and nothing of the user's depends on it.
3. **`discard` refuses while a file is at a held name,** because the record is the only pointer to it. The user puts it back or trashes it first; for a damaged record they move it by hand. What can't be read refuses too, and needs the second answer (`DiscardConsent`).
4. **Damaged and cut records stay untouched,** and are reported at every start until they are discarded. Acting on their intact lines was rejected: a lost later line may have said something else.
5. **`recordOutcomes` looks at held names itself** instead of reconcile searching finished operations, which would wake every drive they touched at each start. If the item isn't Done and its own name isn't proven present, it is recorded as `OriginalDisplaced`, so the next start looks and puts it back.
6. **Deleting runs under the operation's lock only.** Two windows that prune at the same time may each drop one more finished operation than needed. That loses history, never a needed copy.
7. **`list(max)` puts attention first.** The result can be longer than `max` when more operations than that need attention.
8. **A read-only partial's attribute is cleared only while it has one name,** and is set again if the file still can't be removed.
9. **Messages** name the hidden file when a photo's folder was renamed meanwhile, and no longer say "preimage".
10. **A resumed scan** (only the added lines of a record) is used only when it ends exactly at the end of a healthy record. Anything else is read again in full.

## Open questions for the lead

None. The two that came up are decided: a command and an automatic view for kept files (part 3), and the second answer for `discard`.

## For parts 2 and 3

- `sealPreimage` and `begin` still do I/O on the calling thread, so they stay off the GUI thread.
- An in-place write calls `removeBackup` after its replace and before `recordOutcomes`. Whatever it answers, the outcome is recorded next.
- Part 3: for `Unwritable` the report first says "Connect the drive to put this right". The second answer has its own confirmation: "Part of this record can't be read. If a photo was kept under another name, Glancelot can no longer find it." Save a copy comes first, and the report says what will be removed.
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
| N1: reading stops at the first bad line | `damageInTheMiddleIsNeverActedOn`, `damageNeverHidesAFile`, `damagedLastLineIsNotTorn`, `lookingForHeldFilesCanBeCancelled` |
| N2: no names from a damaged line | `damageNeverHidesAFile`, `damagedLastLineIsNotTorn` |
| N3: a lost part is not said | `acceptUnreadableLooksOnceMore`, `damageInTheMiddleIsNeverActedOn`, `damageNeverHidesAFile`, `damagedLastLineIsNotTorn`, `damagedRecordNamesTheHeldFile`, `discardRemovesWhatNothingElseCan` |
| N4: a record that can't be opened counts as damaged | `recordInUseLosesNothing` |
| N5: record not held while the copies go | `recordInUseLosesNothing` |
| N6: copies not checked before the first goes | `recordInUseLosesNothing` |
| N7: last partial ignored | `damagedRecordNamesTheHeldFile`, `lastPartialIsNotDiscarded` |
| N8: folder out of reach ignored | `discardRemovesWhatNothingElseCan` |
| N9: consent overrides a found file | `lastPartialIsNotDiscarded` |
| N10: no second look; N11: names in other records ignored; N12: any hidden name counts; N13: consent removes a newer version's record | `acceptUnreadableLooksOnceMore` |
| N14: looking goes on after a cancel | `lookingForHeldFilesCanBeCancelled` |
| N15: held file removed without comparing; N16: removed although the new file isn't there | `anotherProgramsEditSurvivesTheReplace` |
| N17: another program can write during the comparison | `anotherProgramsEditSurvivesTheReplace` |
| N18: a damaged copy is only "not checked" | `damagedCopySaysSo` |
| N19: in-place write without a held name | `unsafeIntentsAreRefused` |
| N20: found files not returned | `acceptUnreadableLooksOnceMore`, `damageNeverHidesAFile`, `lastPartialIsNotDiscarded` |
| N21: a damaged last line counts as torn | `damagedLastLineIsNotTorn`, `damagedRecordBlocksNothingElse` |
| N22: a missing line is not said | `damagedLastLineIsNotTorn` |
| N23: a damaged line end counts as torn | `damagedLastLineIsNotTorn` |
| N24: a tail of zeros counts as damage | `tornLastLineIsCutOffByReconcileOnly` |
| N25: `stillHeld` asks while a window runs the operation | `stillHeldOnlyLooks` |
| N26: half an answer after a cancel | `stillHeldOnlyLooks` |
| N27: `more` not said | `stillHeldIsBounded` |
| N28: a file whose name is taken can go back | `stillHeldOnlyLooks`, `stillHeldSaysWhetherItCanGoBack` |
| N29: any file can go back | `stillHeldSaysWhetherItCanGoBack` |
| N30: `stillHeld` doesn't say that a part is lost | `stillHeldOnlyLooks` |
| N31: nor that a folder is away | `stillHeldOnlyLooks` |

The N rows ran on this round's code: N1 to N16 without N5 and N6 on `06c82f19` with the tests of `df7e5d1a`, the others on the engine of the code tip. N17 was not caught at first; the row `still open, delete shared` was added for it.
A4, all B, I and K rows ran on the code tip `ed79b61c`; the others ran on `b9b83bc6`, one small fix earlier. `M11` ran on the base's engine, because the test documents a protection that existed.

## Test output

```
$ ctest -R '^(operation_journal|contract_headers|copy_safety)$'     (Windows, Release, offscreen)
1/3 Test #37: copy_safety ......................   Passed    1.31 sec
2/3 Test #38: operation_journal ................   Passed   40.93 sec
3/3 Test #46: contract_headers .................   Passed    0.07 sec
100% tests passed out of 3

operation_journal_tests: Totals: 158 passed, 0 failed, 1 skipped, 0 blacklisted, 40888ms
```

One skip on Windows: the POSIX hard-link case.

Two runs under load, for the record: N6 once also failed `futureVersionIsReadOnly`, which doesn't call `discard`, and not when repeated. One run was cut off by my own time limit and says nothing.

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
- macOS. On Linux the engine compiled in a hosted run of part 2 (`231cb50c`), but these tests haven't run there yet: the hosted run on this head is the first.
- That deleting happens without `journal.lock` has no test of its own; `measuringBlocksNobody` covers reading.
