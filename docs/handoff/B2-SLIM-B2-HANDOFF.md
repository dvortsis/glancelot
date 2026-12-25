# B2-SLIM-B2 handoff: the file services record what they do

Part 2 of 3 of B2-SLIM-B. Trash, copy, move, rename and new folder now follow the operation journal's protocol. **Nothing is recorded in the app yet:** `mutation_journal::install()` is called only by tests, and part 3 switches it on. What does change for users now is how copies are made: always under a temporary name first.

| | |
| --- | --- |
| Branch, PR | `claude/b2-slim-b2`, PR 106 |
| Exact parent | `f8eb9f72`, the tip of `claude/b2-slim-b1` (PR 100), merged with `main` (`0b60bfa4`, batch 13) |
| To see only this part | `git diff $(git merge-tree --write-tree f8eb9f72 0b60bfa4) HEAD` |
| Code tip | `ba76fa29`; the commits after it change documents only |
| Size | 1,044 lines added and 165 removed in code, 1,411 added and 17 removed in tests; documents not counted |
| Next | `claude/b2-slim-b3`: the notice, the kept-files view, and `install()` |

## What changed

| Service | Recorded as | Notes |
| --- | --- | --- |
| `FileOperationService` | Trash, in batches of 64 | Records where the item is in the Recycle Bin or trash. Undo stays None until restoring by that token exists (1.1) |
| `CopyMoveService` | Copy, Move, CreateFolder | Files are recorded ahead up to the next folder, whose contents follow when its turn comes |
| `MutationService` | Rename, CreateFolder | A case-only rename records its middle name before the first step. New: `startCreateFolder` and `folderFinished`, because `createFolder` returns at once and so must not record |

- **Copies go through a partial.** A new file never has its own name before it is complete, and it never replaces a file that took the name meanwhile. A move syncs the copy and its name before the original goes. If the original can't be found any more, the complete copy gets a name of its own instead of being cleaned up. If no name works either, the message says where the copy is, and the record stays, so the sweep leaves it alone. Without a record nothing protects it after 24 hours.
- **The sweep of old temporaries** (lead decision, December 24) removes only files with our name pattern that are at least 24 hours old, judged by when the file itself was made or changed; the modified time isn't used, because a copy takes that over from its source. When it finds one it asks the journal. One that a record names stays, and all stay while a record has an unreadable part or the journal folder is there and can't be opened. Without a journal folder only the age counts. The rule is in the contract and in `docs/decisions/2026-12-21-b2-slim.md`.
- **Replacing a file** with a backup name the caller chose leaves the old version there, on every system. `mutation_journal::replaceInPlace` does the replace and calls `Operation::removeBackup` only when it succeeded: after a failure, another program's file may have the name and the held file may be all that is left of the original (review of part one, round 2). `aFailedReplaceKeepsTheHeldOriginal` shows it. No service does an in-place write yet; C1B will be the first and must use this function.
- **Volumes without a file index:** size and modified time decide whether an item is still the confirmed one, but only when neither the plan nor the check has an index. An index that only one of them has counts as changed. Where a volume has one, nothing got weaker.

## When the journal can't record

The reasons are `disk-full`, `journal-full`, `too-large` (this one operation is over the limit) and `folder` (it can't be opened or written). The notice is: "Glancelot can't record this change, so it can't check it after a crash." Part 3 adds what helps for each reason, and puts the first focus on Cancel.

| Service | Known before the confirmation | Found when it starts | Fails partway |
| --- | --- | --- | --- |
| Move to Trash | The plan has `unrecorded: true` and `unrecordedReason`. Confirming runs it without a record | Nothing is touched. The plan comes back once with the notice and `replaces: <old id>`. If something newer was asked for meanwhile, it ends, and every item is reported with the notice | The batch that is already recorded finishes (at most 64 items). The rest isn't run: "Stopped, because Glancelot could no longer record the change." |
| Copy, Move | The same | The same; the item messages start with `NotRecorded:` | The same. A name that turns out to be taken also needs a new record line, so that item stops too. Inside a folder, the files that didn't run aren't listed one by one; the folder's own message gives the reason |
| Rename | The same | The same | One item only: not renamed, "Stopped, because …" |
| New folder (`startCreateFolder`) | There is no plan | Nothing is created. The answer has `unrecorded: true` and the notice; asking again for the same folder creates it | One item only: not created, "Stopped, because …" |
| Sidecar or transform write | No such service yet; the engine refuses, as decided | | |

- An interrupted record is never marked finished, so the next start looks at the disk.
- **A move to another drive verifies its copy before the original goes, recorded or not.** `anUnrecordedMoveToAnotherDriveIsVerifiedFirst` covers the unrecorded case with a full journal; every test in `asset_group_tests` runs without a journal too.
- `createFolder` and `renamePath`, which answer at once, never touch the journal, because they may run on the GUI thread.

## Tests

The numbers are those of `docs/decisions/2026-12-21-b2-slim.md`. Unless another file is named, the tests are in `operation_journal_service_tests`.

| Test | Covered by |
| --- | --- |
| 14 No file index | `movingWithoutAFileIndex`, `withoutAFileIndexSizeAndTimeDecide`; trash in `file_operations_tests` |
| 15 Case-only rename | `caseOnlyRenameRecordsItsMiddleNameFirst`, `caseOnlyRenameKilledBetweenItsSteps`, `strandedRenameIsDisplaced` |
| 16 Backup name before the replace | `theBackupNameIsRecordedBeforeTheReplace`, `aGivenBackupNameIsUsedAndNeverReused`, `anEditBetweenTheSealAndTheReplaceSurvives`, `aFailedReplaceKeepsTheHeldOriginal` |
| 17 Error 1177 | Could not be forced; see "Unverified" |
| 18 Partial failure | `aMoveWithFailures`, `renameFailuresAreRecorded`, `aFailureIsRecordedBeforeTheNextItem` |
| 19 Recorded capability | `aMoveWithFailures`, `foldersAreRecorded`, `renameIsRecorded`, `copiesGoThroughARecordedPartial`, `trashIsRecordedInBatches`. No service writes a sidecar yet |
| 20 Cancelling | `trashCancelledBetweenBatches`, `cancelDuringACopy` |
| 21 Sweep | `partialsOfAnotherWindow`, `aFullJournalKeepsThePartialsItNames`, and `copy_move_tests` |
| 22 Journal unavailable | `trashAsksOnceWhenItCannotBeRecorded`, `trashStopsWhenTheJournalDoes`, `copyingAsksOnceWhenItCannotBeRecorded` (each reason), `copyingStopsWhenTheJournalDoes`, `renameAsksOnceWhenItCannotBeRecorded`, `newFolderAsksOnceWhenItCannotBeRecorded`, `aNewerRequestIsNotReplaced` |
| 23 The notice | The sentence and the plan's reason: `thePlanSaysThatNothingCanBeRecorded`. Showing it is part 3 |
| 24 Copy through the partial | `copyKilledPartway`, `aNameTakenDuringTheCopyIsNotReplaced`, `withoutAConfirmedNameItTakesTheNextOne`, `theLastCopyNeverKeepsATemporaryName` |
| 25 Trash token | `file_operation_service_tests`, one generated file in the real trash. That test runs only where it is switched on; here it was skipped |
| 26 Refusals stand | `overwriteIsStillRefused`, `renamingAnAssetIsStillRefused` |
| 27 COPY-SAFETY-01 | `copy_safety` is unchanged. `copy_move` changed only by the sweep's 24 hours |
| 28 Restart report | Part 3 |

Three notes of part one's last review are taken in here: a sentence about coarse file times in contract step 7, `Cancelled` in the comment of `discard`, and the table in `docs/handoff/B2-SLIM-B1-HANDOFF.md`.

## Decisions taken

1. **The services see two small interfaces,** not the journal, so test programs that compile one service don't need the journal's sources. Alternative: link the journal everywhere.
2. **An operation that couldn't write all its outcomes isn't marked finished.** The next start then looks at the disk.
3. **A failed item is recorded at once,** a successful one with the next batch. After a crash a success can be proven from the disk, and a failure can't: a file another program put at the name could look like our result.
4. **An Overwrite is still not offered and not recorded.** `confirmTransfer(Overwrite)` keeps answering false; `enqueueTransfer` with Overwrite is used by tests only.
5. **A move whose original stayed** is recorded as in use, denied or failed, not as done.
6. **POSIX replace with a backup name** renames the old file away and then gives the new one the free name. For a moment nothing has the name; a crash there is put right at the next start. The alternatives are in the contract: a hard link loses an edit saved in between, and exchanging the names puts the original under a temporary name.
7. **A read-only file moved to another drive** stays read-only and its original is removed.

## Open questions for the lead

None.

## For part 3

- `ui/RenameFlow.qml` calls the two functions that answer at once and don't record. It has to change to `planRename`/`confirmRename` and `startCreateFolder` **before** `install()` is called. Otherwise renames go unrecorded.
- The flows have to handle a second plan (`replaces`) and `unrecorded`, and the `NotRecorded:` message of a transfer needs its own text.

## Fail-before evidence

One place changed at a time, rebuilt, the test program run, the source restored. The unchanged run passes.

| Protection removed | Tests that failed |
| --- | --- |
| P1: The trash token is not recorded | `trashIsRecordedInBatches` |
| P2: Trash runs without a record | `trashAsksOnceWhenItCannotBeRecorded` |
| P3: The middle name is not recorded | `caseOnlyRenameKilledBetweenItsSteps`, `caseOnlyRenameRecordsItsMiddleNameFirst` |
| P4: A rename runs without a record | `newFolderAsksOnceWhenItCannotBeRecorded`, `renameAsksOnceWhenItCannotBeRecorded` |
| P5: A call on the GUI thread records | `newFolderIsRecordedOnAWorker` |
| P6: A stranded original counts only as failed | None. `recordOutcomes` sees by itself that the original is away |
| P7: A folder never runs unrecorded, even after the notice | `newFolderAsksOnceWhenItCannotBeRecorded` |
| P8: The sweep doesn't ask the records | `aFullJournalKeepsThePartialsItNames` |
| P9: A copy starts without its own record | `withoutAConfirmedNameItTakesTheNextOne` |
| P10: The last copy is taken back | `aFailedCopyIsTakenBackOnlyWhileTheSourceIsThere` in `asset_group_tests` |
| P11: The last copy keeps its temporary name | `theLastCopyNeverKeepsATemporaryName` |
| P12: The read-only attribute is lost | `aReadOnlyFileGoesToAnotherDrive` |
| P13: A move whose original stayed counts as done | `aMoveWithFailures` |
| P14: A copy runs without a record | `copyingAsksOnceWhenItCannotBeRecorded` |
| P15: Copying goes on after the journal stopped | `copyingStopsWhenTheJournalDoes` |
| P16: A record that lost an outcome is finished | `aRecordThatLostAnOutcomeIsNotFinished` |
| P17: A failure is not written at once | `aFailureIsRecordedBeforeTheNextItem` |
| P18: The replace deletes what it set aside | `aGivenBackupNameIsUsedAndNeverReused`, `anEditBetweenTheSealAndTheReplaceSurvives` |
| P19: The fallback overwrites | `anEditBetweenTheSealAndTheReplaceSurvives` |
| P20: Files after a folder are recorded before its contents | `foldersAreRecorded` |
| P21: One missing file index counts as none | `withoutAFileIndexSizeAndTimeDecide` |
| P22: Without a file index nothing is the same | `movingWithoutAFileIndex`, `withoutAFileIndexSizeAndTimeDecide` |
| P23: Every file without an index is one file | `withoutAFileIndexSizeAndTimeDecide` |
| P24: Offered again over a newer request | `aNewerRequestIsNotReplaced` |
| P25: The rename plan doesn't say it | `thePlanSaysThatNothingCanBeRecorded` |
| P26: The sweep ignores an unreadable part | `aFullJournalKeepsThePartialsItNames` |
| P27: A folder that can't be opened counts as none | `aFullJournalKeepsThePartialsItNames` |
| P28: A full disk is not told apart | `copyingAsksOnceWhenItCannotBeRecorded` |
| P29: A full journal is not told apart | `copyingAsksOnceWhenItCannotBeRecorded` |
| P30: The held file goes after a failed replace | `aFailedReplaceKeepsTheHeldOriginal`, before part one's second round. Since then the engine refuses too, so none |
| P31: A folder that stopped doesn't say why | `aFolderSaysWhyItStopped`, both rows |
| P32: A last copy without a name of its own counts as failed | `theLastCopyWithoutANameKeepsItsRecord` |

P9, P11, P16, P17, P20, P24, P25 and P26 weren't caught at first; tests were added for them. P2, P4, P14 and P24 end in a wait that times out. P16, P26, P31 and P32 ran on the final code of the services (`a9c3e662`). The others ran before two small fixes in `CopyMoveService` (P31, P32), part one's second round and the merge of `main`. While P9 ran, `companionSummaryIsBounded` in `asset_group_tests` failed once. It uses no journal and passes in the unchanged run, so I count it as load on this PC.

## Test output

```
$ ctest -R '^(operation_journal|operation_journal_service|copy_move|copy_safety|file_operation_service|file_operations|asset_group|mutation)$'   (Windows, Release, offscreen)
1/8 Test  #5: file_operations ..................   Passed    0.35 sec
2/8 Test #15: file_operation_service ...........   Passed    1.45 sec
3/8 Test #35: mutation .........................   Passed    0.28 sec
4/8 Test #36: copy_move ........................   Passed    2.10 sec
5/8 Test #37: copy_safety ......................   Passed    1.07 sec
6/8 Test #38: operation_journal ................   Passed   41.96 sec
7/8 Test #39: operation_journal_service ........   Passed    9.97 sec
8/8 Test #58: asset_group ......................   Passed   21.22 sec
100% tests passed out of 8

operation_journal_service: Totals: 52 passed, 0 failed, 1 skipped, 0 blacklisted, 9891ms
operation_journal: Totals: 165 passed, 0 failed, 1 skipped, 0 blacklisted, 41883ms
copy_move: Totals: 27 passed, 0 failed, 1 skipped, 0 blacklisted, 1927ms
copy_safety: Totals: 11 passed, 0 failed, 1 skipped, 0 blacklisted, 950ms
file_operation_service: Totals: 9 passed, 0 failed, 3 skipped, 0 blacklisted, 1350ms
asset_group: Totals: 228 passed, 0 failed, 2 skipped, 0 blacklisted, 21142ms
mutation: Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 142ms

The app itself builds. UI programs that use these services, each run on its own or in small groups (final results):
Test  #9: folder_tree ......................   Passed   10.33 sec
Test #47: contract_headers .................   Passed    0.06 sec
Test #50: translation_coverage_ui ..........   Passed   27.35 sec
Test #53: command_handlers_ui ..............   Passed   79.78 sec
Test #59: asset_group_ui ...................   Passed  132.12 sec
Test #13: input_ui .........................   Passed   95.54 sec
Test #84: failed_open_ui ...................   Passed  198.49 sec
Test #60: b1_followup_ui ...................   Passed   56.81 sec
```

## Grant check

The files of this part, without part one and batch 13:

```
cmake/OperationJournalTests.cmake
cmake/ViewerSources.cmake
docs/contracts/OPERATION-JOURNAL.md
docs/decisions/2026-12-21-b2-slim.md
docs/handoff/B2-SLIM-B1-HANDOFF.md
docs/handoff/B2-SLIM-B2-HANDOFF.md
include/glancelot/file_operations.hpp
include/glancelot/mutation_service.hpp
include/glancelot/operation_journal.hpp
src/app/asset_group.cpp
src/app/asset_group_internal.hpp
src/app/copy_move_service.cpp
src/app/copy_safety.hpp
src/app/file_operation_service.cpp
src/app/mutation_journal.cpp
src/app/mutation_journal.hpp
src/app/mutation_service.cpp
src/app/operation_journal.cpp
src/app/operation_journal_internal.hpp
src/app/operation_journal_reconcile.cpp
src/core/file_operations.cpp
src/core/revalidation.hpp
tests/asset_group_tests.cpp
tests/asset_group_ui_tests.cpp
tests/b1_followup_ui_tests.cpp
tests/copy_move_tests.cpp
tests/file_operation_service_tests.cpp
tests/file_operations_tests.cpp
tests/operation_journal_service_tests.cpp
translations/glancelot_en_XA.ts
```

`tests/asset_group_tests.cpp` wasn't named in the grant. Three of its tests looked for an unfinished copy under the photo's own name. It has a temporary name now, so they look for that. Each still asks for the same message and the same bytes, and also that nothing unfinished has the photo's name. `src/app/operation_journal*` has the lookup by name for the sweep and the constant that tells `too-large` from `journal-full`.

`tests/asset_group_ui_tests.cpp` and `tests/b1_followup_ui_tests.cpp` had the same assumption, in one test each: `anOriginalThatIsGoneIsNotSaidToBeWhereItWas` and `whatStoppingCouldNotCleanUpIsShownFirst`. They made the clean-up fail by looking for the unfinished copy under the photo's name, so the clean-up succeeded and both failed at this part's code. They now make the removal itself fail, still ask for the same message and that the window stays, and also that what is left never has the photo's name.

`tests/copy_move_tests.cpp`, `tests/file_operations_tests.cpp` and `tests/file_operation_service_tests.cpp` weren't named either; they have tests 21, 14 and 25, which need those programs' setup. Beyond the packet's own files, the lead granted: `include/glancelot/mutation_service.hpp` (exactly `startCreateFolder` and `folderFinished`), `src/core/file_operations.cpp` and `src/app/asset_group.cpp` with a separate commit, and `src/app/asset_group_internal.hpp` (a comment). `include/glancelot/file_operations.hpp` has the contract's frozen diff. `src/core/revalidation.hpp` is new and holds the rule that the two granted files share. `translations/glancelot_en_XA.ts` has the two new texts; `lupdate` isn't installed on this PC, so they were added by hand and filled in by `pseudolocalize.py`.

## Unverified

- **Windows error 1177 from a real file system** (test 17). I tried a target held open with every sharing mode, folders and files with deny permissions, and a race of 6,000 replaces against a program that keeps opening the file. Windows answered 5, 32, 2 or 1175, and both files were intact each time. The state after 1177 is covered by a fault point that does the same renames.
- Real power loss, network shares, and real volumes without a file index (a test switch stands in).
- The real Recycle Bin on this PC. The hosted Windows job checks the recorded token on a generated file.
- Linux, for most of this part. An earlier hosted run (`231cb50c`) stopped at a test file that didn't compile there; that is fixed. The hosted run on this head is the first complete one. The full suite also runs only there; `folder_grid` (`grid_ui_tests`) wasn't run here because it needs the gate lock.

