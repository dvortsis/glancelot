# KEPT-FILES-CLEAR handoff: many earlier versions of sidecars go to the trash together

After an error of a drive, C1B keeps the earlier version of each changed XMP sidecar beside it. The window for kept files now has one button for a folder, "Move all to Recycle Bin" (Linux: "Move all to Trash").

| | |
| --- | --- |
| Branch | `claude/kept-files-clear`, PR 154, stacked on `claude/c1b` (PR 131) |
| Exact base | `a975192021264ee4a99c8c4a6308ca20db447ac2`, the tip of PR 131 |
| To see only this part | `git diff a9751920 HEAD`; the sweep alone: `git show c5882c19` |
| State | **Nothing is compiled or run yet.** Three Linux runs at `1f6a04d4` are queued: the normal one, the faults, the pictures |

## What a person sees

- A heading "Earlier photo details". Below it one entry for each folder, "212 earlier versions in “New Year trip”" with the folder's path, and then its files. Files that need a look still come first.
- From two files on, the folder's entry has the button. It can be reached with the arrow keys and Tab, or with one click wherever it is in sight.
- One question with the number and the folder. The focus is on Cancel. What comes into the list while the question is open isn't moved.
- After 0.4 seconds: "Moving to the Trash: 97 of 212", a bar and Cancel. The window stays usable and can be closed. It goes on without it, and a window that is opened again shows it.
- The result: "Moved to the Trash: 207. Not moved: 5. The list says why." The folder's entry says each reason once with the number of files, and each file says its own. If the window is closed, the result comes as a notice.
- After an error of the drive in this run of the program, the button is off, and the entry says to check the drive and start Glancelot again.

## What goes together

Each file is looked at when its turn comes, right before its move. It goes only if all of this holds:

| Check | Otherwise it stays as |
| --- | --- |
| It is still listed, at the same path and in the same state, and its record can be read | `changed`, or the journal's own code |
| The record says: an XMP sidecar, replaced, with a clear result, and the journal has a copy of the earlier version | `changed` |
| The drive reported no error for the folder in this run | `stays`, `driveError` |
| The current sidecar is an ordinary file, can be read to its end, ends with a tag and has no zero bytes | `stays`, `noSidecar` |
| The earlier version is byte for byte what the journal recorded | `stays`, `otherContent` |
| The trash takes it, through the same path as the single button | `notTrashed`, with the reasons that the single button has |

Everything else in the window has no `folder` in its row, so the window never offers it, and the service refuses it if it is asked for it anyway.

## What changed

- **`src/app/restart_report.{hpp,cpp}`**: rows have `folder` and `driveError`. New: `moveAllToTrash(marks)`, `stopMoving()`, `movingTotal`, `movingDone`, `movingStops`, `movingChanged()`. The single action and the new one share `trashOne()`.
- **`ui/RestartReport.qml`**: the folder's entry, the button, the question, the progress and the texts.
- **The sweep needs the journal**, in a commit of its own (`c5882c19`): `src/app/mutation_journal.{hpp,cpp}`, and a comment in `copy_move_service.cpp`.
- `cmake/KeptFilesClearTests.cmake` with one include line in `CMakeLists.txt`, and the catalog.
- `operation_journal.*` is unchanged.

### For the reviewer: two existing tests changed

- `aFullJournalKeepsThePartialsItNames` in `operation_journal_service_tests`: its promise, that a partial that a record names is never removed, is unchanged. At its end, one expectation is new: with a journal that can't be used, and with none installed, nothing goes. Then, with the journal back, the unnamed file goes and the named one stays.
- Two tests of `copy_move_tests` ran the sweep without a journal. They install a stand-in now, `EmptyJournal`, which names nothing. Their expectations are the same.

## Decisions taken

| Decision | Why, and what else was possible |
| --- | --- |
| "Readable" means: read to its end, ends with a tag, no zero bytes | XMP is read by the decoder process only. Asking it for each file would be slow and would need C1B's service in this window |
| The earlier version must equal the recorded content (lead's answer) | The state "occupied" alone doesn't say which version it is |
| With an error of the drive, the button is off and says why (lead's answer) | Better than to find out after the question |
| The record of a change is read once for all its files, not once for each file | With 500 files in one change the whole record would be read 500 times. What can change meanwhile is checked for each file: the record's item, both files, the recorded copy and the folder. `whatChangesMeanwhileStays` covers it |
| A file is named by its mark, and the question keeps the marks that it counted | What is moved is exactly what was counted |
| Cancel ends after the file that it is at | A move into the trash can't be taken back in the middle |
| Cancel and closing the app are two things. Closing waits about one second, as before | A drive that hangs doesn't hold the app |
| A folder with one file has an entry, but no button | The file's own button does the same |
| The journal still asks the trash for one file at a time | Each file leaves the journal by itself, so after a crash the list is right |

Limits: the window lists at most 10,000 files and says how many more there are. "Move all" takes the listed ones. A file that disappears during the run counts as "not moved", and isn't in the list any more.

## Failure and cancellation cases

| Case | Test |
| --- | --- |
| A file, its sidecar or its recorded copy is changed, cut off, empty, zeros, a folder, a link or gone | `whatIsNotCertainStays` |
| The same, while the file before it goes; an error of the drive in the middle | `whatChangesMeanwhileStays` |
| The trash refuses | `whatIsNotCertainStays`, row "refused" |
| A photo, another kind of change, an unclear result | `whatIsNoEarlierSidecarNeverGoesTogether` |
| Cancel in the middle | `cancelStopsAfterTheFileItIsAt`, `progressAndCancel` |
| A trash that hangs, and the app is closed | `closingDoesNotWaitForADriveThatHangs` |
| The program ends right after a file went | `theProgramEndsInTheMiddle` |
| The window is closed or opened again during the run | `itGoesOnWithoutTheWindow` |
| 500 files in one change, and 250 changes | `manyOfThem`, which prints the times |
| 540 x 360, text at 200 %, longer texts, large targets | `itFitsASmallWindowWithLargeText` |

## Grant check

`git diff --name-only a9751920..HEAD`: `CMakeLists.txt` (the include line), `cmake/KeptFilesClearTests.cmake`, `src/app/copy_move_service.cpp` (a comment at the sweep's call), `src/app/mutation_journal.{cpp,hpp}`, `src/app/restart_report.{cpp,hpp}`, `tests/copy_move_tests.cpp`, `tests/kept_files_clear_tests.cpp`, `tests/kept_files_clear_ui_tests.cpp`, `tests/operation_journal_service_tests.cpp`, `translations/glancelot_en_XA.ts`, `ui/RestartReport.qml` and this file. All are granted.

## Fail-before evidence

**Not run yet.** One patch is queued with 33 faults, each behind its own name: 18 in the service and the sweep (K01 to K18), 15 in the window (U01 to U15). Each `mut_` entry has to fail, and the three `ok_` entries, the same tests without a fault, have to pass.

| Fault | Test that should fail |
| --- | --- |
| K01, K02: the sweep without the journal | `aFullJournalKeepsThePartialsItNames` |
| K03: no check for an error of the drive | `whatChangesMeanwhileStays`, `nothingGoesAfterAnErrorOfTheDrive` |
| K04, K05: no check of the sidecar's content, or whether it can be read | `whatIsNotCertainStays`; K04 also `whatChangesMeanwhileStays` |
| K06: no comparison with the recorded content | `whatIsNotCertainStays`, `whatChangesMeanwhileStays` |
| K07, K11, K12, K13: the kind, the result, the kind of change or the name isn't checked | `whatIsNoEarlierSidecarNeverGoesTogether` |
| K08: the row isn't compared; K18: the code isn't passed on | `whatIsNotCertainStays` |
| K09, K15, K16: Cancel, the count, the end of the count | `cancelStopsAfterTheFileItIsAt` |
| K10: the list isn't looked at again | `aFolderGoesTogether` |
| K14: closing doesn't stop it | `closingDoesNotWaitForADriveThatHangs` |
| K17: `driveError` isn't said | `nothingGoesAfterAnErrorOfTheDrive` |
| U01, U14: the button or the reason after an error of the drive | `aFolderWithAnErrorOfItsDriveIsOff` |
| U02, U06, U10: what the question counted, its first focus, the focus while the list changes | `theQuestionNamesWhatItIsAbout` |
| U03: the reasons | `whatStayedSaysWhy` |
| U04: the focus when Cancel goes | `theKeyboardStaysInTheWindow` |
| U05, U09, U13: the focus after Cancel, the end of the progress, the button during it | `progressAndCancel` |
| U07, U11, U12: the order of Tab, the button for one file, the click | `theButtonIsReachedWithTheKeyboard`, `eachFolderHasItsButton`, `oneClickIsEnough` |
| U08: the notice | `itGoesOnWithoutTheWindow` |
| U15: a button wider than a small window | `itFitsASmallWindowWithLargeText` |

## Test output

None yet.

## Unverified

- Everything above, until the runs are through. Windows too: a plan with a normal run, the two window programs and nine faults is ready for the Windows machine.
- The real Recycle Bin and the real trash with this button: all tests use a stand-in. It is the path of the single button.
- A real drive that reports errors, and a real screen reader.
- Right to left has no test for the new entry. The bar is mirrored in code.

## Skills

Read for the window: application-interface-design, layout-spacing, responsive-layout, motion-ui, typography-ui.

## Open questions for the lead

None that block. The queue row is the lead's.
