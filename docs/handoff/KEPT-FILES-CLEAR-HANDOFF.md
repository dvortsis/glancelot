# KEPT-FILES-CLEAR handoff: many earlier versions of sidecars go to the trash together

After an error of a drive, C1B keeps the earlier version of each changed XMP sidecar beside it. The window for kept files now has one button for a folder, "Move all to Recycle Bin" (Linux: "Move all to Trash").

| | |
| --- | --- |
| Branch | `claude/kept-files-clear`, PR 154, stacked on `claude/c1b` (PR 131) |
| Exact base | `a975192021264ee4a99c8c4a6308ca20db447ac2`, the tip of PR 131 |
| To see only this part | `git diff a9751920 HEAD` |
| Reviewed before | `KEPT-FILES-CLEAR-REVIEW.md` on `claude/review-kept-files-clear`, CHANGES REQUIRED, at `a7f279a5`: see "After the review". `KEPT-FILES-CLEAR-REVIEW-R2.md` on `claude/review-kept-files-clear-r2`: APPROVED at `f0385fc7` by reading, with points to put in, and its confirmation at `db77cc32`. Then `lead/integrate-20` at `0fe98563` was merged in. New since then: `git diff 0fe98563 HEAD`, see "After the first run". `KEPT-FILES-CLEAR-REVIEW-B20.md` on `claude/review-kept-b20`: APPROVED at `301be072` by reading. New since then: `git diff 301be072 888d20a7`, see "After the third review", and `git diff 888d20a7 HEAD`, see "After the first run on Windows". `KEPT-FILES-CLEAR-REVIEW-SPEED.md` on `claude/review-kept-speed`: CHANGES REQUIRED at `2215da8c`, one condition, which is in since `e1937f97`. The same reviewer confirms `git diff 2215da8c e1937f97`. `KEPT-FILES-CLEAR-REVIEW-SIGHT.md` on `claude/review-kept-sight`: APPROVED at `0cb74c7a` by reading |
| State | In batch 20 with its tip `0cb74c7a`. The normal runs are green, see "Test output". Of the faults, only U25 and U26 have run, and the pictures haven't |

## What a person sees

- A heading "Earlier photo details". Below it one entry for each folder, "212 earlier versions in “New Year trip”" with the folder's path, and then its files. Files that need a look still come first.
- From two files on, the folder's entry has the button. It can be reached with the arrow keys and Tab, or with one click wherever it is in sight.
- One question with the number and the folder. The focus is on Cancel. What comes into the list while the question is open isn't moved.
- After 0.4 seconds: "Moving to the Trash: 97 of 212", a bar and Cancel. With large text in a small window the line is "97 of 212". The window stays usable and can be closed. It goes on without it, and a window that is opened again shows it.
- The result: "Moved to the Trash: 207. Not moved: 5. The list says why." The folder's entry says each reason once with the number of files, and each file says its own. If the window is closed, the result comes as a notice.
- After an error of the drive in this run of the program, the button is off, and the entry says to check the drive and start Glancelot again.

## After the review

| Finding | Answer |
| --- | --- |
| B1: three tests of the sweep need an installed journal | `aTransferDoesNotWaitForTheSweep`, `aLeftoverIsLookedAtAgainBeforeItGoes` and `aRunningCopyOfAnotherWindowIsNoLeftover` call `rig.install()`. Their expectations are the same. In the third one the other window still has no journal, so only its lock keeps the copy; fault K19 takes that check away and has to turn the test red. All other tests that run, wait for or call the sweep were read: see below |
| 1: an error of the drive is known to one process | Under "Limits" |
| 2: "The list says why" isn't always true | A file that has no row any more is counted by itself: "No longer in the list: 2." The sentence doesn't say that it is gone for good: its drive may be away. `whatIsGoneIsCountedByItself` |
| 3: one busy moment stops a whole change | When the record of a change is in use, its files get a second turn after all the others, half a second later. A file that another program has open doesn't. Cancel and closing don't wait for that. `whatIsInUseGetsASecondTurn` |
| 4: the time for many files in one change | To be measured with PR 148 joined (lead). `manyOfThem` prints it |
| 5 and 6: how much "can be read" says, and the names in the trash | Stay as they are (lead) |
| 7: after a power cut | Under "Limits" |
| 8: a drive without a trash, and Cancel for a screen reader | When the trash refuses the first three files and the last one of a folder without a reason, and none went, the rest isn't tried, and the list says so once: `withoutATrashItEndsSoon`. "Stopping after this file…" is announced: `progressAndCancel` |

### After the second review

| Point | Answer |
| --- | --- |
| 1: files whose record is in use were counted as no longer in the list | Nothing counts as gone while the service says "partly". `whatIsGoneIsCountedByItself`, row "not-known-now"; the row "later" of `whatIsInUseGetsASecondTurn` shows that the real service says "partly" then and has no rows for them |
| 2: three locked files looked like a missing trash, and the same three kept the others from their turn | The last file of the folder is tried before the rest is left. The text says what is known and what helps: "The Recycle Bin didn't take the first files, so the others weren't tried. The drive may not have one. Try again, or move a file by itself." |
| 3: "the others" without others | Only if at least one file wasn't tried. Otherwise "The Recycle Bin didn't take it. Try again, or move it by itself.", and if nothing was moved also "The drive may not have one." `withoutATrashItEndsSoon`, the rows with three and four files |
| 4: "a file in use" | The comment and this file say that it is about the record |
| 5: two gaps in the tests | `theWaitForTheSecondTurnCanBeEnded` with a wait longer than the test allows; the row "a file changes meanwhile" of `whatIsInUseGetsASecondTurn` |
| 6: one fault with two tests | K19 and K23 now, one test each |
| 7: the announcement after Cancel | It comes from the progress bar, which a screen reader can see at that moment |

### After the first run

| What failed | Cause | Now |
| --- | --- | --- |
| The compiler, at `8d127dc3` | `Again::only` became a set here, and one call still passed a number | Fixed by the lead in `0fe98563` |
| `itFitsASmallWindowWithLargeText(double-large-longer)`: the list was lower than one row | The program. The line above the bar wrapped and took the list's room | Where a small window has large text, the line is "120 of 300" or "Stopping…". The bar's name says the whole sentence. The test also checks the moment after Cancel, and names the heights when it fails |
| `filesAreMovedThroughTheWindow`: no question came up | Both. The list is read again right after the window opens, and was rebuilt even when nothing in it had changed, so a press that was on its way was lost. The test pressed without waiting for that | The same list keeps its items, its focus and the press: `aPressOutlivesTheSameList`, with a key and with the mouse. The test waits for the window's first focus and for the service |
| The warning "Cannot set activeFocusOnTab to false" | The program. Qt ignores the change while the item has the focus, and it stayed a Tab stop later | What has the focus is a Tab stop until it loses it. `theButtonIsReachedWithTheKeyboard` counts the stops |

The cause of the missing question is read from the code. No run has shown it by itself yet; fault U19 does.

Lessons: when a type changes, look for each place that builds it, also from a `{…}` argument. Before a test presses something in a window that reads its content again when it opens, wait until that is done.

### After the third review

| Point | Answer |
| --- | --- |
| 1: the rows come back with `seen` right after the window opened on something new, and the list was built again | `seen` counts only for a record whose place is away, where it takes an action off. `aPressOutlivesTheSameList` has two more rows, and `aSeenRecordChangesItsActions` is new |
| 2: "The drive may not have one." beside files that were moved | Only when none was moved. `whatStayedSaysWhy` has both. The text for files that weren't tried keeps it, because that one comes only when none was moved |
| 3: `itFitsASmallWindowWithLargeText` of `restart_report_ui` sent the same list, which isn't built again now | The second row has another state then |
| 4: the time for very long lists | The rows are compared field by field, up to the first difference, without building texts. `aVeryLongListIsReadAgain` logs the time with 10,000 rows, for the same list and for one whose last row is another |

**The other tests with the sweep.** `operation_journal_service_tests`: the others that expect something to go, or to stay because of a record, install a journal already, also in their child processes. `almostADay`, `aLeftoverIsADayOld`, `aNameThatEndsInADotIsLeftAlone`, two tests of `operation_journal_tests` and two places in `copy_move_tests` call `removeStaleTemporaries()` themselves, which is unchanged. `long_paths_journal_tests` only waits for the sweep and has no leftovers. No other test program runs it with leftovers.

### After the first run on Windows

`0fe98563`, `kept_files_clear`: 41 of 42 passed. `manyOfThem(one change)` failed: 500 files of one change weren't done after 120 seconds. On Linux the same row took 27.2 seconds. 250 changes of one file each took 2.7 seconds on Windows and 1.8 on Linux.

- **Cause:** for each file, `trashBackup` read the whole record again and listed all kept copies in the journal's folder. So the work grew with the square of the number of files in one change. What is written was always one short entry for each file.
- **Now:** what was read stays for the next file (`KnownRecord`, in the journal's private header). It is used only when the record, looked at with the operation's lock held, is the same file with the same size, time and last line, and when the kept copy of this file is as it was listed. Otherwise everything is read again. The entries of the file itself are read from the disk each time, with their checksums. The checks of the file and its sidecar are the same as before.
- It belongs to one round of one "Move all", on that worker's thread. The round's end, Cancel, an error of the record or its lock, and an entry that can't be written end it. A file that the trash refuses doesn't (lead's answer).
- The single button, **Put back** and everything else read all of the record as before. The record's format, the locks, the order of the steps and the public header are unchanged. `withRoom()`, `setState()` and `reconcile()` are not touched.
- `theWorkGrowsWithTheFiles` counts the bytes that the process reads and writes, as the system counts them, and the copies that are listed: twice as many files may take 2.1 times as much. It logs the times.
- `aRecordThatIsAnotherIsReadAgain` changes one thing between two files in each row.

After the review at `2215da8c`: the size is compared twice, by the path and on the open file, and the contract names the listing of the kept copies and the limit under "Decisions taken".

Only the reading and writing grow in step with the number of files. In memory, the list of a record's items is still copied for each file, and put in order again after each entry. For 1,000 files that is nothing. For the 10,000 that the window can list it may add seconds, on the worker's thread. It stays so: the scanner would have to change for it.

Lesson: a test with many items counts the work for two sizes. A time limit only shows that it is too slow on one machine.

**At `0c6b0473` on Windows**, 500 files of one change take 13.3 seconds and 1,000 take 26.2, so the time grows in step with the files, about 26 ms for each. On Linux, 500 take 3.8 seconds (27.2 before). The aim of 5 seconds on Windows is missed, and the lead accepted that for 1.0. A file that the trash refuses takes about 4.4 ms, all checks included. So about 22 of the 26 ms come only with a file that really goes: its move, and its entry in the record. That is worked out from the times, not measured apart.

**Known limit: changes of one file each got slower on Windows.** 250 of them took 2.7 seconds at `0fe98563`, about 11 ms for each file, and take 8.4 seconds at `0c6b0473`, about 33 ms. It is one run each. Culling makes one change for each key press, so this is the usual case. The follow-up is KEPT-FILES-SINGLE-SPEED, PR 172: with it, they take 2.8 seconds.

### After the run of batch 20

`0c6b0473`, `restart_report_ui`, `itFitsASmallWindowWithLargeText` with text at 200 %, large targets and longer texts: **Put back** had the focus and was partly out of sight.

- **Cause:** the program, read from the code and from Qt's. Which part of the fix does the work is open: U26 failed as it should, but U25 passed, so `aButtonComesIntoSightWithTheFocus` didn't reach the state that it is about. PR 172 changes that test and has the faults that tell. Tab from below the list goes to a button of a row that isn't on the screen yet. Qt only estimates the place of such a row, and the list was moved to that place.
- **Now:** the row comes into sight first, then its button is measured. What has the focus also stays in sight when the result of an action takes some of the list's height.
- `aButtonComesIntoSightWithTheFocus` and `aResultLeavesTheFocusInSight`, faults U25 and U26. The row "the row" of the second test also passes without the fix: it guards against a later mistake and is no evidence for this one.

At `888d20a7`, before this: `filesAreMovedThroughTheWindow` and others look up the button of a row among the items on the screen, because `findChild` doesn't find what a list makes for its rows.

## What goes together

Each file is looked at when its turn comes, right before its move. It goes only if all of this holds:

| Check | Otherwise it stays as |
| --- | --- |
| It is still listed, at the same path and in the same state, and its record can be read | `changed`, or the journal's own code |
| The record says: an XMP sidecar, replaced, with a clear result, and the journal has a copy of the earlier version | `changed` |
| The drive reported no error for the folder in this run | `stays`, `driveError` |
| The current sidecar is an ordinary file, can be read to its end, ends with a tag and has no zero bytes | `stays`, `noSidecar` |
| The earlier version is byte for byte what the journal recorded | `stays`, `otherContent` |
| The trash takes it, through the same path as the single button | `notTrashed`, with the reasons that the single button has. `noTrash` if it took neither the first three files of the folder nor the last one, and others weren't tried |

Everything else in the window has no `folder` in its row, so the window never offers it, and the service refuses it if it is asked for it anyway.

## What changed

- **`src/app/restart_report.{hpp,cpp}`**: rows have `folder` and `driveError`. New: `moveAllToTrash(marks)`, `stopMoving()`, `movingTotal`, `movingDone`, `movingStops`, `movingChanged()`. The single action and the new one share `trashOne()`.
- **`ui/RestartReport.qml`**: the folder's entry, the button, the question, the progress and the texts.
- **The sweep needs the journal**: `src/app/mutation_journal.{hpp,cpp}`, and a comment in `copy_move_service.cpp`.
- `cmake/KeptFilesClearTests.cmake` with one include line in `CMakeLists.txt`, and the catalog.
- **The journal's engine, for reading only**: `src/app/operation_journal.cpp`, `operation_journal_internal.hpp` and `operation_journal_reconcile.cpp`, with `ManyOfARecord` in `mutation_journal.{hpp,cpp}` as the service's way to it, and the sentence about it in `docs/contracts/OPERATION-JOURNAL.md`.

### For the reviewer: changed existing tests

- `aFullJournalKeepsThePartialsItNames` in `operation_journal_service_tests`: its promise, that a partial that a record names is never removed, is unchanged. Its end follows the rule that the sweep needs the journal.
- Two tests of `copy_move_tests` ran the sweep without a journal. They install a stand-in now, `EmptyJournal`, which names nothing. Their expectations are the same.
- Three more tests of `operation_journal_service_tests` install a journal since the review, see there.
- `itFitsASmallWindowWithLargeText` of `restart_report_ui_tests` changes one row before the list is read again. Its expectations are the same.

## Decisions taken

| Decision | Why, and what else was possible |
| --- | --- |
| "Readable" means: read to its end, ends with a tag, no zero bytes | XMP is read by the decoder process only. Asking it for each file would be slow and would need C1B's service in this window |
| The earlier version must equal the recorded content (lead's answer) | The state "occupied" alone doesn't say which version it is |
| With an error of the drive, the button is off and says why (lead's answer) | Better than to find out after the question |
| What is known of a record belongs to the thread that moves the files | A parameter of `trashBackup` would change the public header. A memory in the journal itself would also serve other callers, and would live longer than the round |
| A record on a drive without file numbers is read whole for each file | Without them nothing shows that it is the same file. The journal is in the user's profile, where there are some |
| A change in the middle of a record that keeps its file, size, time and last line isn't noticed between two files of a round | Only another program could make one. The entries of the file whose turn it is are checked in any case, and the next round reads everything |
| The record of a change is read once for all its files, not once for each file | With 500 files in one change the whole record would be read 500 times. What can change meanwhile is checked for each file: the record's item, both files, the recorded copy and the folder. `whatChangesMeanwhileStays` covers it |
| A file is named by its mark, and the question keeps the marks that it counted | What is moved is exactly what was counted |
| Cancel ends after the file that it is at | A move into the trash can't be taken back in the middle |
| Cancel and closing the app are two things. Closing waits about one second, as before | A drive that hangs doesn't hold the app |
| A folder with one file has an entry, but no button | The file's own button does the same |
| The rest of a folder is left after four refusals without a reason, the last one from its end, and none that went | The journal passes on that the trash refused, but not why, and `operation_journal.*` was to stay as it is. One file that goes shows that the trash takes some, so then each one is tried |
| The journal still asks the trash for one file at a time | Each file leaves the journal by itself, so after a crash the list is right |

Limits: the window lists at most 10,000 files and says how many more there are. "Move all" takes the listed ones.

- An error of the drive is known to the running program only, as everywhere since COPY-DURABLE. Another window, or the next start, offers the button. All other checks still apply there.
- After a power cut, a file that was moved can be back in its folder while the journal says that it went. That is one copy too many, never one too few. The single button has the same limit.

## Failure and cancellation cases

| Case | Test |
| --- | --- |
| A file, its sidecar or its recorded copy is changed, cut off, empty, zeros, a folder, a link or gone | `whatIsNotCertainStays` |
| The same, while the file before it goes; an error of the drive in the middle | `whatChangesMeanwhileStays` |
| The trash refuses one file, or all of them | `whatIsNotCertainStays`, row "refused"; `withoutATrashItEndsSoon` |
| Another window has the record for a moment, for long, or until Cancel or closing | `whatIsInUseGetsASecondTurn`, `theWaitForTheSecondTurnCanBeEnded` |
| Files are gone when the result comes | `whatIsGoneIsCountedByItself` |
| A photo, another kind of change, an unclear result | `whatIsNoEarlierSidecarNeverGoesTogether` |
| Cancel in the middle | `cancelStopsAfterTheFileItIsAt`, `progressAndCancel` |
| A trash that hangs, and the app is closed | `closingDoesNotWaitForADriveThatHangs` |
| The program ends right after a file went | `theProgramEndsInTheMiddle` |
| The window is closed or opened again during the run | `itGoesOnWithoutTheWindow` |
| 500 files in one change, and 250 changes | `manyOfThem`, which prints the times |
| 500 and 1,000 files: all go, or the trash refuses all but one. 200 and 400: every second one stays | `theWorkGrowsWithTheFiles` |
| Between two files of a change: another window adds to the record; the record is replaced, damaged in its last line, or written to; the next file's copy is gone; the record is in use; an entry can't be written | `aRecordThatIsAnotherIsReadAgain` |
| 540 x 360, text at 200 %, longer texts, large targets | `itFitsASmallWindowWithLargeText` |

## Grant check

`git diff --name-only a9751920..HEAD`, without what came in with batch 20: `CMakeLists.txt` (the include line), `cmake/KeptFilesClearTests.cmake`, `src/app/copy_move_service.cpp` (a comment at the sweep's call), `src/app/mutation_journal.{cpp,hpp}`, `src/app/restart_report.{cpp,hpp}`, `src/app/operation_journal.cpp`, `src/app/operation_journal_internal.hpp`, `src/app/operation_journal_reconcile.cpp`, `docs/contracts/OPERATION-JOURNAL.md`, `tests/copy_move_tests.cpp`, `tests/kept_files_clear_tests.cpp`, `tests/kept_files_clear_ui_tests.cpp`, `tests/operation_journal_service_tests.cpp`, `tests/restart_report_ui_tests.cpp`, `translations/glancelot_en_XA.ts`, `ui/RestartReport.qml` and this file. All are granted, the three files of the journal and the sentence in the contract by the lead on January 1, 2027.

## Fail-before evidence

At `0cb74c7a` on Linux, U26 failed as it should, and U25 passed, see "After the run of batch 20". **The others haven't run yet.** One patch is ready with 64 faults, each behind its own name: 38 in the service, the journal and the sweep (K01 to K38), 26 in the window (U01 to U26). Each `mut_` entry has to fail, and the four `ok_` entries, the same tests without a fault, have to pass.

| Fault | Test that should fail |
| --- | --- |
| K01, K02: the sweep needs the journal | `aFullJournalKeepsThePartialsItNames` |
| K03: no check for an error of the drive | `whatChangesMeanwhileStays`, `nothingGoesAfterAnErrorOfTheDrive` |
| K04, K05: no check of the sidecar's content, or whether it can be read | `whatIsNotCertainStays`; K04 also `whatChangesMeanwhileStays` |
| K06: no comparison with the recorded content | `whatIsNotCertainStays`, `whatChangesMeanwhileStays` |
| K07, K11, K12, K13: the kind, the result, the kind of change or the name isn't checked | `whatIsNoEarlierSidecarNeverGoesTogether` |
| K08: the row isn't compared; K18: the code isn't passed on | `whatIsNotCertainStays` |
| K09, K15, K16: Cancel, the count, the end of the count | `cancelStopsAfterTheFileItIsAt` |
| K10: the list isn't looked at again | `aFolderGoesTogether` |
| K14: closing doesn't stop it | `closingDoesNotWaitForADriveThatHangs` |
| K17: `driveError` isn't said | `nothingGoesAfterAnErrorOfTheDrive` |
| K19, K23: the check whether a leftover is in use | `aRunningCopyOfAnotherWindowIsNoLeftover`; `aLeftoverIsLookedAtAgainBeforeItGoes` |
| K20, K27: the second turn, and its checks | `whatIsInUseGetsASecondTurn` |
| K26: the end of the wait | `theWaitForTheSecondTurnCanBeEnded` |
| K21, K22, K24, K25: the end without a trash, one file that goes, the last file, no others | `withoutATrashItEndsSoon` |
| K28, K29, K30, K31: the record's size (both comparisons), file, last line or time isn't compared | `aRecordThatIsAnotherIsReadAgain` |
| K32, K33, K35, K38: the next file's copy, a lock that is taken, another service, a drive without file numbers | `aRecordThatIsAnotherIsReadAgain` |
| K34, K36: nothing is kept for the next file, or not for the look before the move | `theWorkGrowsWithTheFiles` |
| K37: a file that the trash refuses ends it | `aRecordThatIsAnotherIsReadAgain`, `theWorkGrowsWithTheFiles` |
| U01, U14: the button or the reason after an error of the drive | `aFolderWithAnErrorOfItsDriveIsOff` |
| U02, U06, U10: what the question counted, its first focus, the focus while the list changes | `theQuestionNamesWhatItIsAbout` |
| U03: the reasons | `whatStayedSaysWhy` |
| U04: the focus when Cancel goes | `theKeyboardStaysInTheWindow` |
| U05, U09, U13: the focus after Cancel, the end of the progress, the button during it | `progressAndCancel` |
| U07, U11, U12: the order of Tab, the button for one file, the click | `theButtonIsReachedWithTheKeyboard`, `eachFolderHasItsButton`, `oneClickIsEnough` |
| U08: the notice | `itGoesOnWithoutTheWindow` |
| U16, U18: what is gone, and not while the list is incomplete; U17: the announcement after Cancel | `whatIsGoneIsCountedByItself`, `progressAndCancel` |
| U15, U20: a button wider than a small window, the long line above the bar | `itFitsASmallWindowWithLargeText` |
| U19, U22: the same list is built again, or one that only counts as seen now | `aPressOutlivesTheSameList` |
| U23: the hint beside files that were moved | `whatStayedSaysWhy` |
| U24: `seen` is never compared | `aSeenRecordChangesItsActions` |
| U21: a Tab stop that stays | `theButtonIsReachedWithTheKeyboard` |
| U25, U26: the row comes into sight before its button; the list gets lower | `aButtonComesIntoSightWithTheFocus`; `aResultLeavesTheFocusInSight`, row "a button" |

## Test output

`0fe98563`, Linux, the run of batch 20: `kept_files_clear` passed; `kept_files_clear_ui` 19 passed, two failed, see "After the first run".

`0fe98563`, Windows: `kept_files_clear` 41 passed, one failed, see "After the first run on Windows".

`0c6b0473`, Linux, the run of batch 20: 51 of 52 programs passed, among them `kept_files_clear` and `kept_files_clear_ui` (8.9 s). `restart_report_ui` failed in one row, see "After the run of batch 20".

`0c6b0473`, Windows: `kept_files_clear` 58 passed in 206 s; `kept_files_clear_ui`, `restart_report`, `operation_journal` and `operation_journal_service` passed. `restart_report_ui` failed in the same row.

`0cb74c7a`, Linux:

```
1/2 Test #100: kept_files_clear_ui ..............   Passed    9.10 sec
2/2 Test  #42: restart_report_ui ................   Passed   10.49 sec
100% tests passed, 0 tests failed out of 2
```

## Unverified

- Where the time for a file goes on Windows, see "After the first run on Windows".
- `0cb74c7a` on Windows.
- The comparison of the size on the open file has no row of its own: in the tests both comparisons give the same answer, so K28 takes both away.
- No fault and no row shows by itself that an entry that failed ends what is known: the record has another time then as well, so it is read again in any case.
- The step to the row by index, which fault U25 takes away. Its test passed without it.
- The other faults and the pictures, until their runs are through. On Windows, twenty of the faults are ready to run.
- The real Recycle Bin and the real trash with this button: all tests use a stand-in. It is the path of the single button.
- A real drive that reports errors, and a real screen reader.
- With text at 200 %, in the smallest window and with longer texts, a result of several lines leaves the list less than one row, as any long result in this window does. No test covers it.
- Right to left has no test for the new entry. The bar is mirrored in code.

## Skills

Read for the window: application-interface-design, layout-spacing, responsive-layout, motion-ui, typography-ui.

## Open questions for the lead

None that block. The queue row is the lead's.
