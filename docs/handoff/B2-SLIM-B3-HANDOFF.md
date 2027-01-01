# B2-SLIM-B3 (a) handoff: what an interruption left behind

First half of part 3 of B2-SLIM-B: the service behind the restart report, and the start-up check. **Nothing in the app uses it yet.** `install()` is called only by tests, the viewer doesn't compile the new files, and there is no window. All of that is (b), below.

| | |
| --- | --- |
| Branch, PR | `claude/b2-slim-b3`, PR 125 |
| Exact base | `a7c0a1b1`, the tip of `claude/copy-durable` (PR 126), merged in without conflicts. That branch has `main` at `5bcb9bdf` in it |
| To see only this part | `git diff a7c0a1b1 HEAD` |
| Reviewed before | `B2-SLIM-B3-REVIEW.md`, `-R2.md` and `-R3.md`, all CHANGES REQUIRED, and `-R4.md`: APPROVED at `41816af0` by reading, and one test to correct at `9d4f6212`. `B2-SLIM-B3-LAST-FIXES-REVIEW.md`: APPROVED at `aac42e8c` by reading with a last wish, which is confirmed at `266a9711` |
| New since that review | The commits after `266a9711`, without the merge of PR 126: `longPath()` gives way to `detail::systemPath()` in `src/app/operation_journal.cpp` (`6fffddc6`), and one more check in `anOriginalOnADriveWithAnotherNumber` (`e30d9f4f`) |
| State | See "Where this stands" |

## Where this stands on December 31, 2026

- **The third and fourth round are built and tested on Linux** at the top of the stack (`26d86531`), apart from one wrong expectation in a test, which is corrected. **The commits since then have never been built.** A run of the whole stack is queued.
- **The second round is built and tested on Linux** at the top of the stack (`e3b17a44`): 30 of 30 programs passed.
- **Never built or run on Windows.**
- **Next steps:** the Linux run, then the faults X1 to X49 (`mut3-125.patch`, one at a time), a Windows run, and the reviewer's look at the last small commit. PR 126 lands first.

## After the fourth review

| Point | What changed | Test |
| --- | --- | --- |
| An unfinished copy on a drive with another number | It doesn't count as away while the original is as it was (lead decision). So an ordinary copy that was cut short can be discarded then. When the original has changed, or can't be told from a file on another drive, Discard still refuses | `anInterruptedCopyToADriveWithAnotherNumber` |
| Put back and Move to Trash | They check that the folder is on the recorded drive, as the list does | `nothingIsPutBackFromAnotherDrive` |
| The original of an interrupted change | It has to be on the recorded drive as well. On a drive with another number its size and time prove nothing, so the result is unclear. Such a record names no hidden file, so Discard can remove it | `anOriginalOnADriveWithAnotherNumber` |
| A row that couldn't fail | "The original was on it as well" has no file numbers now | `anInterruptedCopyToADriveWithAnotherNumber` |
| The line in the log | It says that another drive is there, and not that the folder can't be read | `anotherDriveIsInItsPlace` |

**Open:**

- `FileLock` (`file_lock.hpp`, `attempt()`) opens its file without the prefix for long paths on Windows. With a very long path to the settings folder the journal answers "can't be written", so changes run unrecorded, with the notice. Nothing is lost.
- The volume numbers in a damaged line aren't used. The second question before Discard already says that such a record may name a file.
- Two cards with the same number at the same place can't be told apart. That is 1.1 (DRIVE-IDENTITY).
- The search for a held file (`lookForHeld`) recognises a drive by the same rule as before, and not by the stricter one for the original. It stays so for 1.0 (lead decision) and belongs to DRIVE-IDENTITY as well.

## Fourth round

| Point | What changed | Test |
| --- | --- | --- |
| A test that couldn't pass | Both items are of the kind `Rename` now, which a check judges. `BatchRename` it never does | `whatAnEarlierCheckCouldNotMoveBackIsCounted` |
| A drive with another number | It counts as the same drive only for an item's own names. A held or temporary name counts as away, and so does a folder that Discard has to search. Discard refuses with "away" then, and the row and the answer have `otherDrive`, so the window can say that the drive has to be back as it was | `anotherDriveIsInItsPlace`; `aDriveWithAnotherNumber` is unchanged |
| "later" without an end | Such a file isn't in a row of its own any more, so it can't be called "changed" or "later". It is an "away" row, which offers neither Put back nor Move to Trash | `anotherDriveIsInItsPlace(a file with the held name is on it)` |
| Discard and the number of copies | It takes `openCopies` too. A copy whose size can't be read isn't left out of the count: the answer is "busy" | `aKeptCopyOfEarlierContent`, `aCopyThatCannotBeCounted` |
| Looking again | It asks no drive about an operation that isn't in use | `lookingAgainAsksNoDrive` |
| Long paths on Windows | The listing of the journal's folder uses the prefix for long paths | None here, see "Unverified" |
| The clock | `whatIsNotListedIsCounted` waits until the second operation has a later time | the test itself |

**The merge of `main`** (December 31) came through PR 126, and nothing conflicted here. One place was changed by hand: the listing of the journal's folder uses `detail::systemPath()` from `main`, and `longPath()` is gone. `systemPath()` adds the prefix from 240 characters on, where `longPath()` always did.

**Left as it is:** the mark of a result that was seen also counts for the row of a hidden name that is away. Restricting it to the item's own names would announce every unfinished copy again when its drive is unplugged, although its result was seen, and that was point B of the second review. A file that comes back is announced in any case.

**For 1.1:** "This drive is gone for good"; telling drives apart by more than their number; and a card that was formatted. On Windows formatting gives it another number, which is an everyday thing for a camera. A record that names a hidden file on it then stays, and Discard refuses.

## Third round

| Point | What changed | Test |
| --- | --- | --- |
| Copies | Every row has `copies` and `openCopies`, counted from the record and the folder, listed or not. -1 when the folder can't be listed. `discard` takes the number that the question named and answers "changed" when it differs | `openItemsComeFirst`, `aKeptCopyOfEarlierContent`, `theCopiesCannotBeListed` |
| A | An operation with something open always has a row, whatever else it keeps, also when the list is full | `anUnclearResultBesideFinishedOnes`, `whatIsNotListedIsCounted` |
| B | A result that was seen stays seen while its drive is away | `anUnclearResultStaysSeenWithoutItsDrive` |
| C | The state "partly". An operation that an earlier check left open is "busy" while another window has it. The service looks again by itself, without `busy` | `itLooksAgainWhenARecordIsFree`, `itLooksAgainWhenTheJournalIsFree` |
| D | "unconfirmed" | `puttingBackIsNotConfirmed` |
| E | `done`, `failed`, `notStarted` and `unknown` are all items of the operation. What an earlier check couldn't move back counts as `unknown` | `whatAnEarlierCheckCouldNotMoveBackIsCounted` |
| F | `restoredNotListed`; the header names the real limit. New too: `unclear` in the announcement | `moreFilesPutBackThanAreNamed`, `anUnclearResultBesideFinishedOnes` |
| G | The limit of the list, and a look that stops in the middle. `aNewerLookWins` has no fault that it could notice any more: with one worker the answers come in order. It stays as a check of that order | `whatIsNotListedIsCounted`, `aLookStopsInTheMiddle` |
| H | "busy" rows are never used again; the header explains "busy", "partial" and `away`; the comment in `operation_journal_tests.cpp` is back at its test; a drive that has another number after it was mounted again | `aDriveWithAnotherNumber` |

**Known and left**

- While another window checks an operation for the first time, this window can't tell it from one that runs. It isn't listed, the state is "ready", and the service looks again by itself.
- A folder that was deleted on a drive that also has another number, and isn't mounted at the same place, looks like a drive that is away. Discard refuses then.
- Records written before this round have no place where the volume was mounted, so for them another number still counts as another drive. No released version wrote such records.

## Second round

| Commit | What |
| --- | --- |
| `4fed69a8` | The list never leaves out anything that may be about a lost file, and open items come first. Finished copies are cut and counted. A drive that is away has its own row and mark. Discard is refused while it is away. Actions name the operation, item, path and state, and answer "changed" when one no longer fits. "Don't show again". Waiting looks are joined into one |
| `7235d0d0` | The engine: one `listing` of the journal's folder serves a whole look, the last scan of a record is used again, `items` can leave out what has a clear result. No format change. Discard and the other actions read everything anew |
| the commit after it | The service remembers what it found for each operation. An action looks again only at its own; marking something as seen looks at nothing. "notTrashed" when a drive has no trash. The remaining tests of point 10, contract, decision file |

Two changes came out of the first Linux run:

- **A scan of a record is used again only when its file time can show a change.** Linux keeps file times in steps, so two writes shortly after each other can have the same time. A scan taken less than 100 ms after the last write (3 seconds where times have no fractions) is read again. `stillHeldOnlyLooks` failed before.
- **`discardRemovesWhatNothingElseCan(damaged)` damages another part of the record now.** It used to damage a letter in a folder's name. Such a folder can't be found, and the engine is right to refuse then; `discardWaitsForAFolderThatItCannotFind` covers that. See decision 11.

## What changed

`RestartReport` (`src/app/restart_report.{hpp,cpp}`) owns the journal of the process.

- **`install()` and `check()` are separate.** Installing reads and writes nothing, so recording can be on before any file service runs. The journal is opened by the worker that needs it first, and tried again when that failed. The check can wait on a slow drive, so it runs after the first picture; in safe mode only when the user asks.
- **It says what happened once, and what is still open until the user has seen it** (`announcementShown`). That is kept in `journal/announced.txt`.
- **`kept` lists what is still there:** first everything that may be about a lost file (held files, copies without a name, open copies, records that can't be read or whose drive is away), all of it up to 10,000; then copies of finished writes, as far as 500 rows leave room. What isn't listed is counted, each kind by itself. `unclear` lists operations whose result nobody can tell and of which no file is found now.
- **Actions:** Put back, Move to Trash, Save a copy, Don't show again, and Discard with its second confirmation for what can't be read. One at a time. The lists are up to date when the answer comes.
- **Only codes and names come out of it.** The interface text belongs to (b), where it can be translated.
- `operation_journal_reconcile.cpp`: one static expression is never destroyed, because a check that hangs can outlive the window.

## Tests

`restart_report_tests` runs on a real journal in folders of its own, with a fake trash.

| Case | Test |
| --- | --- |
| Failure: the journal's folder can't be used, and comes back | `aFolderThatCannotBeUsed` |
| Failure: a damaged record; the same without a check, as in safe mode | `aDamagedRecordNeedsASecondYes`, `aDamagedJournalWithoutTheCheck` |
| Failure: a drive that is away, and comes back | `aKeptFileOnADriveThatIsAway` |
| Failure: the held file was changed, its name is taken | `aHeldFileThatWasChangedIsNotPutBack`, `putBackAsSoonAsTheNameIsFree` |
| Failure: the kept copy itself is damaged | `aKeptCopyOfEarlierContent` |
| Cancelling: closing while a drive hangs; the program ends during a check | `closingDoesNotWaitForADriveThatHangs`, `theProgramEndsInTheMiddleOfACheck` |
| A transfer runs during the check | `aRunningTransferIsNotInterrupted` |
| Nothing on the calling thread | `nothingIsAskedOnTheCallingThread`, `installingTouchesNothing` |
| Announced once, or until it was seen | `anInterruptedOperationIsAnnouncedOnce`, `anUnclearResultIsAnnouncedUntilItWasShown`, `whatIsKeptIsAnnouncedUntilItWasShown`, `aFileThatWasPutBackIsNamed` |
| A renamed folder, or a file that the user named or moved by hand | `aCopyWithoutAName`, `aHeldFileThatWasMovedByHand` |
| A finished operation isn't called unclear | `aLeftoverThatIsGoneIsNotUnclear` |
| More things than the list takes; the open one comes first | `aLongListOfFilesIsNotCut`, `openItemsComeFirst` |
| More interrupted operations than the report names | `moreOperationsThanTheReportNames` |
| A drive that is away with an open result; seen once | `anOpenResultOnADriveThatIsAway`, `whatWasSeenStaysSeen` |
| A row that no longer fits | `anActionOnlyDoesWhatTheRowSaid` |
| Another window has the record | `aRecordThatIsInUseStaysInTheList` |
| A drive without a trash | `aDriveWithoutATrash` |
| One worker, joined looks, an action looks only at its own operation | `oneThingAfterTheOther`, `manyLooksAreOne`, `anActionLooksOnlyAtItsOwnOperation` |
| One open item behind 299 finished ones | `theOpenItemIsFound` |
| The engine: only open items; an operation that starts or ends after the listing was taken | `onlyOpenItemsCanBeAskedFor`, `aSharedListingIsOnlyForLooking` |

## Decisions taken

1. **Announce until it was seen** (confirmed by the lead: seen means that the list was really open and visible), instead of at every start (test 28) or strictly once. The same message at every start teaches people to close it unread, and a message nobody could read must not count as said. The decision file and the contract say so now.
2. **A file for what was announced,** instead of a mark in each record. A damaged record can't take a mark, and losing this file only means that something is said again.
3. **No button to clear all unclear results.** A renamed folder looks exactly like a deleted one, and the record may hold the only name to look for. Discard works one by one.
4. **The worker is left behind after a second** when it hangs at closing, like the one for transfers. Alternative: wait, which could keep the window open for as long as a dead network share takes.
5. **The viewer doesn't compile the files yet.** (b) adds them to `cmake/ViewerSources.cmake` together with their first use.
6. **Only finished copies are cut** (500 rows). Open things have a limit of 10,000 that only bounds memory, and what is beyond it is counted.
7. **A drive that is away has its own mark.** With the file's own mark, a file seen only as "away" would never be announced once its drive is back.
8. **The service remembers its last look for each operation,** instead of the engine. A new look is made when the record's revision changed, for the operation that was acted on, and for all of them by `check()` and `refresh()`. So a file that somebody moves by hand shows after `refresh()`, not after an action on something else. Every action checks its own file again before it does anything.
9. **The scan of a record is used again** when its size and time are the same, for looking only.
10. **An unclear row looks at no more than 16 pages of open items** for one with a hidden name.
11. **A folder whose name in a damaged record can't be found counts as a place that is away.** The two look the same. So Discard refuses, with either answer, and "Don't show again" is what remains until 1.1. `aFolderWithADamagedNameCountsAsAway` shows it. *Alternative:* let the second confirmation go ahead.

12. **What an earlier check couldn't move back is `unknown`,** not `failed`, because `unknownPaths` names the same items and the check itself counts it like that the first time.
13. **The place where a volume is mounted decides when its number has changed,** for an item's own names only (lead decision, December 30). *Alternative:* leave the number out for Discard. Then a folder that was deleted and one on an unplugged drive would look the same in more cases.
14. **"partly" is a state of its own** and not a second property, so a window can't overlook it.

## For (b): the window, the command, and switching it on

DIALOG-FRAME (PR 103) isn't on `main` yet. It changes `ui/UiDialog.qml`, so the QML should start after it. I suggest two PRs:

1. **(b1) The flows, still without `install()`.** `ui/RenameFlow.qml` goes to `planRename`/`confirmRename` and `startCreateFolder`: busy state, no second start by a double Enter, errors inside the dialog. `ui/TransferFlow.qml` and `ui/DeleteFlow.qml` handle `unrecorded`, a second plan (`replaces`) and `NotRecorded:`. An unrecorded move asks first, with the focus on Cancel, once per session and reason. Each reason says what helps. `renamePath` and `createFolder` lose their last caller in QML.
2. **(b2) The report, then `install()`.** New `ui/RestartReport.qml` on `UiDialog.Body` with a `Repeater`; one `Loader` in `ui/Main.qml`; a block in `src/app/command_registry.cpp` for "Show files kept after an interruption" (no default key); one member in `src/app/viewer_controller.{hpp,cpp}`; `cmake/ViewerSources.cmake`; the strings in `translations/glancelot_en_XA.ts`. The line in `app/main.cpp` is the last commit.
   - The command is off, with a reason, only when `state` is "ready" and nothing is listed. While it is "unchecked", as in safe mode, it stays on and runs the check. Otherwise nobody could get there.
   - The view calls `refresh()` when it opens and after each batch. It lists `unclear` separately from `kept`.
   - It opens by itself, with one sentence that says why, when the journal is full.
   - It can be closed at any time, also while an action waits for a drive, and shows that it is waiting (`busy`).
   - `discard` takes `copies` and `openCopies` of the row that the question was about. No Discard when `copies` is -1, which a damaged record can have too. After "unreadable" the second question uses the row as it is then.
   - For "partly", looking again is `refresh()`. "partly", "unconfirmed", `restoredNotListed`, `unclear` and `otherDrive` need words.
   - For a place that is away it says that it can't be checked right now, without a promise about later.

**COPY-DURABLE (PR 126) has to land before `install()`.**

Before that last line, every test that starts the real program needs its own settings folder, or it would write to the user's journal.

## Tests that start the real program

For (b2). The settings folder is `GLANCELOT_CONFIG_DIR`, or the system's own place without it.

- **Have a folder of their own:** `diagnostics_tests` (one case leaves it empty on purpose, with the home folder redirected), `theme_contrast_tests`, `own_plugins_tests`, `scripts/verify-recovery.py`, `scripts/verify-window-resume.py`, `scripts/verify-folder-grid.py`, `scripts/test-app.ps1`, `tests/topbar_native_check.ps1`.
- **Never reach the journal:** `build_info_ui_tests` and the Dockerfile run only `--version`; `build_hardening` only reads the file.
- **Runs in a container:** `docker/start.py`.
- **Still to check:** programs that `acceptance_tests` and the window slot tests start.

## Fail-before evidence

**First round.** One place changed at a time, rebuilt, the whole of `restart_report_tests` run, the source restored. The unchanged run passes. V1, V3, V12, V14, V20, V22 and W1 ran on the code tip; the others ran on `9a1c2f72`, before the last two fixes.

| Change | Tests that failed |
| --- | --- |
| V1: What was announced is forgotten | `aDamagedRecordNeedsASecondYes`, `aKeptFileOnADriveThatIsAway`, `anUnclearResultIsAnnouncedUntilItWasShown`, `whatIsKeptIsAnnouncedUntilItWasShown` |
| V2: It is remembered before anybody saw it | `anUnclearResultIsAnnouncedUntilItWasShown`, `whatIsKeptIsAnnouncedUntilItWasShown` |
| V3: An unclear result is said only once | `anUnclearResultIsAnnouncedUntilItWasShown` |
| V4: The static expression is destroyed at exit | None. The worker still got through with the destroyed expression, so not destroying it is only a precaution |
| V5: Closing waits for the worker without a limit | `closingDoesNotWaitForADriveThatHangs`, `theProgramEndsInTheMiddleOfACheck` |
| V6: `install()` opens the journal | `installingTouchesNothing` |
| V7: The journal stays installed after the service is gone | `installingTouchesNothing` |
| V8: A look counts as the check | `aDamagedJournalWithoutTheCheck`, `aRecordThatWasNotCheckedIsNotUnclear`, `anInterruptedOperationIsAnnouncedOnce` |
| V9: An older look replaces a newer one | `aNewerLookWins` |
| V10: Two actions at a time | `putBackAsSoonAsTheNameIsFree` |
| V11: No new look after an action | `aCopyWithoutAName`, `aDamagedRecordNeedsASecondYes`, `aKeptCopyOfEarlierContent`, `putBackAsSoonAsTheNameIsFree`, `theHeldFileGoesToTheTrash` |
| V12: Discard always accepts what can't be read | `aDamagedRecordNeedsASecondYes`, `aKeptFileOnADriveThatIsAway` |
| V13: A saved copy always counts as verified | `aKeptCopyOfEarlierContent` |
| V14: A record that wasn't checked is called unclear | `aRecordThatWasNotCheckedIsNotUnclear` |
| V15: No row for a drive that is away | `aKeptFileOnADriveThatIsAway` |
| V16: A changed file can be put back | `aHeldFileThatWasChangedIsNotPutBack`, `whatIsKeptIsAnnouncedUntilItWasShown` |
| V17: The list doesn't say that it was cut | `aLongListIsCut`, since replaced by `aLongListOfFilesIsNotCut` |
| V18: A folder that failed isn't tried again | `aFolderThatCannotBeUsed` and 18 more, because the change remembers the failure for the whole program |
| V19: A copy without a name can go to the trash | `aCopyWithoutAName` |
| V20: A file that was put back isn't listed | `aFileThatWasPutBackIsNamed` |
| V21: The check runs on the calling thread | `aFileThatWasPutBackIsNamed`, `anInterruptedOperationIsAnnouncedOnce`, `nothingIsAskedOnTheCallingThread`, `theProgramEndsInTheMiddleOfACheck` |
| V22: An unclear record doesn't give the temporary name | `aCopyWithoutAName`, `aHeldFileThatWasMovedByHand` |
| W1: A file that is away from its name has a row without a name | `aHeldFileThatWasMovedByHand` |

Two tests found faults in the first version of this part, and failed until they were fixed: `aHeldFileThatWasMovedByHand` (no name for a file that couldn't be moved back) and `aLeftoverThatIsGoneIsNotUnclear`.

**Second round: none yet.** To run on the test machine, each with the test that should fail:

| Change | Test that should fail |
| --- | --- |
| X1: The list of open things stops at the engine's default of 256 | `aLongListOfFilesIsNotCut` |
| X2: Finished copies come before open ones | `openItemsComeFirst` |
| X3: "Away" uses the file's own mark | `aKeptFileOnADriveThatIsAway` |
| X4: Discard with the second answer goes ahead while a drive is away | `discardRemovesWhatNothingElseCan(drive gone)`, `aKeptFileOnADriveThatIsAway` |
| X5: An action doesn't compare the row | `anActionOnlyDoesWhatTheRowSaid` |
| X6: "Don't show again" doesn't look for the row | `anOpenResultOnADriveThatIsAway` |
| X7: No limit for finished copies; no limit for operations | `openItemsComeFirst`; `moreOperationsThanTheReportNames` |
| X8: Closing waits 10 seconds instead of one | `closingDoesNotWaitForADriveThatHangs` |
| X9: Wrong number of copies; "busy" row missing; `unreachable` always 0 | `openItemsComeFirst`; `aRecordThatIsInUseStaysInTheList`; `anOpenResultOnADriveThatIsAway` |
| X10: Two workers | `oneThingAfterTheOther` |
| X11: An action looks at everything again | `anActionLooksOnlyAtItsOwnOperation` |
| X12: `openOnly` is ignored, or only filters the first page | `onlyOpenItemsCanBeAskedFor` |
| X13: Discard uses the last listing | none by itself: what decides is the held file, which it always looks for. `aSharedListingIsOnlyForLooking` covers the result |
| X15: The second search passes over a folder that is away | `acceptUnreadableLooksOnceMore` |
| X16: A deleted folder counts as away | `acceptUnreadableLooksOnceMore` |
| X14: A failed trash says "unwritable" | `aDriveWithoutATrash` |

**Third and fourth round: none yet.** `mut3-125.patch` has them, each with the tests of the tables above. After the fourth review: X45 (the original isn't looked at), X46 (Put back doesn't ask for the drive), X47 (the line in the log), X48 and X49 (the original on another drive counts, for the list and for the check). Fourth round: X30 again, X39 (a hidden name on another drive), X40 (the last search), X41 (`openCopies`), X42 (a copy that can't be counted), X43 (looking again), X44 (a file with the held name on another drive). Third round: X20 (A), X21 (B), X22 to X24 (copies), X25 to X28 and X38 (C), X29 (D), X30 (E), X31 (F), X32 and X33 (the drive's number), X34 and X35 (the limit), X36 (the stop).

## Grant check

`git diff --name-only a7c0a1b1 HEAD`:

```
cmake/OperationJournalTests.cmake
docs/contracts/OPERATION-JOURNAL.md
docs/decisions/2026-12-21-b2-slim.md
docs/handoff/B2-SLIM-B3-HANDOFF.md
include/glancelot/operation_journal.hpp
src/app/operation_journal.cpp
src/app/operation_journal_format.cpp
src/app/operation_journal_internal.hpp
src/app/operation_journal_reconcile.cpp
src/app/restart_report.cpp
src/app/restart_report.hpp
tests/operation_journal_tests.cpp
tests/path_writes_tests.cpp
tests/restart_report_tests.cpp
```

- `include/glancelot/operation_journal.hpp`: `StillHeld`, `KeptCopy::open`, `listing`, `openOnly`, granted by the lead for this PR.
- `tests/restart_report_tests.cpp` isn't in the row. It is a program of its own, because `operation_journal_service_tests` already takes a minute and this one takes seconds. `tests/path_writes_tests.cpp` needs an entry for the new file.
- The contract and the decision file have the wording for the lead's decisions. `cmake/OperationJournalTests.cmake` is the packet's own.

## Test output

**Third and fourth round,** Linux test machine, at the top of the stack (`26d86531`): every program of this part passed, except one row of `restart_report`. `anotherDriveIsInItsPlace(a file with the held name is on it)` expected "conflict", and the right answer is "unwritable". *To do differently:* take a new expectation from the contract, not from the row beside it.

**Second round,** Linux test machine (Ubuntu 24.04, GCC, Release, off screen), at the top of the stack (PR 129, `211414ac`), which contains this branch as it was then:

```text
restart_report 17.1 s, operation_journal 19.2 s, operation_journal_service 30.3 s, copy_move, copy_safety, mutation,
file_operation_service, asset_group, meta_roles, distinct_names, path_writes: passed
28 of 28 programs of the run passed; the whole list is in the handoff of PR 129
```

**First round only.** Windows, Release, offscreen. First on the code tip, then the other services on `24732c0b` with one more change in the report service, which none of them compiles:

```
1/2 Test #40: restart_report ...................   Passed    6.05 sec
2/2 Test #80: path_writes ......................   Passed    1.28 sec
100% tests passed out of 2
Totals: 29 passed, 0 failed, 0 skipped, 0 blacklisted, 5975ms

1/12 Test  #5: file_operations ..................   Passed    0.37 sec
2/12 Test #15: file_operation_service ...........   Passed    1.38 sec
3/12 Test #35: mutation .........................   Passed    0.27 sec
4/12 Test #36: copy_move ........................   Passed    2.58 sec
5/12 Test #37: copy_safety ......................   Passed    1.09 sec
6/12 Test #38: operation_journal ................   Passed   33.39 sec
7/12 Test #39: operation_journal_service ........   Passed   36.82 sec
9/12 Test #59: asset_group ......................   Passed   22.14 sec
10/12 Test #78: distinct_names ...................   Passed    4.72 sec
11/12 Test #80: path_writes ......................   Passed    1.08 sec
12/12 Test #97: meta_roles .......................   Passed   28.80 sec
```

## Unverified

- **The whole second round on Windows,** when its test machine is ready: `restart_report`, `operation_journal`, `operation_journal_service`, `copy_move`, `mutation`, `path_writes`. What only Windows can prove here:
  - `restart_report`: `aKeptCopyOfEarlierContent` (a name that Windows can't keep apart from another is refused). Linux skips no row.
  - `operation_journal`: rows that Linux skips: `recordInUseLosesNothing` (copy; record, read shared; record, delete shared), `preimageThatCannotGoKeepsItsRecord`, `anotherProgramsEditSurvivesTheReplace` (still open; still open, delete shared), `windowsReplaceKeepsTheRecordedFileAsBackup`. Cases with other code there: `folderThatCannotBeListedCountsAsAway`, `missingNeedsProof`, `aRecordThatBreaksTheRulesIsDamaged`, `aFilePutBackIsSettledOnceItIsSaved`. `folderThatCannotBeListedCountsAsAway` and the read-only marks behave differently there.
  - Both: a journal folder with a path of about 260 characters or more. The listing needs the prefix there, and no test has such a folder.
- **Speed.** Target on a normal PC: the first check under 2 seconds, for one move of 20,000 files and for 500 unclear operations. Not measured. Before this round every operation read the whole journal folder twice and its record up to three times; now a look reads the folder once and each record once.
- **A real drive that is unplugged or hangs:** the tests simulate both.

## Known and left

- A drive that hangs blocks every action, also for files on other drives, until it answers or the window closes. For 1.0 the report in (b2) stays closable and shows that it is waiting (lead decision); the rest is 1.1.
- A record whose drive never comes back can't be removed. The same goes for one without the drive's number whose folder was deleted, because that looks like a drive that is away, and for one that names a hidden file on a drive with another number. "This drive is gone for good" is 1.1 (lead decision).
- Two windows that write `announced.txt` at the same time: the last one wins, and the other's entries are announced once more.

## Open questions for the lead

None.
