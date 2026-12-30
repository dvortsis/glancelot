# B2-SLIM-B3 (b2) handoff: the window for kept files, and recording switched on

Last step of part 3 of B2-SLIM-B. A window shows what an interruption left behind and offers to put it right, a command opens it, and `app/main.cpp` calls `install()`: **from here on the app records its changes to files.**

| | |
| --- | --- |
| Branch | `claude/b2-slim-b3-report`, stacked on `claude/b2-slim-b3-flows` (PR 128) |
| Exact base | `04627004`, the tip of PR 128, merged in |
| To see only this part | `git diff 04627004 HEAD` |
| State | See "Where this stands" |
| Order | **COPY-DURABLE (PR 126) has to land before this one,** because this one calls `install()` |

## Where this stands on December 29, 2026

- **Built and tested on Linux at `211414ac`:** 28 of 28 programs passed. **After that, and not built yet:**
  - rounds 3 to 8 of PR 126, merged forward (they are built and tested on Linux on their own branch). Two conflicts here: in the contract both sentences are kept, and in `byKind` both rules hold, with one row more in `afterAnErrorItsFolderWaits`. Since round 7 an error for a folder counts until the next start, so "Check again" in the report window settles nothing more there;
  - `b7e0686e`: a restart asks for the name of everything that it finds finished, not only of a copy with two names, and looks again at the next start when the drive reports an error (`operation_journal_reconcile.cpp`, note 4 of the second review of PR 126). New test: `whatIsFoundFinishedIsSettledOnceItIsSaved`, six rows;
  - `4ff9bfca`: a row's icon is no longer drawn once it has left the list (new test: `nothingIsDrawnOutsideOfTheList`, four rows), and the question before Discard says "It may be the last one" for a single copy (`discardAsksFirst` compares the whole sentence now).
- **Never built or run on Windows. Never reviewed.**
- The changes under "Fail-before evidence" are ready as one patch for this head.
- **Open runs:** the lead queues them. No result for this head. The Windows run of the stack at `bbdf2112` had not happened yet.
- **The icons outside of the list: the cause was not the one named here before.** The icons don't use the curve renderer. Qt 6.8.3's software renderer, which the tests and their pictures use, still draws a shape that lies wholly outside of its clip, and then without clipping. The app draws with the graphics card, or in safe mode with a software graphics device; both clip. So a person would see it only after forcing that renderer, which the app's safe mode undoes. The other lists of the app draw their icons in the same way, and at least those of the paste and trash dialogs show it in the pictures.
- **Next steps, in this order:** (1) build this head on Linux, run `command_routing` first, then the 28 programs and `lasting_notice_ui`, whose include line the lead adds with PR 126; (2) the changes under "Fail-before evidence"; (3) new pictures at 540 x 360; (4) the Windows run, with the first start of the app itself (`recovery_process`); (5) a review. This lands last, after PR 126, 125 and 128, because it switches recording on.

## What changed

- **`ui/RestartReport.qml`**: one list with everything that is kept, files that may be about a loss first. The current row opens and has the buttons that are possible for it: Put back, Show in folder, Move to Trash, Save a copy, Don't show again, Discard. It is loaded only when it is needed.
- **It opens by itself** for something new after the start-up check, and once per session when a change couldn't be recorded because the journal is full. It waits until no other dialog, slideshow or text entry is in the way.
- **The command "Show files kept after an interruption"** opens it at any time. Without kept files it is off and says so. While the first check runs it is available, and the window says that it is checking.
- **`app/main.cpp`** installs the journal before the first file service, checks once after the first picture (or when it is clear that there is none), and looks again after each change. In safe mode it checks only when the person asks.
- **`RestartReport`**: `empty`, `journalFull()`, and a check that doesn't make the `journal` folder (it is made when a change to files is prepared). Without the last one, the first start of somebody who only views photos would have changed the settings folder, and `scripts/verify-recovery.py` checks that it doesn't.
- The notice for a full journal names the command now.

The first Linux runs found three faults in the window, all fixed:

- "Waiting for an answer" stayed on after an action had ended (`itCanBeClosedWhileADriveHangs`).
- Home did nothing, and Page Up near the top neither, because the first line is a heading and can't be chosen (`everyRowOfALongListIsInReach`).
- After a jump to the top, the heading above the first row stayed out of sight (the same test).

## Tests

New: `restart_report_ui_tests` (`restart_report_ui`), through the shipped `Main.qml`, in one window, with a stand-in for the service and one case with the real one.

| Case | Test |
| --- | --- |
| Loads only when needed; the stand-in matches the real service | `theWindowLoadsOnlyWhenItIsNeeded`, `theStandInHasWhatTheRealServiceHas` |
| Command: off with its reason, on while it isn't checked, without a service | `theCommandIsOffOnlyWhenNothingIsKept` |
| A shortcut does nothing behind the open window | `keysDoNothingBehindTheWindow` |
| Checking; a drive that hangs; an answer after closing; the folder can't be used | `itSaysThatItIsChecking`, `itCanBeClosedWhileADriveHangs`, `theListCannotBeRead` |
| Waits for another dialog; minimized means not seen | `itWaitsForAnotherDialog`, `aMinimizedWindowHasShownNothing` |
| Order, counts of what isn't listed, no promise of undo or history | `filesComeFirst` |
| Full journal: once per session | `aFullJournalOpensItOnce` |
| What each row offers and says | `eachRowOffersWhatIsPossible`, `discardIsNotOfferedWhileTheRecordIsNeeded` |
| Actions: what they pass on, the focus after them, a double-click, every answer | `theActionNamesTheRow`, `theFocusGoesToTheRowThatFollows`, `aDoubleClickActsOnOneRow`, `keysWorkAfterADoubleClickOnARow`, `whatAnActionSays`, `anActionThatCannotStartSaysSo`, `savingACopy` |
| Discard: Cancel first, copies counted, second question, refusals | `discardAsksFirst`, `whatCannotBeReadNeedsASecondYes`, `theQuestionStaysWithItsRow`, `discardThatIsRefusedNamesThePlace` |
| 10,000 rows by keyboard | `everyRowOfALongListIsInReach` |
| 540x360, 100 % and 200 % text | `itFitsASmallWindowWithLargeText` |
| An icon that leaves the list, pixel by pixel, above and below it | `nothingIsDrawnOutsideOfTheList` |
| A real journal: announced, put back, nothing to say at the next start | `aPhotoIsPutBackThroughTheWindow` |

Added: `aFullJournalIsPassedOn` and the end of `aQuietStartSaysNothing` in `restart_report_tests`; `theReportNamesARenameThatWasKilled` in `operation_journal_service_tests` (a rename through a temporary name that is killed before its first step, and between its steps, is in the report). `reasons()` in `operation_journal_ui_tests` has the new sentence.

No test covers the lines in `app/main.cpp`. `recovery_process` starts the program and would notice a check in safe mode or a folder made by looking.

## Decisions taken

1. **A `ListView` whose closed rows all have the same height,** with only the current row open. Alternative: a `Repeater` as in the other dialogs, which would build 10,000 rows at once.
2. **`main.cpp` owns the service, and the controller only passes it on** (`QObject*`, read-only for QML, null where nobody sets it). It is declared before the controller, so it goes after all file services, and the QML engine goes before it.
3. **Safe mode uses the journal in the original settings folder,** because its own folder is deleted when it ends, and the records would go with it.
4. **After an action the focus goes to the row,** never to a button of the row that took its place, so a second press does nothing.
5. **"Don't show again" appears only for a place that can't be checked and that nobody has seen yet.** Being in front of the person counts as seen, so it is mostly there when the list was opened by the command.
6. **Discard isn't offered while the same record still leads to a file** or can't be looked at.
7. **Announced means in sight:** the window is open and not minimized. Otherwise the next start announces it again.
8. **The check waits for the first picture on screen;** without one, a timer looks every two seconds whether loading has ended.
9. **"Show in folder" uses the viewer's existing call,** which also marks the file on Windows.

10. **The icon goes by its opacity,** because the text beside it keeps its place then, and by its position in the list. Alternatives: the same in `ui/UiIcon.qml`, which would cost every icon of the app a look at the list around it, for a renderer that only tests use; or a `layer`, which would cost a texture per row.

## Grant check

`git diff --name-only 04627004 HEAD`:

```
CMakeLists.txt
app/main.cpp
cmake/OperationJournalTests.cmake
docs/contracts/OPERATION-JOURNAL.md
docs/handoff/B2-SLIM-B3-REPORT-HANDOFF.md
include/glancelot/viewer_controller.hpp
src/app/command_registry.cpp
src/app/mutation_journal.hpp
src/app/operation_journal_reconcile.cpp
src/app/restart_report.cpp
src/app/restart_report.hpp
src/app/viewer_controller.cpp
tests/operation_journal_service_tests.cpp
tests/operation_journal_tests.cpp
tests/operation_journal_ui_tests.cpp
tests/restart_report_tests.cpp
tests/restart_report_ui_tests.cpp
translations/glancelot_en_XA.ts
ui/Main.qml
ui/RestartReport.qml
```

Granted for this step by the lead:

- `ui/Main.qml`: the `Loader` (queue row), the term in `modalOpen`, the line in `commandBlockedReason`.
- `CMakeLists.txt`: `ui/RestartReport.qml` in `qt_add_qml_module`, and the journal's sources with `restart_report` in the app's target.
- `include/glancelot/viewer_controller.hpp`, `src/app/viewer_controller.cpp`: the property `restartReport` in its frozen form, with a setter for `main.cpp`.
- `app/main.cpp`, `ui/RestartReport.qml`, `src/app/restart_report.*`, the block in `src/app/command_registry.cpp`, the tests, `cmake/OperationJournalTests.cmake`, the catalog: queue row and earlier grants.

`src/app/mutation_journal.hpp` (the sentence for a full journal), `src/app/operation_journal_reconcile.cpp` with `tests/operation_journal_tests.cpp` (note 4 of the second review of PR 126) and `docs/contracts/OPERATION-JOURNAL.md` belong to the packet.

## Fail-before evidence

**None yet.** To run on the test machine, one change at a time, each with the test that should fail:

| Change | Test that should fail |
| --- | --- |
| Z1: No term in `modalOpen` | `keysDoNothingBehindTheWindow` |
| Z2: The command is never off; off while the check runs | `theCommandIsOffOnlyWhenNothingIsKept` |
| Z3: Opens without waiting for `free` | `itWaitsForAnotherDialog`, `aMinimizedWindowHasShownNothing` |
| Z4: `announcementShown` at the announcement | `itWaitsForAnotherDialog`, `aMinimizedWindowHasShownNothing` |
| Z5: No `fullSaid` | `aFullJournalOpensItOnce` |
| Z6: Rows in the order of the service, without groups | `filesComeFirst` |
| Z7: No counts of what isn't listed | `filesComeFirst` |
| Z8: Discard without `needed` | `discardIsNotOfferedWhileTheRecordIsNeeded` |
| Z9: The focus goes to the first button after an action | `theFocusGoesToTheRowThatFollows` |
| Z10: No `belongsToClickBefore` in front of a row's button | `aDoubleClickActsOnOneRow` |
| Z10b: `belongsToClickBefore` in `onClicked` instead | `keysWorkAfterADoubleClickOnARow` |
| Z10c: The question reads the current row, not the one it was opened for | `theQuestionStaysWithItsRow` |
| Z11: Discard without the question; the focus on Discard | `discardAsksFirst` |
| Z12: No second question | `whatCannotBeReadNeedsASecondYes` |
| Z13: An answer after closing isn't said | `itCanBeClosedWhileADriveHangs` |
| Z14: `Close` is off while an action runs | `itCanBeClosedWhileADriveHangs` |
| Z15: A `Repeater`, or every row open | `everyRowOfALongListIsInReach` |
| Z16: The current row isn't brought into sight | `everyRowOfALongListIsInReach`, `itFitsASmallWindowWithLargeText` |
| Z17: No `journalFull` from a worker; not taken back in the destructor | `aFullJournalIsPassedOn` |
| Z18: `check()` opens the journal in any case | `aQuietStartSaysNothing`, `recovery_process` |
| Z19: The record of a rename is written after its first step | `theReportNamesARenameThatWasKilled(between its steps)` |
| Z20: "Waiting for an answer" stays on after the action | `itCanBeClosedWhileADriveHangs` |
| Z21, Z22: Home and Page Up stop at a heading; the heading above the first row stays out of sight | `everyRowOfALongListIsInReach` |
| Z23, Z24, Z25: No question about the name in `byKind`, `byPlace`, `byContent` | `whatIsFoundFinishedIsSettledOnceItIsSaved` |
| Z29: Something is settled in a folder after an error | `afterAnErrorItsFolderWaits(copies with their own names, two operations)` |
| Z26: The icon is always drawn | `nothingIsDrawnOutsideOfTheList` |
| Z27: The icon goes only when its whole square is outside | `nothingIsDrawnOutsideOfTheList(record, above the list)` |
| Z28: One copy is spoken of as several | `discardAsksFirst(one copy)` |

## Test output

Linux test machine (Ubuntu 24.04, GCC, Release, off screen), `211414ac`:

```text
restart_report_ui 4.70 s, b1_followup_opened_ui 73.31 s, b1_followup_targets_ui 41.06 s, command_list_ui 39.77 s,
b1_followup_ui 31.05 s, folder_grid 207.11 s, dialog_frame_ui 29.97 s, export_ui 23.30 s, input_ui 69.03 s,
command_handlers_ui 33.04 s, asset_group_ui 67.90 s, recovery_process 26.07 s, operation_journal_service 30.25 s,
operation_journal_ui 18.27 s, operation_journal 19.15 s, meta_roles 16.33 s, restart_report 17.05 s,
literal_text_ui 7.29 s, asset_group 11.76 s, shortcuts_help 2.36 s, file_operation_service 0.97 s, copy_move 1.18 s,
recovery_startup 0.21 s, copy_safety 0.22 s, mutation 0.06 s, path_writes 0.08 s, distinct_names 0.01 s,
translation_coverage_ui 20.97 s
100% tests passed, 0 tests failed out of 28
```

Red runs on the way, and why:

| Run | Cause | To do differently |
| --- | --- | --- |
| `2733158b` | Files with the same time, a damaged folder name in a test, "Waiting" that stayed on, and a method named like a file operation | Decide with file times only when they can show a change |
| `e3449b41` (PR 126) | A lambda with a state of its own was used as a constant one | Compile before merging forward |
| `f27cf334` (PR 126) | A test hook counted in a copy of itself | Keep a hook's counter outside of the hook |
| `476fb9ad` | A patch for measuring, not the branch | None |
| `ea1b22a7`, `6d4cc5b7` | Home and Page Up at a heading; the test looked before the window had its new size | Test the first and the last row with every key; wait for the size |

## Unverified

- **On Windows, when its machine is ready:** the programs above. `restart_report_ui` and `operation_journal_ui` skip nothing on Linux, but they have never been compiled with MSVC. `recovery_process` starts the app itself, so it shows whether the app starts with recording switched on. And by hand in a test profile: end the program in the middle of a move, start it again, and look at the window.
- **Speed on a normal PC:** the first check under 2 seconds for one move of 20,000 files and for 500 unclear operations, and how smoothly 10,000 rows scroll on a screen. On the Linux test machine, off screen, the window opens with 10,000 rows in 0.19 s, and 30 rows down with the arrow key take 0.3 s.
- **The catalog was written by hand** in the style of the others. `lupdate` should find nothing new in the contexts "RestartReport", "Main" and "Journal".
- **The design review needs new pictures.** Those from the Linux run at `211414ac` are all looked at: the report at 1280 x 800 and at 540 x 360 with 100 % and 200 % text, each also with the next row open, and the question before Discard with one copy and with four.
  - *Fixed, not seen yet:* the icons outside of the list, and the wording for a single copy.
  - *Polish:* with 200 % text, the lines of a sentence in a row stand further apart than those of its title. The line height of 1.4 is the one that the other dialogs use.
  - *Good:* the title and Close stay in view in the smallest window, the opened row shows its actions, the row that is open has the focus ring, and the focus of Discard is on Cancel.
  - A real screen reader wasn't used.
- **The program under test writes to its settings folder now** once it changes a file. The tests that start it have a folder of their own; `acceptance_tests` and the window slot tests, which were still to check, don't start it.

## Open questions for the lead

None.
