# B2-SLIM-B3 (b1) handoff: the file dialogs

Second half of part 3 of B2-SLIM-B, first step: the rename, new-folder, paste and trash dialogs use the recorded calls and say when a change can't be recorded. **`install()` is still called only by tests**, so in the app nothing is recorded yet and no notice can appear. That comes with (b2), together with the restart report.

| | |
| --- | --- |
| Branch | `claude/b2-slim-b3-flows`, stacked on `claude/b2-slim-b3` (PR 125) |
| Exact base | `a5cc25bd`: the tip of PR 125 (`7795a0b0`) with `lead/integrate-16` (`8cde690c`) merged in, without conflicts, because that has DIALOG-FRAME |
| To see only this part | `git diff a5cc25bd HEAD`. The pull request's own diff also shows batch 16 until PR 125 has it |
| State | **Never compiled or run on any system.** Local builds had stopped before it was written; see "Unverified" |

## What changed

- **Rename and new folder run on a worker** (`confirmRename`, `startCreateFolder`), so a slow drive no longer freezes the window. A second Enter does nothing. After 0.4 s the dialog says that it is still at work. Closing it doesn't stop the work: a failure is then shown as a notice that names the item.
- **A rename that stopped halfway comes back.** Only its message says under which name the item is now. So when its dialog was closed, the dialog opens again with that message, once nothing else is open, and stays until it is closed.
- **The notice.** "Glancelot can't record this change, so it can't check it after a crash.", followed by the reason and what helps. It is in all four confirmations, first in those for paste and trash, so that it is in sight in the smallest window. A screen reader hears it as an alert and in the dialog's message.
- **When it only turns out at the start,** the service offers the same plan again (`replaces`), and the dialog is back with the notice and the focus on Cancel.
- **An unrecorded move asks first**, with the focus on Cancel, once per reason and session. A copy runs and shows the small notice. A cut that didn't run can be pasted again.
- **Closing the window** meanwhile never shows two questions, and "Stop and close" asks nothing more.
- **The rest of an operation whose journal failed partway** is listed with its reason, for paste and trash, and counts as something to look at before the window closes.
- `src/app/mutation_journal.hpp`: `unrecordedText`, the notice with its reason, translated in the context "Journal" like the notice itself. `renameFinished` also gives `stranded`.
- `renamePath` and `createFolder` have no caller in QML any more. Tests still use them.

## Tests

New: `operation_journal_ui_tests` (`operation_journal_ui`), through the shipped `Main.qml` in one window, with a fake journal and a fake trash. A worker is held at a gate, so nothing depends on time.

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
| New folder: once per reason, a new reason, Escape, failure | `aNewFolderAsksOnceForAReason`, `aNewReasonIsShownFirst`, `aNewFolderGoesOnAfterEscape` |
| Copy: only the small notice, also after a slow check | `aCopyOnlySaysSo` |
| Move: Cancel first, cut still there, agreed once per reason | `aMoveAsksOncePerReason`, `aNewerCutIsNotReplaced` |
| The journal fails partway | `aMoveThatStopsPartwaySaysWhy`, `trashThatStopsPartwaySaysWhy` |
| Trash: known before or only at the start, one item or two; Stop | `trashSaysWhyItCannotBeRecorded`, `stopIsAnAnswerToo` |
| 540x360 with 200 % text | `theNoticeFitsTheSmallestWindow` |
| Closing the window | `neverTwoQuestionsAtOnce`, `stopAndCloseAsksNothingMore` |

Changed: `strandedRenameIsDisplaced` (gives `stranded`) and the test of the four reasons (gives the text) in `operation_journal_service_tests`; `aRenameThatStoppedHalfwayStaysOnScreen` in `b1_followup_ui_tests` waits now, because the rename runs on a worker.

An unrecorded move to another drive keeps its original until the copy is verified: `anUnrecordedMoveToAnotherDriveIsVerifiedFirst` in `operation_journal_service_tests`, from part 2.

## Decisions taken

1. **When a press brings up the notice, the focus goes to Cancel,** for a rename and a new folder too. Otherwise the second Enter of a double press would run the change before anybody had read the notice. When the notice was there before the press, the press is the answer to it.
2. **Closing the dialog doesn't stop a rename or a new folder.** It is one step on the disk, which can't be called back. The button says "Close" then. Alternative: keep the dialog open until it ends, which on a dead network drive could be minutes.
3. **A rename asked for while an earlier one still runs waits for it** and says so. Escape gives it up.
4. **The notice for a new folder stays until one was created,** also when the dialog was closed. The service accepts the second request for the same folder without asking, so the dialog must show why.
5. **The same reason under another folder name isn't asked again** in the same dialog.
6. **A failed rename leaves the button on.** What was in the way may be gone.
7. **The sentence is made in C++,** so that no QML file had to be added to the lead's list in `CMakeLists.txt`, and all four dialogs say the same.
8. **For a full journal the notice names only the reason.** What helps is the command "Show files kept after an interruption", which comes with (b2).
9. **The UI test target lists the sources of the monitor helper itself.** `cmake/OperationJournalTests.cmake` is included before that helper exists, and the labels need the test to be there before the last line of the root file.

## Fail-before evidence

**None yet.** To run on the test machine, one change at a time, each with the test that should fail:

| Change | Test that should fail |
| --- | --- |
| Y1: One text for all reasons | `renameSaysWhyItCannotBeRecorded` |
| Y2: The notice doesn't stop the press that brought it up | `aNewReasonIsShownFirst`, `aMoveAsksOncePerReason` |
| Y3: The focus stays where it was when the notice comes up | `aPressThatBringsUpTheNoticeDoesNotRename`, `aNewFolderAsksOnceForAReason` |
| Y4: No check for a rename that is already running | `aPressThatBringsUpTheNoticeDoesNotRename(Enter twice)` |
| Y5: A failure after Escape isn't said | `aRenameGoesOnAfterEscape` |
| Y6: Escape leaves "waiting" on | `escapeWhileItWaitsRenamesNothing` |
| Y7: A late result belongs to whatever dialog is open | `aLateFailureLeavesTheNextDialogAlone` |
| Y8: The plan isn't made again after a failure | `theSameNameCanBeTriedAgain` |
| Y9: Stopped halfway after Escape gives only a notice; it doesn't wait for another dialog | `aRenameThatStoppedHalfwayComesBack` |
| Y10: The folder's notice goes when the dialog closes | `aNewFolderAsksOnceForAReason` |
| Y11: The small notice counts as seen when the dialog was open | `aCopyOnlySaysSo(after a slow check)` |
| Y12: The cut isn't marked again; it is marked over a newer one | `aMoveAsksOncePerReason`; `aNewerCutIsNotReplaced` |
| Y13: A move isn't asked about; it is asked about every time | `aMoveAsksOncePerReason` |
| Y14: `NotRecorded:` is shown as it is | `aMoveThatStopsPartwaySaysWhy` |
| Y15: The trash dialog doesn't take the plan that comes back | `trashSaysWhyItCannotBeRecorded` |
| Y16: Stop is forgotten when the plan comes back | `stopIsAnAnswerToo` |
| Y17: A trash batch that stopped partway counts as stopped by the user | `trashThatStopsPartwaySaysWhy` |
| Y18: The notice comes after the names | `theNoticeFitsTheSmallestWindow` |
| Y19: The question comes up over the one about closing; it comes up after "Stop and close" | `neverTwoQuestionsAtOnce`; `stopAndCloseAsksNothingMore` |
| Y20: `renameFinished` without `stranded` | `strandedRenameIsDisplaced`, `aRenameThatStoppedHalfwayComesBack` |

## Grant check

`git diff --name-only a5cc25bd HEAD`:

```
cmake/OperationJournalTests.cmake
docs/handoff/B2-SLIM-B3-FLOWS-HANDOFF.md
src/app/mutation_journal.hpp
src/app/mutation_service.cpp
tests/b1_followup_ui_tests.cpp
tests/operation_journal_service_tests.cpp
tests/operation_journal_ui_tests.cpp
translations/glancelot_en_XA.ts
ui/DeleteFlow.qml
ui/Main.qml
ui/RenameFlow.qml
ui/TransferFlow.qml
```

The three flows, their tests and the catalog are granted for this step; `ui/Main.qml` is the one granted line in the block of `RenameFlow`. `cmake/OperationJournalTests.cmake` is the packet's own.

## Unverified

- **Everything.** To run on Linux: a build, then `operation_journal_ui`, `operation_journal_service`, `mutation`, `asset_group`, `asset_group_ui`, `b1_followup_ui`, `b1_followup_opened_ui`, `b1_followup_targets_ui`, `dialog_frame_ui`, `command_handlers_ui`, `translation_coverage_ui`, `literal_text_ui`, `distinct_names`. Then the changes above. How long `operation_journal_ui` takes isn't known; the limit for a new program is about 200 seconds.
- **On Windows, when its machine is ready:** the same list.
- **The catalog was written by hand** in the style of the others. `lupdate` should find nothing new in the contexts "RenameFlow" and "Journal".
- **Nobody has looked at the dialogs yet.** The rules of the ui-design skills were applied while writing; the check of the finished pictures (design-review) needs a build. A real screen reader wasn't used.
- PR 114 (long paths) also changes `ui/DeleteFlow.qml` and the rename. The changes here are small there, but a conflict is likely.

## Open questions for the lead

1. **Closing the window during a rename doesn't ask.** The question before closing covers copies, moves and the trash. For a rename or a new folder, `~MutationService` waits up to five seconds and then leaves the worker behind. Before this change the window was frozen instead. A rename that only changes upper and lower case can take two steps, and if the program ends between them the item keeps its temporary name. Once (b2) installs the journal, the record names both and the restart report shows it; without a record nothing does. Is that enough for 1.0, or should the question before closing cover these two as well? That is a small change in `ui/TransferFlow.qml`, and I suggest making it.
