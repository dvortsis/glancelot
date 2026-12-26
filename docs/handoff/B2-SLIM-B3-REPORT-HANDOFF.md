# B2-SLIM-B3 (b2) handoff: the window for kept files, and recording switched on

Last step of part 3 of B2-SLIM-B. A window shows what an interruption left behind and offers to put it right, a command opens it, and `app/main.cpp` calls `install()`: **from here on the app records its changes to files.**

| | |
| --- | --- |
| Branch | `claude/b2-slim-b3-report`, stacked on `claude/b2-slim-b3-flows` (PR 128) |
| Exact base | `c870711e`, the tip of PR 128 |
| To see only this part | `git diff c870711e HEAD` |
| State | **Never compiled or run on any system.** Local builds had stopped before it was written; see "Unverified" |
| Order | **COPY-DURABLE (PR 126) has to land before this one,** because this one calls `install()` |

## What changed

- **`ui/RestartReport.qml`**: one list with everything that is kept, files that may be about a loss first. The current row opens and has the buttons that are possible for it: Put back, Show in folder, Move to Trash, Save a copy, Don't show again, Discard. It is loaded only when it is needed.
- **It opens by itself** for something new after the start-up check, and once per session when a change couldn't be recorded because the journal is full. It waits until no other dialog, slideshow or text entry is in the way.
- **The command "Show files kept after an interruption"** opens it at any time. Without kept files it is off and says so. While the first check runs it is available, and the window says that it is checking.
- **`app/main.cpp`** installs the journal before the first file service, checks once after the first picture (or when it is clear that there is none), and looks again after each change. In safe mode it checks only when the person asks.
- **`RestartReport`**: `empty`, `journalFull()`, and a check that doesn't make the `journal` folder (it is made when a change to files is prepared). Without the last one, the first start of somebody who only views photos would have changed the settings folder, and `scripts/verify-recovery.py` checks that it doesn't.
- The notice for a full journal names the command now.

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

## Grant check

`git diff --name-only c870711e HEAD`:

```
CMakeLists.txt
app/main.cpp
cmake/OperationJournalTests.cmake
docs/contracts/OPERATION-JOURNAL.md
docs/handoff/B2-SLIM-B3-REPORT-HANDOFF.md
include/glancelot/viewer_controller.hpp
src/app/command_registry.cpp
src/app/mutation_journal.hpp
src/app/restart_report.cpp
src/app/restart_report.hpp
src/app/viewer_controller.cpp
tests/operation_journal_service_tests.cpp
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

`src/app/mutation_journal.hpp` (the sentence for a full journal) and `docs/contracts/OPERATION-JOURNAL.md` belong to the packet.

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

## Unverified

- **Everything.** To run on Linux: a build of the app, then `restart_report_ui`, `restart_report`, `operation_journal_ui`, `operation_journal_service`, `recovery_process`, `recovery_startup`, `translation_coverage_ui`, `literal_text_ui`, `command_handlers_ui`, `command_list`, `shortcuts_help`, `dialog_frame_ui`, `input_ui`, `grid_ui`, `export_ui`. Then the changes above. How long `restart_report_ui` takes isn't known; the limit for a new program is about 200 seconds.
- **On Windows, when its machine is ready:** the same list, and by hand in a test profile: end the program in the middle of a move, start it again, and look at the window.
- **Speed on a normal PC:** the first check under 2 seconds for one move of 20,000 files and for 500 unclear operations, and scrolling through 10,000 rows.
- **The catalog was written by hand** in the style of the others. `lupdate` should find nothing new in the contexts "RestartReport", "Main" and "Journal".
- **Nobody has looked at the window yet.** The rules of the ui-design skills were applied while writing; the check of the finished pictures (design-review) needs a build. A real screen reader wasn't used.
- **The program under test writes to its settings folder now** once it changes a file. The tests that start it have a folder of their own; `acceptance_tests` and the window slot tests, which were still to check, don't start it.

## Open questions for the lead

None.
