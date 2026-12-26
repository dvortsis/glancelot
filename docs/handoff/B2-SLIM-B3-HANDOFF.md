# B2-SLIM-B3 (a) handoff: what an interruption left behind

First half of part 3 of B2-SLIM-B: the service behind the restart report, and the start-up check. **Nothing in the app uses it yet.** `install()` is called only by tests, the viewer doesn't compile the new files, and there is no window. All of that is (b), below.

| | |
| --- | --- |
| Branch, PR | `claude/b2-slim-b3`, PR 125, base `claude/b2-slim-b2` |
| Exact base | `000f8870`, the tip of `claude/b2-slim-b2` |
| To see only this part | `git diff 000f8870 HEAD` |
| Code tip | `c00984dd`; the commits after it change documents only |

## What changed

`RestartReport` (`src/app/restart_report.{hpp,cpp}`) owns the journal of the process.

- **`install()` and `check()` are separate.** Installing reads and writes nothing, so recording can be on before any file service runs. The journal is opened by the worker that needs it first, and tried again when that failed. The check can wait on a slow drive, so it runs after the first picture; in safe mode only when the user asks.
- **It says what happened once, and what is still open until the user has seen it** (`announcementShown`). That is kept in `journal/announced.txt`.
- **`kept` lists what is still there:** held files, copies without a name, kept copies of earlier content, and records that can't be read or whose drive is away. `unclear` lists operations whose result nobody can tell and of which no file is found now.
- **Actions:** Put back, Move to Trash, Save a copy, Discard with its second confirmation for what can't be read. One at a time. The lists are up to date when the answer comes.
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
| More files than the list takes | `aLongListIsCut`; it reaches the engine's limit of 256, not the 500 rows |

## Decisions taken

1. **Announce until it was seen** (confirmed by the lead: seen means that the list was really open and visible), instead of at every start (test 28) or strictly once. The same message at every start teaches people to close it unread, and a message nobody could read must not count as said. The decision file and the contract say so now.
2. **A file for what was announced,** instead of a mark in each record. A damaged record can't take a mark, and losing this file only means that something is said again.
3. **No button to clear all unclear results.** A renamed folder looks exactly like a deleted one, and the record may hold the only name to look for. Discard works one by one.
4. **The worker is left behind after a second** when it hangs at closing, like the one for transfers. Alternative: wait, which could keep the window open for as long as a dead network share takes.
5. **The viewer doesn't compile the files yet.** (b) adds them to `cmake/ViewerSources.cmake` together with their first use.
6. **Long lists are cut:** the engine names at most 256 files for each operation, the service at most 500 rows. `more` says that there are others. A folder operation that left more than that is put right in several rounds.

## For (b): the window, the command, and switching it on

DIALOG-FRAME (PR 103) isn't on `main` yet. It changes `ui/UiDialog.qml`, so the QML should start after it. I suggest two PRs:

1. **(b1) The flows, still without `install()`.** `ui/RenameFlow.qml` goes to `planRename`/`confirmRename` and `startCreateFolder`: busy state, no second start by a double Enter, errors inside the dialog. `ui/TransferFlow.qml` and `ui/DeleteFlow.qml` handle `unrecorded`, a second plan (`replaces`) and `NotRecorded:`. An unrecorded move asks first, with the focus on Cancel, once per session and reason. Each reason says what helps. `renamePath` and `createFolder` lose their last caller in QML.
2. **(b2) The report, then `install()`.** New `ui/RestartReport.qml` on `UiDialog.Body` with a `Repeater`; one `Loader` in `ui/Main.qml`; a block in `src/app/command_registry.cpp` for "Show files kept after an interruption" (no default key); one member in `src/app/viewer_controller.{hpp,cpp}`; `cmake/ViewerSources.cmake`; the strings in `translations/glancelot_en_XA.ts`. The line in `app/main.cpp` is the last commit.
   - The command is off, with a reason, only when `state` is "ready" and nothing is listed. While it is "unchecked", as in safe mode, it stays on and runs the check. Otherwise nobody could get there.
   - The view calls `refresh()` when it opens and after each batch. It lists `unclear` separately from `kept`.
   - It opens by itself, with one sentence that says why, when the journal is full.

**COPY-DURABLE has to land before `install()`,** see below.

Before that last line, every test that starts the real program needs its own settings folder, or it would write to the user's journal.

## For COPY-DURABLE

- **Where:** in `CopyMoveService::processItem`, in the branch that doesn't replace a file, `synced` is computed after `setFileTime` and before `place`. Today only a move flushes there. A plain copy must flush there too, before its Done is recorded. Otherwise the record of a copy can survive a power cut that its content doesn't. `keepCopy` needs the same for a plain copy that may be the only one left.
- **Why before `install()`:** without a journal nothing claims that the copy is done. With one, a record would.
- **Cost, with a journal, on this PC while other work ran:**

| | Now | Flushed | Difference per file |
| --- | --- | --- | --- |
| 60 KB, median of 8 paired rounds | 2.06 ms | 3.65 ms | about 1.6 ms, 1.8 times |
| 8 MB, range of the first 5 rounds | 8.7 to 11.1 ms | 13.7 to 25 ms | about 5 to 14 ms |

The last three 8 MB rounds were disturbed (44 to 89 ms) and are left out. Writing 64 files first and flushing them together wasn't clearly cheaper in a separate test (60 KB: 4.1 to 5.5 ms against 4.7 to 6.4 ms), so flushing each file is enough.

## Fail-before evidence

One place changed at a time, rebuilt, the whole of `restart_report_tests` run, the source restored. The unchanged run passes. V1, V3, V12, V14, V20, V22 and W1 ran on the code tip; the others ran on `9a1c2f72`, before the last two fixes.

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
| V17: The list doesn't say that it was cut | `aLongListIsCut` |
| V18: A folder that failed isn't tried again | `aFolderThatCannotBeUsed` and 18 more, because the change remembers the failure for the whole program |
| V19: A copy without a name can go to the trash | `aCopyWithoutAName` |
| V20: A file that was put back isn't listed | `aFileThatWasPutBackIsNamed` |
| V21: The check runs on the calling thread | `aFileThatWasPutBackIsNamed`, `anInterruptedOperationIsAnnouncedOnce`, `nothingIsAskedOnTheCallingThread`, `theProgramEndsInTheMiddleOfACheck` |
| V22: An unclear record doesn't give the temporary name | `aCopyWithoutAName`, `aHeldFileThatWasMovedByHand` |
| W1: A file that is away from its name has a row without a name | `aHeldFileThatWasMovedByHand` |

Two tests found faults in the first version of this part, and failed until they were fixed: `aHeldFileThatWasMovedByHand` (no name for a file that couldn't be moved back) and `aLeftoverThatIsGoneIsNotUnclear`.

## Grant check

`git diff --name-only 000f8870 HEAD`:

```
cmake/OperationJournalTests.cmake
docs/contracts/OPERATION-JOURNAL.md
docs/decisions/2026-12-21-b2-slim.md
docs/handoff/B2-SLIM-B3-HANDOFF.md
src/app/operation_journal_reconcile.cpp
src/app/restart_report.cpp
src/app/restart_report.hpp
tests/path_writes_tests.cpp
tests/restart_report_tests.cpp
```

- `tests/restart_report_tests.cpp` isn't in the row. It is a program of its own, because `operation_journal_service_tests` already takes a minute and this one takes seconds.
- `src/app/operation_journal_reconcile.cpp` is one line, see above. `tests/path_writes_tests.cpp` needs an entry for the new file. The contract and the decision file have the wording for decision 1.
- `cmake/OperationJournalTests.cmake` is the packet's own.

## Test output

Windows, Release, offscreen. First on the code tip, then the other services on `24732c0b` with one more change in the report service, which none of them compiles:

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

- **The limit of 500 rows** has no test of its own.
- **Linux:** nothing of this part was compiled or run there. The hosted run is the first.
- **The full suite** wasn't run here. The viewer's sources didn't change except for that one line in the engine, which the viewer doesn't compile yet.
- **A real drive that is unplugged or hangs:** the tests simulate both.
- **What the first check costs at start-up** isn't measured, because nothing calls it yet. (b2) has to measure it with a full journal.

## Open questions for the lead

None.
