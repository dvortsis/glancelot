# B2-SLIM-B3 (b1) handoff: the file dialogs

Second half of part 3 of B2-SLIM-B, first step: the rename, new-folder, paste and trash dialogs use the recorded calls and say when a change can't be recorded. **`install()` is still called only by tests**, so in the app nothing is recorded yet and no notice can appear. That comes with (b2), together with the restart report.

| | |
| --- | --- |
| Branch | `claude/b2-slim-b3-flows`, stacked on `claude/b2-slim-b3` (PR 125) |
| Exact base | `266a9711`, the tip of PR 125, merged in. `main` at `5bcb9bdf` came with it |
| To see only this part | `git diff 266a9711 HEAD` |
| Reviewed before | `B2-SLIM-B3-FLOWS-REVIEW.md` and `-R2.md`, both CHANGES REQUIRED. "Third round" below answers the second one. `-R3.md`: APPROVED at `23853b44` by reading. `B2-SLIM-B3-LAST-FIXES-REVIEW.md`: APPROVED at `3fcb49e3` by reading |
| New since that review | The merge of PR 125 with `main` in it (below). Confirmed in the same document at `1019b2bb`: one line in `ui/TransferFlow.qml` with its test (a paste that "Stop and close" drops is named if the window stays: "What you pasted last wasn't copied.", so that it can't be taken for an earlier copy that stopped partway) |
| State | See "Where this stands" |

## The merge of `main` (December 31, 2026)

Batch 16, with DIALOG-FRAME, was merged here before. So `main` brought only batch 17. Three places conflicted, because PR 126 had to be fitted to DIALOG-FRAME too, and this branch had done that already. This branch's side was kept in all three:

| Place | Resolution |
| --- | --- |
| `ui/RenameFlow.qml`, the Create button | `executeCreateFolder(true)`, as before |
| `ui/TransferFlow.qml`, the results' footer | The condition that knows `Incomplete: NotRecorded`, as before |
| `translations/glancelot_en_XA.ts` | The entries of this branch, which include both of the other side's |

One test from `main` didn't fit, without a conflict: `renaming` in `tests/long_paths_ui_tests.cpp` called `executeRename` without the argument that it has here. It passes `true` now, as the button does. That program is built only on Windows, so no Linux run can show such a thing.

Compared afterwards: in `ui/` and in the catalog, the difference to `1019b2bb` is exactly what batch 17 changed there.

## Where this stands on December 31, 2026

- **The second and third round are built and tested on Linux** at the top of the stack (`26d86531`): every program of this part passed. The one line since then has never been built.
- **What PR 126 changed here.** Its rounds changed `ui/TransferFlow.qml`, and rounds 4, 5 and 7 also `ui/RenameFlow.qml`; the conflicts were solved by hand (see below), so a reviewer should look at both files. Since round 7 a notice can say that it stays (`tellLater(text, keep)`); here only the new folder that could not be removed uses that.
- **Never built or run on Windows.**
- **Open runs:** the whole stack at the head of PR 129, which is queued. No result for this head.
- The changes under "Fail-before evidence" are ready as one patch for this head.
- **Next steps, in this order:** (1) the Linux run; (2) the changes under "Fail-before evidence", one at a time; (3) the Windows run; (4) the reviewer's look at the third round. PR 126 and PR 125 land first.

## Third round

| Point of the second review | What changed | Test |
| --- | --- | --- |
| 1. A program that doesn't compile | The helper `invoke` can call a function without arguments | the build |
| 2. Two calls with too few arguments | `executeRename(true)`, as the button does it; `tellLater` with all three | `asset_group_ui`, `aFailureThatStillWaitsKeepsTheWindow` |
| 3. Cancel while files are counted | Such a batch ends as a cancelled one. Nothing is offered or started again, and what was cut stays cut. That now holds for every paste that is cancelled before its first item | `cancelWhileCountingIsAnAnswerToo` |
| 4. The keyboard behind the closing question | A dialog under it gets the focus when the question has closed | `theQuestionKeepsTheFocus` |
| 5. The notice was spoken twice | All changes of one moment are spoken once, at its end | `theNoticeIsSpokenOnce` |
| 6. A paste that is still being checked | The window waits for it and says so. When it starts, the question becomes the one about a copy or move, with "Stop and close". When it has to ask first, the window stays and it asks | `closingWaitsForAPasteThatIsBeingChecked` |
| 7. "Stop and close" and an open paste dialog | The dialog keeps its content until the window closes. Nothing starts from it meanwhile. A paste without a dialog is dropped, and the window says so if it stays | `stopAndCloseLeavesAnOpenDialogAlone`, `whatStoppedByItselfIsShownBeforeTheWindowGoes` |
| 8. The question grows | Each line that is new is spoken | `nothingOpensOverTheQuestion` |
| What an open dialog under the question says about where an item is | The question says it too | `theQuestionSaysWhereTheItemIs` |

## Second round

| Point of the review | What changed | Test |
| --- | --- | --- |
| What nobody has read yet | It is part of the question before the window closes. When nothing runs any more, the first close is refused and shows the text; the second one closes the window | `whatWaitsIsReadBeforeTheWindowGoes`, with a real rename that stops halfway |
| A folder that was moved or copied in part | Its line in the results says so and why, the list doesn't claim that the files are where they were, and the window doesn't close over it | `aFolderThatStopsPartwaySaysSo`, `whatStoppedByItselfIsShownBeforeTheWindowGoes`, `whatCouldNotBeCheckedIsSaid` |
| (1) A rename or a new folder that still waits | The question names it, and the window waits for it. When it can't run, the window stays and says why | `closingWaitsForWhatHasNotStarted` |
| (2) The notice is spoken | In all dialogs, when it comes up in an open one. The small notice too | `theNoticeIsSpokenInAnOpenDialog`, `aCopyOnlySaysSo` |
| (3) Late failures stay until they are closed | Also "wasn't created" | `aNewFolderGoesOnAfterEscape`, `aNewFolderIsCreatedOnAWorker` |
| Enter | In the name field it never agrees to a notice: it goes to Cancel, and the notice is spoken again. Only "Rename anyway", "Create anyway" and "Move anyway" agree | `renameSaysWhyItCannotBeRecorded`, `aNewFolderAsksOnceForAReason` |
| New folder | Agreed once per reason and session, then the small notice. The notice in the dialog is what the journal said last | `aNewFolderAsksOnceForAReason` |
| A second copy that can't be recorded | No notice again for the same reason | `aCopyOnlySaysSo` |
| No dialog opens over the closing question, or over another dialog | What comes back waits, and the question says that it does | `noDialogOpensOverAnother`, `nothingOpensOverTheQuestion`, `theQuestionStaysWhileACopyGoesOn` |
| The reason, when something newer was asked for | All three services give the whole notice with its reason | `theReasonIsNotLost`; the trash takes no new request while it is at work, so it has no row |
| D1 | At 540x360 with 200 % text the item, where it goes and the buttons stay in sight, and the notice scrolls | `theNoticeFitsTheSmallestWindow` |
| D2 to D4 | "Not moved yet." and its like come first once a press has brought the notice up. The small notice has the sign of the dialogs, and more time for a long text. The title says what still runs | the tests above |
| From PR 126 | Names in notices are shortened in the middle to 40 characters, so that three long ones don't push the button out of the smallest window. A screen reader still gets the whole names of new folders | `longNamesLeaveTheButtonInSight` |

**Small things that stay:**

- When the reason changes between the notice and "anyway" for the same rename or folder, the person has agreed to the earlier one.
- A paste whose plan is still being made doesn't count as work when the window closes and nothing else runs. Nothing has started then.
- A press that began on "Rename" and ends after the button became "Rename anyway" counts.

## What changed

- **Rename and new folder run on a worker** (`confirmRename`, `startCreateFolder`), so a slow drive no longer freezes the window. A second Enter does nothing. After 0.4 s the dialog says that it is still at work. Closing it doesn't stop the work: a failure is then shown as a notice that names the item.
- **A rename that stopped halfway comes back.** Only its message says under which name the item is now. So when its dialog was closed, the dialog opens again with that message, once nothing else is open, and stays until it is closed.
- **The notice.** "Glancelot can't record this change, so it can't check it after a crash.", followed by the reason and what helps. It is in all four confirmations, first in those for paste and trash, so that it is in sight in the smallest window. A screen reader hears it as an alert and in the dialog's message.
- **When it only turns out at the start,** the service offers the same plan again (`replaces`), and the dialog is back with the notice and the focus on Cancel.
- **An unrecorded move asks first**, with the focus on Cancel, once per reason and session. A copy runs and shows the small notice. A cut that didn't run can be pasted again.
- **Closing the window** meanwhile never shows two questions, and "Stop and close" asks nothing more.
- **Closing the window while a rename or a new folder runs asks first** and names it, with the focus on "Keep Glancelot open". When it is done, the window closes by itself; when it failed, the window stays and shows why. "Close anyway" closes at once.
- **The rest of an operation whose journal failed partway** is listed with its reason, for paste and trash, and counts as something to look at before the window closes.
- `src/app/mutation_journal.hpp`: `unrecordedText`, the notice with its reason, translated in the context "Journal" like the notice itself. `renameFinished` also gives `stranded`.
- `renamePath` and `createFolder` have no caller in QML any more. Tests still use them.

Conflicts came up when PR 126 was merged forward. Two were in `onBatchFinished` in `ui/TransferFlow.qml`. The first time both sides had added lines, and both are kept. The second time PR 126 had changed the text of its notice; the new text is used.

In round 4, PR 126 got a smaller form of this branch's New folder dialog. **This branch's `ui/RenameFlow.qml` was kept as it was.** The line about unconfirmed copies is below the outcome in the list of results here, and in the dialog's message, so a screen reader hears it; `whatCannotBeConfirmedIsSaidInTheResults` allows for that place.

Round 5 of PR 126 changed the smaller form, and its changes are made here by hand: the waiting state doesn't blink, the waiting state and an error are announced, and the failure's words are the new ones. A failure of a dialog that was closed is said once no dialog is open; here that holds for a rename as well. If a rename that stopped halfway has to be shown first, the notice comes after it. **Round 6:** Rename does the same as New folder: its waiting state and its error are announced, and the waiting state doesn't blink when it goes from waiting to renaming. While such a notice waits, the window doesn't close by itself (`aFailureThatStillWaitsKeepsTheWindow`).

## Tests

New: `operation_journal_ui_tests` (`operation_journal_ui`), through the shipped `Main.qml`, in one window until the last cases close it, with a fake journal and a fake trash. A worker is held at a gate, so nothing depends on time.

| Case | Test |
| --- | --- |
| Each reason, word for word, and no promise of undo or history | `renameSaysWhyItCannotBeRecorded` |
| Enter twice; the notice only turns up at the start | `aPressThatBringsUpTheNoticeDoesNotRename` |
| Recorded: not a word | `aRenameIsRecordedWithoutAWord` |
| Escape during a slow rename: it ends well, fails, or can't be recorded | `aRenameGoesOnAfterEscape` |
| Cancelling: Escape before it started | `escapeWhileItWaitsRenamesNothing` |
| A late failure while the next dialog is open | `aLateFailureLeavesTheNextDialogAlone` |
| The same name again after a failure | `theSameNameCanBeTriedAgain` |
| Stopped halfway after Escape; behind another dialog | `aRenameThatStoppedHalfwayComesBack` |
| New folder: once per reason and session, a new reason, Escape, failure | `aNewFolderAsksOnceForAReason`, `aNewReasonIsShownFirst`, `aNewFolderGoesOnAfterEscape` |
| Copy: only the small notice, also after a slow check | `aCopyOnlySaysSo` |
| Move: Cancel first, cut still there, agreed once per reason | `aMoveAsksOncePerReason`, `aNewerCutIsNotReplaced` |
| The journal fails partway | `aMoveThatStopsPartwaySaysWhy`, `trashThatStopsPartwaySaysWhy` |
| Trash: known before or only at the start, one item or two; Stop | `trashSaysWhyItCannotBeRecorded`, `stopIsAnAnswerToo` |
| 540x360 with 200 % text | `theNoticeFitsTheSmallestWindow` |
| Closing the window during a move that can't be recorded | `neverTwoQuestionsAtOnce`, `stopAndCloseAsksNothingMore` |
| Closing the window during a rename or a new folder: done, failed, kept open, "Close anyway" on a drive that hangs | `closingWaitsForARename`, `aWindowThatStaysIsNotClosedLater`, `closeAnywayEndsInTime` |

Changed: `strandedRenameIsDisplaced` (gives `stranded`) and the test of the four reasons (gives the text) in `operation_journal_service_tests`; `aRenameThatStoppedHalfwayStaysOnScreen` in `b1_followup_ui_tests` waits now, because the rename runs on a worker.

An unrecorded move to another drive keeps its original until the copy is verified: `anUnrecordedMoveToAnotherDriveIsVerifiedFirst` in `operation_journal_service_tests`, from part 2.

## Decisions taken

1. **When a press brings up the notice, the focus goes to Cancel,** for a rename and a new folder too. Otherwise the second Enter of a double press would run the change before anybody had read the notice. When the notice was there before the press, the press is the answer to it.
2. **Closing the dialog doesn't stop a rename or a new folder.** It is one step on the disk, which can't be called back. The button says "Close" then. Alternative: keep the dialog open until it ends, which on a dead network drive could be minutes.
3. **A rename asked for while an earlier one still runs waits for it** and says so. Escape gives it up.
4. **Closing the New folder dialog takes the service's offer back,** with an empty name, as an empty `planRename` does for a rename. The service would accept the same folder without asking otherwise.
5. **A reason that was agreed to isn't asked about again** in this session, whatever the folder is called. The folder is created, and the small notice says it (lead decision).
6. **A failed rename leaves the button on.** What was in the way may be gone.
7. **The sentence is made in C++,** so that no QML file had to be added to the lead's list in `CMakeLists.txt`, and all four dialogs say the same.
8. **The notice never says "try again",** because a copy, and a move that was agreed to, already runs while it is shown.
9. **For a full journal the notice names only the reason.** What helps is the command "Show files kept after an interruption", which comes with (b2).
10. **A rename can't be stopped, so the question offers no "Stop".** The window closes by itself once it is done (decided by the lead). After a copy, a move or a trash batch that ends before the question is answered, the window stays, as before.
11. **The UI test target lists the sources of the monitor helper itself.** `cmake/OperationJournalTests.cmake` is included before that helper exists, and the labels need the test to be there before the last line of the root file.

12. **The closing question has a third form,** "Close Glancelot?", for when nothing runs but something wasn't read. It has the same two buttons. *Alternative:* open what waits at once, which would put a dialog over the one that is open.
13. **What comes back behind the question, waits.** A list of results or an offer opens when the question is gone, and until then the question has a line about it.
14. **The notice and the item it is about are inline components of `ui/RenameFlow.qml`** (`UnrecordedNotice`, `NoticeSubject`), and the other two flows use them from there. A file of its own would need a line in the root `CMakeLists.txt`.
15. **A small notice stays 60 ms for each letter,** and at least six seconds.

## Fail-before evidence

**None yet.** To run on the test machine, one change at a time, each with the test that should fail:

| Change | Test that should fail |
| --- | --- |
| Y1: One text for all reasons | `renameSaysWhyItCannotBeRecorded` |
| Y2: The notice doesn't stop the press that brought it up | `aNewReasonIsShownFirst`, `aMoveAsksOncePerReason` |
| Y3: The focus stays where it was when the notice comes up | `aPressThatBringsUpTheNoticeDoesNotRename`, `aNewFolderAsksOnceForAReason` |
| Y4: No check for a rename that is already running | `aPressThatBringsUpTheNoticeDoesNotRename(Enter twice)` |
| Y5: A failure after Escape isn't said | `aRenameGoesOnAfterEscape` |
| Y6: Closing the dialog leaves "waiting" on | `escapeWhileItWaitsRenamesNothing` |
| Y7: A late result belongs to whatever dialog is open | `aLateFailureLeavesTheNextDialogAlone` |
| Y8: The plan isn't made again after a failure | `theSameNameCanBeTriedAgain` |
| Y9: Stopped halfway after Escape gives only a notice; it doesn't wait for another dialog | `aRenameThatStoppedHalfwayComesBack` |
| Y10: What was agreed to for a new folder is forgotten | `aNewFolderAsksOnceForAReason` |
| Y11: The small notice counts as seen when the dialog was open | `aCopyOnlySaysSo(after a slow check)` |
| Y12: The cut isn't marked again; it is marked over a newer one | `aMoveAsksOncePerReason`; `aNewerCutIsNotReplaced` |
| Y13: A move isn't asked about; it is asked about every time | `aMoveAsksOncePerReason` |
| Y14: `NotRecorded:` is shown as it is | `aMoveThatStopsPartwaySaysWhy` |
| Y15: The trash dialog doesn't take the plan that comes back | `trashSaysWhyItCannotBeRecorded` |
| Y16: Stop is forgotten when the plan comes back | `stopIsAnAnswerToo` |
| Y17: A trash batch that stopped partway counts as stopped by the user | `trashThatStopsPartwaySaysWhy` |
| Y18: The notice comes after the names | `theNoticeFitsTheSmallestWindow` |
| Y19: The question comes up over the one about closing, or over another dialog | `neverTwoQuestionsAtOnce` |
| Y20: `renameFinished` without `stranded` | `strandedRenameIsDisplaced`, `aRenameThatStoppedHalfwayComesBack` |
| Y21: Closing doesn't look at a rename; not at a new folder | `closingWaitsForARename` |
| Y22: The window doesn't close when it is done; it closes although it failed | `closingWaitsForARename` |
| Y23: "Keep Glancelot open" doesn't last | `aWindowThatStaysIsNotClosedLater` |
| Y24: "Close anyway" is refused; the service waits without a limit | `closeAnywayEndsInTime` |
| Y25: The window closes while a failure still waits; Y26: that is said behind an open dialog | `aFailureThatStillWaitsKeepsTheWindow` |
| Y27: The waiting state of New folder blinks | `aSecondNewFolderWaitsForTheFirst` |
| Y28, Y29: The waiting state, or the error, isn't announced | `aNewFolderIsCreatedOnAWorker`, `aSecondNewFolderWaitsForTheFirst` |
| Y31, Y32: Rename's waiting state, or its error, isn't announced | `aRenameGoesOnAfterEscape`, `aLateFailureLeavesTheNextDialogAlone`; `theSameNameCanBeTriedAgain` |
| Y33: The waiting state of Rename blinks | `aLateFailureLeavesTheNextDialogAlone` |
| Y34, Y35: The window closes over what wasn't read; a rename that stopped halfway isn't part of that | `whatWaitsIsReadBeforeTheWindowGoes` |
| Y36, Y39: No words of its own for a folder that stopped partway; "still where they were" below it | `aFolderThatStopsPartwaySaysSo`, `whatCouldNotBeCheckedIsSaid` |
| Y37: The window closes over that | `whatStoppedByItselfIsShownBeforeTheWindowGoes` |
| Y38: What waits doesn't count as work | `closingWaitsForWhatHasNotStarted` |
| Y40: The notice isn't spoken in an open dialog | `theNoticeIsSpokenInAnOpenDialog` |
| Y41: A late failure of a new folder goes by itself | `aNewFolderGoesOnAfterEscape` |
| Y42, Y43: Enter in the name agrees | `renameSaysWhyItCannotBeRecorded`; `aNewFolderAsksOnceForAReason` |
| Y44, Y45: The notice without its reason | `theReasonIsNotLost` |
| Y46: Every copy says it again | `aCopyOnlySaysSo` |
| Y47: The offer for a folder isn't taken back | `newFolderAsksOnceWhenItCannotBeRecorded` |
| Y48: The item isn't kept in sight | `theNoticeFitsTheSmallestWindow` |
| Y49, Y52: Whole names in the notice; short ones for the screen reader | `longNamesLeaveTheButtonInSight` |
| Y51: The trash dialog opens over another one | `noDialogOpensOverAnother` |
| Y30: The results' message leaves out the unconfirmed copies | `whatCannotBeConfirmedIsSaidInTheResults` |

Third round:

| Change | Test that should fail |
| --- | --- |
| Y53: A cancelled batch is offered again | `cancelWhileCountingIsAnAnswerToo`, `stopAndCloseAsksNothingMore` |
| Y54: The cut is spent by a paste that never began | `cancelWhileCountingIsAnAnswerToo` |
| Y55: The notice is spoken for each change | `theNoticeIsSpokenOnce` |
| Y56, Y57: The question doesn't wait for a paste that is being checked; it doesn't change when that starts | `closingWaitsForAPasteThatIsBeingChecked` |
| Y58: The open paste dialog is emptied | `stopAndCloseLeavesAnOpenDialogAlone` |
| Y63: The dropped paste isn't named | `whatStoppedByItselfIsShownBeforeTheWindowGoes` |
| Y59: What the question adds isn't spoken | `nothingOpensOverTheQuestion` |
| Y60: The question doesn't say where the item is | `theQuestionSaysWhereTheItemIs` |
| Y61, Y62: The dialog below takes the focus | `theQuestionKeepsTheFocus` |

## Grant check

`git diff --name-only 266a9711 HEAD`, without the files of batch 16:

```
cmake/OperationJournalTests.cmake
docs/WORK-QUEUE.yaml
docs/decisions/2026-12-21-b2-slim.md
docs/handoff/B2-SLIM-B3-FLOWS-HANDOFF.md
src/app/copy_move_service.cpp
src/app/file_operation_service.cpp
src/app/mutation_journal.hpp
src/app/mutation_service.cpp
tests/asset_group_ui_tests.cpp
tests/b1_followup_ui_tests.cpp
tests/lasting_notice_ui_tests.cpp
tests/operation_journal_service_tests.cpp
tests/operation_journal_ui_tests.cpp
translations/glancelot_en_XA.ts
ui/DeleteFlow.qml
ui/Main.qml
ui/RenameFlow.qml
ui/TransferFlow.qml
```

The three flows, their tests and the catalog are granted for this step; `ui/Main.qml` has the two granted lines, in the blocks of `RenameFlow` and `TransferFlow`. `cmake/OperationJournalTests.cmake` is the packet's own. The row in the queue names them now. One line each in `copy_move_service.cpp` and `file_operation_service.cpp` gives the reason of the notice. `tests/lasting_notice_ui_tests.cpp` is COPY-DURABLE's; the new test there is for the lead's last point about PR 126. The decision file has the lead's decisions of December 30.

**UI skills:** `application-interface-design` was read before the QML work of the second round.

## Test output

**Second and third round,** Linux test machine, at the top of the stack (`26d86531`): every program of this part passed, `operation_journal_ui` in 33 s and `asset_group_ui` in 88 s.

**First round,** Linux test machine (Ubuntu 24.04, GCC, Release, off screen), at the top of the stack (PR 129, `211414ac`), which contains this branch as it was then:

```text
operation_journal_ui 18.3 s, operation_journal_service 30.3 s, asset_group_ui 67.9 s, asset_group 11.8 s, b1_followup_ui 31.1 s,
b1_followup_opened_ui 73.3 s, b1_followup_targets_ui 41.1 s, dialog_frame_ui 30.0 s, command_handlers_ui 33.0 s,
translation_coverage_ui 21.0 s, literal_text_ui 7.3 s, mutation, distinct_names: passed
```

This branch by itself wasn't built.

## Unverified

- **On Windows, when its machine is ready:** `operation_journal_ui`, `operation_journal_service`, `mutation`, `asset_group`, `asset_group_ui`, `b1_followup_ui`, `b1_followup_opened_ui`, `b1_followup_targets_ui`, `dialog_frame_ui`, `command_handlers_ui`, `translation_coverage_ui`, `literal_text_ui`, `distinct_names`. What only Windows can prove here:
  - `distinct_names`: Linux runs only the cases about how such a name is written. All that rename, copy, export or trash files are Windows only, so its pass on Linux (0.01 s) says little.
  - `operation_journal_service`: rows that Linux skips: `aLeftoverIsADayOld` (made or changed just now; made or changed almost a day ago; both older), `aNameThatEndsInADotIsLeftAlone`, `aProgramThatHasTheCopyOpen` (all 8).
  - `asset_group`: rows that Linux skips: `aSourceOpenForWritingIsKept`, `aSourceBeingReadIsStillRemovedAtOnce`, `aShortcutIsAnOrdinaryFile`, `anUnreadableShortcutTakesNothingFromItsTarget`, `aFolderIsNeverPutIntoItself(drive)`.
  - No row of the three UI programs is skipped on Linux.
- **The catalog was written by hand** in the style of the others. `lupdate` should find nothing new in the contexts "RenameFlow" and "Journal".
- **The pictures are looked at.** From a Linux run at `211414ac`: the unrecorded move at 1280 x 800, and "New folder", rename, paste (as a move) and trash at 540 x 360 with 200 % text.
  - *Good:* in all of them the notice is in sight, the buttons are whole, and there is a bar where the text goes on below. For "New folder", paste and trash the focus is on Cancel; for rename it is in the name.
  - *Important, but only in tests:* under the paste and trash dialogs a file icon from the list of items shows beside the buttons, although the list has scrolled it away. Qt 6.8.3's software renderer, which the tests use, draws a shape without clipping once it lies wholly outside of the clip. The app draws with the graphics card, or in safe mode with a software graphics device, and both clip. These lists were there before this branch and aren't changed here. PR 129 avoids it in its own list.
  - *Polish:* at 200 % text the lines of the notice stand further apart in the paste and trash dialogs than in the rename dialog, because only their label has a line height of 1.4.
  - A real screen reader wasn't used.
- PR 114 (long paths) also changes `ui/DeleteFlow.qml` and the rename. The changes here are small there, but a conflict is likely.

## Open questions for the lead

None.
