# B2-SLIM-B3 (b2) handoff: the window for kept files, and recording switched on

Last step of part 3 of B2-SLIM-B. A window shows what an interruption left behind and offers to put it right, a command opens it, and `app/main.cpp` calls `install()`: **from here on the app records its changes to files.**

| | |
| --- | --- |
| Branch | `claude/b2-slim-b3-report`, stacked on `claude/b2-slim-b3-flows` (PR 128) |
| Exact base | `ac400e00`, the tip of PR 128, merged in, and `main` at `f4e12ffd` (with batch 18) |
| To see only this part | `git diff ac400e00 cfeda6a6`, then `git show --remerge-diff 809d44b8` (the merge of `main`) and `git diff 809d44b8 HEAD` |
| Reviewed before | `B2-SLIM-B3-REPORT-REVIEW.md`, CHANGES REQUIRED, at `e3b17a44`: see "Second round". `B2-SLIM-B3-REPORT-REVIEW-R2.md`, CHANGES REQUIRED, at `26d86531`: see "Third round". `B2-SLIM-B3-LAST-FIXES-REVIEW.md`: APPROVED at `2732b21d` by reading. `B2-STACK-MERGE-REVIEW.md`, CHANGES REQUIRED for this PR only, at `d33ca668`: see "After the review of the merge". `B2-SLIM-B3-REPORT-REVIEW-LAST.md`: APPROVED at `66fef92c` by reading. `B2-RESULT-DIALOGS-REVIEW.md`, CHANGES REQUIRED for one small point, at `272af9aa`: see "After the review of the results". Confirmed at `b60f529f`, with one more point to change. APPROVED at `777e6343` by reading |
| New since the last review | `git diff 777e6343 cfeda6a6`: see "After the first run with `main`". Then the merge of batch 18, `809d44b8`, and "Show in folder", `git diff 809d44b8 ba627948`: see the section after this table. `B2-SLIM-B3-REPORT-SHOW-REVIEW.md`: APPROVED at `ba627948` by reading, with five notes. Since then, `git diff ba627948 HEAD`: N1, N4 and N5 |
| State | See "Where this stands" |
| Order | **COPY-DURABLE (PR 126) has to land before this one,** because this one calls `install()` |

## The merge of batch 18, and "Show in folder"

**Resolved by hand: only `docs/WORK-QUEUE.yaml`,** in `809d44b8`, two rows. `B2-SLIM-B` has this branch's `granted_files` and `main`'s newer `state_note`. `COPY-DURABLE` has `main`'s `state_note`. Git joined these by itself: `CMakeLists.txt` (two `include` lines), `include/glancelot/viewer_controller.hpp` (a comment), `src/app/viewer_controller.cpp` (`revealInFileManager()`), `ui/Main.qml` (the `Binding` for animations) and the catalog.

Since batch 18, a yes from `ViewerController::revealInFileManager()` means only that the request was taken. Its message comes later, in the viewer, behind this window. So the window has an action of its own now:

| Case | What happens | Test |
| --- | --- | --- |
| The system can't show the file | The window says it itself: "“…” couldn't be shown. It may be gone, or its folder can't be opened." A screen reader hears it. The viewer's status stays as it was | `aFileThatCannotBeShownIsNamed` |
| The answer comes late, and the row is gone meanwhile | The same sentence. The name is the one from the moment of the request | The same, second row |
| The window was closed, or closed and opened again | Nothing is said, here or in a notice | `aLateAnswerFromTheFileManagerIsNoNews`: "closed", "reopened" |
| The person asked again, or did something else with a file | Only the newest is news, so a late failure doesn't take the place of a newer result | The same: "repeated", "acted" |
| While the answer is out | Nothing waits for it: the other buttons stay on, and the service isn't `busy` | Both, and `aFileIsShownAndTheAnswerComesLater` in `restart_report` |
| The request is refused at once, or the service goes away | The answer still comes after the call has returned; or nobody hears it | `aFileIsShownAndTheAnswerComesLater` |

After the review: the sentence is the one from before batch 18 again (N1), and the step with a service that goes away waits until the system is at work (N4). If the code were wrong there, the program would most likely crash; no fault was run for it. N2, a line while a drive doesn't answer, and N3, a failure that waits behind another line, go to `B3-FOLLOWUPS`.

`RestartReport::showInFolder(path)` asks `PlatformIntegration::revealInFileManager()` and answers with `shown(id, opened)`. The viewer's controller isn't changed.

## The merge of `main` at `5bcb9bdf` (December 31, 2026)

Two places conflicted, and both sides stay in each:

| Place | Resolution |
| --- | --- |
| root `CMakeLists.txt`, the QML files of the app | `ui/RatingBadge.qml` (RATING-BADGE) and `ui/RestartReport.qml` |
| `src/app/command_registry.cpp` | The blocks of B2-SLIM-B and ABOUT-PAGE, in this order, before `quit` |

Compared afterwards: in `ui/`, the difference to `03fc03ad` is exactly what `main` changed there. In `src/`, `app/` and `tests/` it is that, plus what the handoffs of PR 126, 125 and 128 list by hand. The Help sheet keeps 40 lines, because "About Glancelot" isn't in it.

## Where this stands on January 1, 2027

- **Linux, with batch 18 and the new "Show in folder", at `4f3c94fc`: all 17 programs of a targeted run passed.** At `cfeda6a6`, before batch 18, all 39 of a longer one did.
- **Windows, for the first time, at `cfeda6a6`: 42 of 43 programs passed.** `recovery_process` failed: the run had no real screen. It is to run again on the machine's desktop. Batch 18 and "Show in folder" haven't been on Windows with this branch.
- The changes under "Fail-before evidence" and the pictures are queued at `4f3c94fc`. On Windows, the changes for PR 126 are still to run.
- **Next steps, in this order:** (1) `recovery_process` on the desktop of the Windows machine; (2) the changes under "Fail-before evidence"; (3) the pictures; (4) the full gate; (5) the lead's merge. This lands last, after PR 126, 125 and 128, because it switches recording on.

## After the first run with `main`

| Point | What changed | Test |
| --- | --- | --- |
| The window could open with its first entry out of sight | While it opens, the dialog gives the focus to the row that had it when the window last closed, and only then to its button. That counted as the person's move in the list, so the list scrolled to the row. In a small window the first entry was 51 of its 53 pixels out of sight, and with large, longer texts all of it was. Now only a focus after the dialog's first one counts | `itOpensAtItsBeginning` (new), `itFitsASmallWindowWithLargeText` |
| Is the list at its beginning? | The tests ask for the first entry by its index. A list's `originY` is only an estimate while its entries have different heights | The two above, and `everyRowOfALongListIsInReach` |
| A row that the test puts in the middle of the list | The test puts it there by index until it stays there | `nothingIsDrawnOutsideOfTheList` |
| A list of results that is open and gets more | Its text is announced with the title, because the title alone can be the same as before | `aLaterResultJoinsTheListBeforeIt` |

## After the review of the results

| Point | What changed | Test |
| --- | --- | --- |
| R1, the folder tree in a window of its own | The window remembers whether the tree had the keyboard when a dialog opens. Looking at it after the dialog has closed is too late, because Qt gives the focus to the main window's own item first | `theKeyboardGoesBackToATreeInItsOwnWindow` |
| A command from the command search keeps its target | Also with the folder tree in its own window: cut, copy, paste, rename and new folder | `aCommandFromTheCommandSearchKeepsItsTarget` |
| The same, the other way round | In the main window a command takes what that window shows, whatever there has the keyboard. The tree's window gets its commands back when it has the keyboard again | `theWindowWithTheKeysGivesTheTarget`: the grid, the divider, the photo |
| Note 1, a third result | It joins the list that waits. The same goes for a list that is open, and then its new title is announced | `aLaterResultJoinsTheListBeforeIt` |
| Note 2, the second list and a pane in its own window | Whether a dialog is open is looked at again in the next turn of the event loop | By reading only |
| Note 3, the sentence for something that couldn't be checked | "… because not all of it could be checked. If it's a folder, make sure you can open every folder in it, then try again." | `whatAnActionSays` |
| Note 4, the results of a deletion behind those of a paste | The test lets a batch end, as the service does, and no longer sets the state by hand | `resultsAreShownOneAfterTheOther` |
| Note 5, a question that comes back behind the results | It gets the keyboard after them | `theResultsInFrontKeepTheKeyboard` |
| The question before closing, with a move that waits | "The last move to the Recycle Bin hasn't started yet." It said that nothing was moved, also after an earlier move | `noDialogOpensOverAnother`, and the test beside it that closes the window during a rename |

## After the last review

| Point | What changed | Test |
| --- | --- | --- |
| Note 1, the sentence for a link | "… because its folder can't be read, or is reached through a link." | `whatIsSaidAfterTheWindowClosed` |
| Note 2, the sentence for something that couldn't be checked | Changed again since, see note 3 above | `whatAnActionSays` |
| Note 3, the folder tree in a window of its own | That window comes to the front again, and the item in it that had the keyboard gets it back. The Settings dialog has this now as well. It worked only when the main window had no focused item; see R1 above | `theKeyboardGoesBackToATreeInItsOwnWindow` |
| Note 4, the reasons | The two that the core has as constants are compared with those | `moveToTrashChecksWhatDeleteChecks` |
| The question before closing, with a paste that waits | "What you pasted last wasn't copied yet." It said that nothing was copied, also after an earlier paste | `noDialogOpensOverAnother` |
| The results of a paste and of a deletion | One list after the other, whichever comes second. If the window is closed meanwhile, the question names the one that nobody has read | `resultsAreShownOneAfterTheOther`, `whatStoppedByItselfIsShownBeforeTheWindowGoes` |

The last two are in `ui/TransferFlow.qml` and `ui/DeleteFlow.qml`, which belong to PR 128. They are here, with the lead's grant for these lines, so that the head of PR 128 stays as it was approved.

## After the review of the merge

| Point | What changed | Test |
| --- | --- | --- |
| `theNoticeFitsBesideAPanel`, the three rows with the folder tree | **The fault is in the test, by reading.** When the folder tree appears, it takes the keyboard in the next turn of the event loop. The test went on without waiting. `QTest::keyClick` runs the event loop between the press and the release of a key, so the tree took the focus while Space was down on "Show", and a button that loses the focus gives up its press. The window never opened. The information panel doesn't take the keyboard, so its rows passed. Checked in Qt's source. A run without the new line is queued to show it: its message names the item that has the focus | It waits until the tree has the keyboard. The check is unchanged |
| The window gets the keyboard whatever had it, and gives it back | By reading, it does get it, and the new test checks that. **On closing, the keyboard went to the photo or the grid, also when it came from the folder tree.** It goes back to the tree now. `focusBack()` in `ui/Main.qml` has the rule that the Settings dialog already followed, and both use it | `theKeyboardGoesBackToWhereItWas`: from the tree by the notice and by the command, and from the photo |
| Move to Trash | The kept-files window uses the same path as Delete. When a file stays where it is because of one of Delete's checks, the window says which | `moveToTrashChecksWhatDeleteChecks`, `aFolderGoesToTheTrashWhole`, `whatAnActionSays`, `whatIsSaidAfterTheWindowClosed` |
| "Show in folder" and PR 137 | Done with the merge of batch 18: see above | |

## Third round

| Point of the second review | What changed | Test |
| --- | --- | --- |
| B1. The test looked at the wrong row | It goes to the row first | `discardWaitsWithTheRestOfItsChange` |
| S1. The notice beside an open panel | Where the row is too narrow, the buttons go below the text, and a long button gets a line of its own. A text that is taller than the window can be scrolled, also with Up and Down on the buttons, while "Show" and close stay in sight | `theNoticeFitsBesideAPanel`, 540x360 with each panel, 100 % and 200 % text, large targets and longer texts |
| S2. Escape on "Show" | The focus goes to the close button when another notice follows | `escapeGoesOnToTheNextNotice`, both orders |
| S3. "Not done" after a folder (lead decision) | No number for what wasn't done when the change has a folder in it: "Some of it may not have been done." With files only, the number stays | `nothingLeftIsSaidOnce`, `aFolderThatWasDoneInPart`, `aFolderIsCountedWithWhatIsInIt` |
| The question before Discard | It says what is known about the files of the change: one, several, or not known | `discardPromisesNothingAboutAFileItForgets`, `theTemporaryNamesOfAChange` |
| N1. The full journal with an empty list | "There is room again now." | `aFullJournalOpensItOnce` |
| N2. A copy that couldn't be saved | It has the "alert" sign after closing too | `whatIsSaidAfterTheWindowClosed` |
| N3. The Help line | The test looks for it | `shortcuts_help` |
| N4. The file dialog's option | The right value | `savingACopy` |
| N5. "A file that needs a look" | "Something that needs a look" | `whatIsLeftIsSaidInANotice` |
| N7. Files that are back and can't be listed | The window has their number | `aFolderThatWasDoneInPart` |
| N9. Items without a known result | The short notice gives no numbers then, and never says that everything was done | `nothingLeftIsSaidOnce` |
| From the run on Linux | At a photo, Space presses "Show" too, not only the close button | `tabGoesThroughTheNotice`, and every test that presses "Show" with Space |

**Left:**

- **N6.** A double-click on the close button of another notice can also close this one behind it, and then it counts as seen. The list still has everything.
- **Both panels open at 540x360.** About 120 pixels are left for the notice. The buttons stay in sight, and the text is a narrow column that scrolls. The test opens one panel at a time; the pictures have both.
- **N8.** With several windows open each shows the notice, and closing it in one leaves it in the others.
- **The right number for a folder** needs more than a few lines where the recording begins: the count there also has to be enough for a move that turns out to go to another drive, where every file in the folder has a record of its own. A follow-up.

## Second round

| Point of the review | What changed | Test |
| --- | --- | --- |
| B1. "This won't come up by itself again" | "… won't come up by itself while its place can't be checked. It stays in this list." | `whatAnActionSays`, `whatIsSaidAfterTheWindowClosed` |
| Two findings that aren't described | The question before Discard counts the versions that no finished change replaced, and says of a file only what is known about it | `discardAsksFirst`, `discardPromisesNothingAboutAFileItForgets` |
| S1. The full journal | It is said in the past | `aFullJournalOpensItOnce` |
| S2. A failure after the window was closed | It names the file and what was asked for, has the "alert" sign, and stays until it is closed | `whatIsSaidAfterTheWindowClosed`, `itCanBeClosedWhileADriveHangs` |
| S3 and Q1 (lead decision of December 30) | **The window no longer opens by itself after a start.** When something is kept or unclear, a lasting notice says so, with the button "Show". It takes neither the focus nor a key. It counts as seen when the window was in sight or the person closed the notice. When nothing is left, a short notice says so once | `whatIsLeftIsSaidInANotice`, `closingTheNoticeCountsAsSeen`, `theCommandTakesTheNoticeAway`, `nothingLeftIsSaidOnce`, `tabGoesThroughTheNotice` |
| S4. How to find the window again | The window names the command, and the Help sheet lists it | `whatIsLeftIsSaidInANotice`, `shortcuts_help` |
| S5. The explanation in a small window | The list starts at the top, and scrolls to a row once the person moves | `itFitsASmallWindowWithLargeText` |
| S6. Missing evidence | The result at `e3b17a44` is below. The changes on purpose still wait for a machine | |
| N1. An open menu | A full journal, the only case that still opens the window, waits for it | `aFullJournalWaitsForAnOpenMenu` |
| N2. "Show in folder" fails | The sentence allows for a file that is gone | `aFileThatCannotBeShownIsNamed` |
| N4. Names with a dot | On Linux the sentence for an unfinished copy says that the file manager may hide it | read only |
| N5. No row can make room | The sentence no longer promises it | `aFullJournalOpensItOnce` |
| N7. Speech | What an action did is announced as well | `whatAnActionSays` |
| N8. Large targets, long texts | Both are part of the test | `itFitsASmallWindowWithLargeText` |
| N9. The file dialog | The test goes through the real one, with its name | `savingACopy` |
| From the reviews of PR 125 | Discard passes four values. "Another drive is in its place" has words of its own, in the row and in the answer | `theActionNamesTheRow`, `eachRowOffersWhatIsPossible`, `discardThatIsRefusedNamesThePlace` |

**Left:**

- **N3**, "Show in folder" asked the disk on the UI thread. Done with batch 18.
- **N6:** the service for ratings (C1B) needs the same line in `app/main.cpp` that looks again after a change. Whoever lands second adds it.
- **Many leftovers of one kind in one folder** are single rows. One group with a count would be better, for example after a drive error during ratings. Each row has its own state and actions, so this is more than a few lines, and needs a row in the queue.

## What changed

- **`ui/RestartReport.qml`**: one list with everything that is kept, files that may be about a loss first. The current row opens and has the buttons that are possible for it: Put back, Show in folder, Move to Trash, Save a copy, Don't show again, Discard. It is loaded only when it is needed.
- **After the start-up check a notice says what is left,** with a button that opens the window. The window opens by itself only once per session, when a change couldn't be recorded because the journal is full. Both wait until no other dialog, slideshow or text entry is in the way, and the window also for an open menu.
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
| The notice after a start: words, focus, keys, speech; closed or shown counts as seen; nothing left is said once | `whatIsLeftIsSaidInANotice`, `closingTheNoticeCountsAsSeen`, `theCommandTakesTheNoticeAway`, `nothingLeftIsSaidOnce`, `tabGoesThroughTheNotice` |
| Waits for another dialog; minimized means not seen | `itWaitsForAnotherDialog`, `aMinimizedWindowHasShownNothing` |
| A list that may lack something | `aListThatMayLackSomethingSaysSo` |
| An answer after the window was closed | `whatIsSaidAfterTheWindowClosed` |
| Order, counts of what isn't listed, no promise of undo or history | `filesComeFirst` |
| Full journal: once per session, not over an open menu | `aFullJournalOpensItOnce`, `aFullJournalWaitsForAnOpenMenu` |
| What each row offers and says | `eachRowOffersWhatIsPossible`, `discardIsNotOfferedWhileTheRecordIsNeeded`, `discardWaitsWithTheRestOfItsChange`, `aFileThatCannotBeShownIsNamed` |
| Actions: what they pass on, the focus after them, a double-click, every answer | `theActionNamesTheRow`, `theFocusGoesToTheRowThatFollows`, `aDoubleClickActsOnOneRow`, `keysWorkAfterADoubleClickOnARow`, `whatAnActionSays`, `anActionThatCannotStartSaysSo`, `savingACopy` |
| Discard: Cancel first, copies counted, second question, refusals | `discardAsksFirst`, `discardPromisesNothingAboutAFileItForgets`, `whatCannotBeReadNeedsASecondYes`, `theQuestionStaysWithItsRow`, `discardThatIsRefusedNamesThePlace` |
| 10,000 rows by keyboard | `everyRowOfALongListIsInReach` |
| Opens at its beginning, also when a row had the keyboard as it closed | `itOpensAtItsBeginning` |
| 540x360, 100 % and 200 % text, large targets and longer texts | `itFitsASmallWindowWithLargeText` |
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
7. **Announced means in sight:** the window is open and not minimized, or the person closed the notice. Otherwise the next start announces it again.
8. **The check waits for the first picture on screen;** without one, a timer looks every two seconds whether loading has ended.
9. **"Show in folder" is an action of the service,** with a signal of its own. Alternative: an answer through `finished`, as the plan said. But the window takes one such action at a time and turns the buttons off meanwhile, and a drive that hangs would block them.

10. **The icon goes by its opacity,** because the text beside it keeps its place then, and by its position in the list. Alternatives: the same in `ui/UiIcon.qml`, which would cost every icon of the app a look at the list around it, for a renderer that only tests use; or a `layer`, which would cost a texture per row.

11. **The notice is the one of COPY-DURABLE,** and only gets a second button. It goes away when the window opens by the command.
12. **When a change couldn't be finished but nothing is kept,** the short notice has the "warning" sign. Alternative: a lasting one, which would have nothing to show.
13. **A failure that comes after the window was closed stays until it is closed.** A success goes by itself.
14. **An open menu is noticed by the focus** in the layer of the popups, because the menus have no common place that could be asked.
15. **Discard isn't offered** when the number of kept versions isn't known, or while another row of the same change can only be decided later.
16. **The notice places its parts by hand,** because the buttons change their line. Alternative: two layouts, one of them hidden, with every button twice.
17. **At most 16 pages of a record are read for the question before Discard, and 64 for whether it has a folder.** What wasn't looked at counts as not known, so the texts promise less, never more.
18. **A refusal to move something to the trash is a reason beside the code "notTrashed".** Alternative: a code for each, which every place that knows "notTrashed" would have to learn.
19. **`focusBack()` is for windows that can open from anywhere.** The other dialogs keep `focusContent()`, because changing them isn't part of this packet.
20. **The list of results that comes second waits,** also when both end without Stop. Alternative: one list for both, which would have two kinds of sentences.

21. **A later result joins a list that nobody has closed yet,** and then there is no short notice about what went well, because the title of the list counts it. Alternative: a third list after the second.

22. **A late "couldn't open" gives way to whatever the person did since.** The sentence is this window's own, as before, and not one of the viewer's: it names the file, because the row may be gone by then, and it allows for a file that is gone.

## Grant check

`git diff --name-only ac400e00 cfeda6a6`. After it, `git diff --name-only 809d44b8 HEAD` has only files of this list: this handoff, `src/app/restart_report.{cpp,hpp}`, `tests/restart_report_tests.cpp`, `tests/restart_report_ui_tests.cpp`, the catalog and `ui/RestartReport.qml`.

```
CMakeLists.txt
app/main.cpp
cmake/OperationJournalTests.cmake
docs/contracts/OPERATION-JOURNAL.md
docs/decisions/2026-12-21-b2-slim.md
docs/handoff/B2-SLIM-B3-REPORT-HANDOFF.md
include/glancelot/viewer_controller.hpp
src/app/command_registry.cpp
src/app/mutation_journal.hpp
src/app/operation_journal_reconcile.cpp
src/app/restart_report.cpp
src/app/restart_report.hpp
src/app/viewer_controller.cpp
tests/b1_followup_opened_ui_tests.cpp
tests/operation_journal_service_tests.cpp
tests/operation_journal_tests.cpp
tests/operation_journal_ui_tests.cpp
tests/path_writes_tests.cpp
tests/restart_report_tests.cpp
tests/restart_report_ui_tests.cpp
tests/shortcuts_help_tests.cpp
translations/glancelot_en_XA.ts
ui/DeleteFlow.qml
ui/DetachedPaneHost.qml
ui/FolderTree.qml
ui/Main.qml
ui/RenameFlow.qml
ui/RestartReport.qml
ui/ShortcutCheatSheet.qml
ui/TransferFlow.qml
```

Granted for this step by the lead, and confirmed after the first review:

- `ui/Main.qml`: the `Loader` (queue row), the term in `modalOpen`, the line in `commandBlockedReason`.
- Second round: `ui/ShortcutCheatSheet.qml`, one line, and the dated line in `docs/decisions/2026-12-21-b2-slim.md`.
- Second round, confirmed on December 30: three lines in the `Loader`'s `Connections` in `ui/Main.qml`, which pass the notice on, and the second button of the notice in `ui/DeleteFlow.qml`.
- Third round: `tests/shortcuts_help_tests.cpp`, the number of lines in the Help sheet and a check for the new one. It follows from the line granted above.
- After the last review: the lines in `ui/TransferFlow.qml` and `ui/DeleteFlow.qml` named above, with `tests/operation_journal_ui_tests.cpp`.
- After the review of the results, with the lead's grant for the lines that a command needs to keep its target: one condition each in `ui/DetachedPaneHost.qml`, `ui/FolderTree.qml`, `ui/RenameFlow.qml` and `ui/TransferFlow.qml`, the lines in `ui/Main.qml`, and a test in `tests/b1_followup_opened_ui_tests.cpp`.
- After the review of the merge, confirmed by the lead: `focusBack()` in `ui/Main.qml`, its use here and in the line of the Settings dialog that had the same rule, and one row less in `tests/path_writes_tests.cpp`, for a line that is gone.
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
| Z3: A full journal opens the window without waiting | `aFullJournalWaitsForAnOpenMenu` |
| Z4: The notice counts as seen when it comes up | `whatIsLeftIsSaidInANotice` |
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
| Z13: An answer after closing isn't said | `itCanBeClosedWhileADriveHangs`, `whatIsSaidAfterTheWindowClosed` |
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
| Z30: The notice doesn't wait | `itWaitsForAnotherDialog`, `aMinimizedWindowHasShownNothing` |
| Z31: The question goes by the state of the row | `discardAsksFirst` |
| Z32, Z33: The question speaks of an unclear result as of any other | `discardPromisesNothingAboutAFileItForgets` |
| Z34, Z35: Discard while the rest can only be decided later; with an unknown number of versions | `discardWaitsWithTheRestOfItsChange`; `eachRowOffersWhatIsPossible` |
| Z36: The second question has the old row | `theQuestionStaysWithItsRow` |
| Z37: Closing the notice doesn't count | `closingTheNoticeCountsAsSeen` |
| Z38: The notice stays when the window opens | `theCommandTakesTheNoticeAway`, `whatIsLeftIsSaidInANotice` |
| Z39, Z49: The notice takes the focus; its button shows beside another text | `whatIsLeftIsSaidInANotice` |
| Z40: A lasting notice although nothing is left | `nothingLeftIsSaidOnce` |
| Z41: An answer after closing names neither the file nor the action | `itCanBeClosedWhileADriveHangs`, `whatIsSaidAfterTheWindowClosed` |
| Z42: The list starts at the first row | `itFitsASmallWindowWithLargeText` |
| Z43: What an action did isn't announced | `whatAnActionSays` |
| Z44: An open menu doesn't count | `aFullJournalWaitsForAnOpenMenu` |
| Z45: Opening doesn't look again | `aListThatMayLackSomethingSaysSo` |
| Z46, Z47: Tab passes over the notice's first button | `tabGoesThroughTheNotice` |
| Z48: No words for another drive | `eachRowOffersWhatIsPossible`, `discardThatIsRefusedNamesThePlace` |
| Z50: The file dialog has no name | `savingACopy` |
| Z51: What was put back and isn't listed isn't counted | `filesComeFirst` |
| Z52: A result that isn't known gets no sentence of its own | `discardPromisesNothingAboutAFileItForgets` |
| Z53, Z54: A record that wasn't looked through whole counts as looked through; a row of an earlier version has no names | `theTemporaryNamesOfAChange`, `aKeptCopyOfEarlierContent` |
| Z55, Z56: A folder isn't noticed; the texts don't use it | `aFolderIsCountedWithWhatIsInIt`; `nothingLeftIsSaidOnce`, `aFolderThatWasDoneInPart` |
| Z57: The focus stays on "Show" when it goes | `escapeGoesOnToTheNextNotice` |
| Z58, Z59: The buttons stay beside the text; the text can't be scrolled | `theNoticeFitsBesideAPanel` |
| Z60: The full journal is said the same way with an empty list | `aFullJournalOpensItOnce` |
| Z61: A failure to save counts as unconfirmed | `whatIsSaidAfterTheWindowClosed` |
| Z64: No words for the reason of a refusal | `whatAnActionSays`, `whatIsSaidAfterTheWindowClosed` |
| Z65, Z66: The trash is asked directly; the reason isn't passed on | `moveToTrashChecksWhatDeleteChecks` |
| Z67: The keyboard goes to the photo on closing | `theKeyboardGoesBackToWhereItWas` |
| Z68: The window of the folder tree isn't brought to the front | `theKeyboardGoesBackToATreeInItsOwnWindow` |
| Z69, Z70: The results of a deletion open over those of a paste; the other way round | `resultsAreShownOneAfterTheOther` |
| Z71: The window closes without a word about results that nobody has read | `resultsAreShownOneAfterTheOther` |
| Z72: The question says that nothing was moved yet | `noDialogOpensOverAnother` |
| Z73: Who had the keyboard is looked at after the dialog has closed | `theKeyboardGoesBackToATreeInItsOwnWindow` |
| Z74, Z75, Z76, Z77: One of the four changed conditions is the old one | `aCommandFromTheCommandSearchKeepsItsTarget`, Z76 in its row "paste", Z77 in its row "new-folder" |
| Z78, Z79: A later result takes the place of a list that waits; of one that is open | `aLaterResultJoinsTheListBeforeIt` |
| Z80: The results of a deletion don't wait when their batch ends | `resultsAreShownOneAfterTheOther` |
| Z81: The question behind the results takes the keyboard | `theResultsInFrontKeepTheKeyboard` |
| Z82, Z83: One of the two conditions for the main window is taken away | `theWindowWithTheKeysGivesTheTarget`, Z82 in its row "grid", Z83 in its row "divider" |
| Z84: The new title of an open list isn't announced | `aLaterResultJoinsTheListBeforeIt` |
| Z85: The focus while the window opens counts as a move. Seen to fail in `itFitsASmallWindowWithLargeText` at `777e6343`, two rows | `itOpensAtItsBeginning` |
| Z86: Only the title of an open list is announced, without its text | `aLaterResultJoinsTheListBeforeIt` |
| Z87, Z88, Z89: An answer counts although a newer request is there; after the window was closed; after something else was done | `aLateAnswerFromTheFileManagerIsNoNews`: "repeated", "closed", "acted" |
| Z90: The window doesn't say that the file couldn't be shown | `aFileThatCannotBeShownIsNamed` |
| Z91: The service answers yes in any case | `aFileIsShownAndTheAnswerComesLater` |
| Z92: The window asks the viewer, as before the merge | `aFileThatCannotBeShownIsNamed` |
| Z62, Z63: No number of files that are back; numbers although a result isn't known | `aFolderThatWasDoneInPart`; `nothingLeftIsSaidOnce` |

## Test output

**Linux at `4f3c94fc`,** the last commit with code: batch 18 is merged in, and "Show in folder" is the new one. All 17 programs passed, without a compiler warning:

```text
recovery_process 26.29 s, dialog_frame_ui 30.91 s, lasting_notice_ui 51.84 s, translation_coverage_ui 21.08 s, literal_text_ui 7.58 s,
restart_report 35.52 s, command_routing 7.11 s, recovery_startup 0.25 s, handed_paths 0.02 s, platform_integration 0.74 s,
restart_report_ui 9.58 s, diagnostics_folder_ui 14.38 s, operation_journal_ui 34.40 s, open_in_file_manager_ui 1.33 s,
animation_visibility_ui 5.56 s, step_without_listing 68.62 s
100% tests passed, 0 tests failed out of 16
input_ui 71.44 s
100% tests passed, 0 tests failed out of 1    (the test that measures time, alone)
```

**Windows at `cfeda6a6`,** before batch 18, the first run there. 42 of 43 programs passed:

```text
recovery_startup 1.49 s, recovery_process failed after 8.94 s
50% tests passed, 1 tests failed out of 2
file_operations 0.90 s, file_operation_service 2.07 s, mutation 0.86 s, copy_move 3.00 s, copy_safety 1.41 s, operation_journal 46.85 s,
operation_journal_service 82.34 s, restart_report 63.29 s, asset_group 19.48 s, distinct_names 5.48 s, handed_paths 2.33 s,
long_paths 35.30 s, long_paths_journal 12.39 s, path_writes 1.03 s, meta_roles 31.33 s
100% tests passed, 0 tests failed out of 15
folder_grid 364.06 s, input_ui 135.55 s, shortcuts_help 5.82 s, operation_journal_ui 60.24 s, restart_report_ui 13.16 s,
translation_coverage_ui 35.47 s, command_routing 17.78 s, command_handlers_ui 93.06 s, lasting_notice_ui 56.07 s, asset_group_ui 246.55 s,
b1_followup_ui 66.79 s, b1_followup_targets_ui 110.98 s, b1_followup_opened_ui 206.58 s, b1_followup_opened_grid_1_ui 89.46 s,
b1_followup_opened_grid_2_ui 90.64 s, b1_followup_opened_preview_1_ui 90.62 s, b1_followup_opened_preview_2_ui 90.79 s, export_ui 67.70 s,
stack_confirm_ui 220.87 s, long_paths_ui 10.35 s, literal_text_ui 17.85 s, failed_open_ui 222.42 s, command_list_ui 71.87 s,
rating_badge_ui 29.82 s, dialog_frame_ui 39.73 s, about_page_ui 33.16 s
100% tests passed, 0 tests failed out of 26
```

| Program | Cause | To do differently |
| --- | --- | --- |
| `recovery_process` | The app started and ended by itself, but its window never came on a screen: "No actual software device evidence", with no frame drawn and "WinDisc" as the only screen. The run was started over SSH, where there is no desktop. Found by the lead; a run on the desktop has to confirm it | Start a test that needs a window on a screen from the machine's desktop session |

Skipped on Windows, besides what a program leaves to another one: the real Recycle Bin, a move over an existing file on another volume, three rows that need the right to make links, the pictures for reviews, one measuring run, and what Windows does in another way or has no call for.

**Linux at `cfeda6a6`,** before the merge of batch 18. All 39 programs passed:

```text
command_list_ui 40.41 s, b1_followup_targets_ui 41.11 s, b1_followup_opened_ui 85.91 s, operation_journal_service 53.23 s,
command_handlers_ui 35.93 s, dialog_frame_ui 31.45 s, asset_group_ui 89.66 s, export_ui 24.63 s, b1_followup_ui 31.30 s,
recovery_process 26.36 s, rating_badge_ui 18.02 s, about_page_ui 22.53 s, restart_report 36.10 s, translation_coverage_ui 21.46 s,
asset_group 12.22 s, lasting_notice_ui 51.91 s, operation_journal 21.05 s, operation_journal_ui 34.37 s, literal_text_ui 7.68 s,
shortcuts_help 2.51 s, command_routing 7.02 s, copy_move 1.15 s, recovery_startup 0.23 s, copy_safety 0.23 s, path_writes 0.07 s,
file_operation_service 0.97 s, long_paths 0.02 s, mutation 0.06 s, distinct_names 0.01 s, handed_paths 0.02 s, file_operations 0.01 s,
long_paths_journal 0.01 s, restart_report_ui 8.92 s, pathbar_ui 5.94 s, monitor_customization_ui 21.56 s, info_pane_ui 15.83 s,
tab_file_name_ui 41.23 s
100% tests passed, 0 tests failed out of 37
input_ui 72.02 s, meta_roles 16.91 s
100% tests passed, 0 tests failed out of 2    (the tests that measure time, alone)
```

On purpose at the same head, `theNoticeFitsBesideAPanel` without its wait for the folder tree: its three rows with the folder tree fail, the other 125 tests pass. The message names the folder tree as what had the keyboard, and the window as closed. So the cause under "After the review of the merge" is seen now, not only read.

Before that, a run at `b60f529f`, the first one with `main` merged in. 34 of 35 programs passed:

```text
command_list_ui 41.29 s, b1_followup_targets_ui 41.65 s, b1_followup_opened_ui 79.61 s, operation_journal_service 52.92 s,
command_handlers_ui 35.81 s, dialog_frame_ui 33.43 s, asset_group_ui 92.71 s, b1_followup_ui 33.46 s, export_ui 26.53 s,
recovery_process 26.97 s, translation_coverage_ui 21.89 s, restart_report 35.98 s, operation_journal_ui 35.10 s,
asset_group 11.92 s, literal_text_ui 8.06 s, command_routing 7.54 s, operation_journal 21.09 s, shortcuts_help 2.72 s,
copy_move 1.15 s, file_operation_service 0.97 s, recovery_startup 0.24 s, copy_safety 0.23 s, path_writes 0.08 s, mutation 0.06 s,
distinct_names 0.01 s, file_operations 0.01 s, handed_paths 0.02 s, long_paths 0.02 s, long_paths_journal 0.01 s,
lasting_notice_ui 51.88 s, rating_badge_ui 20.37 s, about_page_ui 22.14 s, restart_report_ui failed after 40.50 s
97% tests passed, 1 tests failed out of 33
input_ui 73.62 s, meta_roles 16.62 s
100% tests passed, 0 tests failed out of 2    (the tests that measure time, alone)
```

`restart_report_ui` failed in three rows:

| Rows | Cause | To do differently |
| --- | --- | --- |
| `itFitsASmallWindowWithLargeText`, "100 %" and "200 %, large targets and longer texts" | A fault of the product, traced with a run that prints who moves the list (at `777e6343`, where the same two rows failed): the focus that the dialog gives while it opens counted as the person's move. Whether it happens depends on what had the focus when the window last closed. Fixed here. An earlier repair, going to the beginning by index, was right, but wasn't the cause | Open a dialog twice in its test, the second time after the focus was somewhere else. A focus while a dialog opens isn't the person's |
| `nothingIsDrawnOutsideOfTheList`, "file, below the list" | The test. It didn't fail in the second run, so the cause is read from that run's numbers, not seen: the row was put in the middle before the layout had given the list and the open row above their heights, and it can end one pixel below the list. Fixed in the test | Put a row in place by index, and wait until it stays there |

Before that, a run at `03fc03ad`, before the merge of `main`. 28 of 30 programs passed:

```text
restart_report 35.2 s, operation_journal 21.2 s, operation_journal_service 53.9 s, asset_group_ui 86.2 s, lasting_notice_ui 51.9 s,
recovery_process 26.5 s, folder_grid 204.0 s, input_ui 70.2 s, meta_roles 16.6 s, b1_followup_opened_ui 72.7 s,
b1_followup_targets_ui 39.6 s, command_list_ui 40.0 s, command_handlers_ui 33.7 s, dialog_frame_ui 31.4 s, b1_followup_ui 31.4 s, export_ui 23.5 s
93% tests passed, 2 tests failed out of 27
100% tests passed, 0 tests failed out of 3    (the tests that measure time, alone)
```

The two others failed in six rows. They had not been on the list of causes:

| Program | Cause | To do differently |
| --- | --- | --- |
| `operation_journal_ui`, one row of `whatStoppedByItselfIsShownBeforeTheWindowGoes` | The step opens two result dialogs, and the test closed one. The notice waits for both. Fixed in the test, in PR 128 | A test that expects a notice closes every dialog that the same step opens |
| `restart_report_ui`, two rows of `itFitsASmallWindowWithLargeText` | A fault of the product: the list went to its beginning by `originY`, which is only an estimate while the first entry is out of sight. Changed to `positionViewAtBeginning()`, which wasn't the whole cause: see above | Go to a place in a `ListView` by index, not by `originY` |
| `restart_report_ui`, three rows of `theNoticeFitsBesideAPanel` | The test pressed a key while the folder tree was still to take the focus. Fixed in the test | After showing a panel that takes the keyboard, wait until it has it. `QTest::keyClick` runs the event loop between press and release |

The results for PR 126, 125 and 128 stand here as well, because their heads stay as they were approved.

The second round ran at `26d86531`, with the whole stack: 26 of 30 programs passed. The four others, and why:

| Program | Cause | To do differently |
| --- | --- | --- |
| `restart_report` | `anotherDriveIsInItsPlace` expected the wrong answer in one row. Fixed in PR 125 | Compare a new expectation with the contract, not with a neighbouring row |
| `shortcuts_help` | The Help sheet has one line more | Look for tests that count when a line is added to a list |
| `lasting_notice_ui` | The test set the focus before the view had taken it. Fixed in PR 126 | After a view command, let pending calls run before setting the focus |
| `restart_report_ui` | It ran out of its 300 s. At a photo, Space didn't press the notice's buttons, because a shortcut took it: a fault of the product, fixed here and in PR 126. Also B1 of the second review, and the same focus problem in `tabGoesThroughTheNotice` | Test a button with the keyboard in each view that it can appear in |

The rows after `itFitsASmallWindowWithLargeText` at 100 % weren't reached. The head of the first round, `e3b17a44`, passed 30 of 30 programs. The times below are from an earlier one (Ubuntu 24.04, GCC, Release, off screen), `211414ac`:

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

- **Z76 and Z77 may stay green:** they depend on how fast the window system makes another window the active one. The two conditions then stand on reading.
- **Note 2** of the review of the results has no test.
- **A button in the frame of a pane's own window** counts as that pane, also if the window gets its focused item late. In Qt 6.8.3 that order doesn't occur, so no test reaches this line in `ui/Main.qml`.

- **The real trash** was not part of any run. `moveToTrashChecksWhatDeleteChecks` skips "a path in it is too long" on Linux and "its folder is reached through a link" on Windows, and each passed on the other system.
- **On Windows:** batch 18 and "Show in folder" together with this branch; `recovery_process` on a desktop, which shows whether the app starts with recording switched on; and the changes for PR 126 that only Windows can show. And by hand in a test profile: end the program in the middle of a move, start it again, and look at the window.
- **Speed on a normal PC:** the first check under 2 seconds for one move of 20,000 files and for 500 unclear operations, and how smoothly 10,000 rows scroll on a screen. On the Linux test machine, off screen, the window opens with 10,000 rows in 0.19 s, and 30 rows down with the arrow key take 0.3 s.
- **The catalog was written by hand** in the style of the others. `lupdate` should find nothing new in the contexts "RestartReport", "Main" and "Journal".
- **The design review needs new pictures.** A patch takes them: the notice, the window while it checks, with nothing kept, an unusable folder, a full journal, a damaged record and the lines for what isn't listed, and the questions before Discard, each dark, light, in high contrast, and with longer texts and large targets, at 1280 x 800 and at 540 x 360 with 200 % text; and the pictures that the review of PR 128 asks for. Longer texts stand in for en_XA. The third round adds the notice alone, with the information and with the folder tree, in the Both view, and the two new questions. The notice above a running transfer is in the pictures for PR 126. Those from the Linux run at `211414ac` are all looked at: the report at 1280 x 800 and at 540 x 360 with 100 % and 200 % text, each also with the next row open, and the question before Discard with one copy and with four.
  - *Fixed, not seen yet:* the icons outside of the list, the wording for a single copy, and everything of the second and third round.
  - *Polish:* with 200 % text, the lines of a sentence in a row stand further apart than those of its title. The line height of 1.4 is the one that the other dialogs use.
  - *Good:* the title and Close stay in view in the smallest window, the opened row shows its actions, the row that is open has the focus ring, and the focus of Discard is on Cancel.
  - A real screen reader wasn't used.
- **The program under test writes to its settings folder now** once it changes a file. The tests that start it have a folder of their own; `acceptance_tests` and the window slot tests, which were still to check, don't start it.

**UI skills:** `application-interface-design` was read before the QML work of the second round, and applies to the third.

## Open questions for the lead

None.
