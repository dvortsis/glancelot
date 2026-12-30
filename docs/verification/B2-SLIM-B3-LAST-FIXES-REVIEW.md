# The file journal (B2-SLIM-B3, COPY-DURABLE), review of the last fixes

| Pull request | Verdict | Reviewed |
| --- | --- | --- |
| 125, `claude/b2-slim-b3` | **APPROVED** | `git diff 9d4f6212 aac42e8c` |
| 126, `claude/copy-durable` | **APPROVED** | `git diff 0333e05b 65bf2ecf` |
| 128, `claude/b2-slim-b3-flows` | **APPROVED** | `git diff 23853b44 3fcb49e3` |
| 129, `claude/b2-slim-b3-report` | **APPROVED** | `git diff d84a214dd13369971a0480738bb2462b30c88ced 2732b21d` |

**Method:** source reading only. Nothing was built or run, so every verdict depends on the run of the whole stack. The commits after these on the branches bring only handoffs and the reviewed changes of the lower pull requests.

Line numbers are those of `2732b21d`, which contains all four.

## PR 129: the points of the second review

| Point | State | Where |
| --- | --- | --- |
| B1. The test that couldn't pass | Closed. It goes to the row of `a.xmp` first | `tests/restart_report_ui_tests.cpp:662` |
| S1. No room beside a panel | Closed by calculation. In a narrow notice the buttons go below the text, and with a long button and large text "Show" gets a line of its own. A text that is too tall scrolls with Up and Down. See note 1 | `ui/DeleteFlow.qml:593-603`, test `:998-1007` |
| S2. The focus after Escape | Closed. It goes to the close button of the next notice, in both orders | `ui/DeleteFlow.qml:219-226`, test `:480-485` |
| S3. "Not done" after a folder | Closed as the lead decided: "Some of it may not have been done.", in the notice and in the window. If the record is too long or can't be read, it says the same | `src/app/restart_report.cpp:353-367`, `ui/RestartReport.qml:94-102`, `:173-177` |
| N1. "Make room" with an empty list | Closed | `ui/RestartReport.qml:186` |
| N2. The sign for a copy that wasn't saved | Closed | `:354` |
| N3. The line in the Help sheet | Closed | `tests/shortcuts_help_tests.cpp` |
| N4. The option of the file dialog | Closed | `tests/restart_report_ui_tests.cpp` |
| N5. "Something that needs a look" | Closed | `ui/RestartReport.qml` |
| N7. Files put back that aren't listed | Closed | `:221-222` |
| N9. "Everything was done" with an unknown result | Closed | `:99-103` |

The question before Discard was read again as well, and what it says about the files fits what is known about them. N6 and N8 stay as they are, and the handoff says so.

## PR 126: Space on the buttons of a notice

- **The fix is right.** The two buttons take Space, Enter and Escape before a shortcut can (`ui/DeleteFlow.qml:228-231`). Only a button that has the focus does this, so Space for an animation, in the grid, in the folder tree and in text fields is as before.
- **One press does one thing.** The button is pressed with the key and acts on its release. A held key closes one notice.
- **The test** (`tests/lasting_notice_ui_tests.cpp:246`) sets the focus after the view has taken it, and can fail without the fix.

## PR 125: the drive in the place

The test expects the right answer now: the file isn't put back, and both files stay as they were (`nothingIsPutBackFromAnotherDrive` in `tests/restart_report_tests.cpp`). It can fail. The new row in `anInterruptedCopyToADriveWithAnotherNumber` expects the right answer too. The changed lines in `src/app/operation_journal_reconcile.cpp:791-802` do what their comments say. One finding about the tests, which does not block, was sent to the lead.

## PR 128: a paste that "Stop and close" drops

"Nothing was copied yet." or "Nothing was moved yet." is said when the window stays, after the dialog with the results has closed (`ui/TransferFlow.qml:310`). It doesn't keep the window open. Whether it was a copy or a move is still known after the plan is gone (`:50`, `:186-192`). The test can fail. See note 2.

## Notes, not blocking

- **Note 1.** At 540 x 360 with the information and the folder tree both open, about 120 pixels are left. The buttons stay in sight, but the text is a narrow column that has to be scrolled. The test opens one panel at a time.
- **Note 2.** If a second paste is dropped while an earlier copy is stopped partway, the results can say "3 of 5 items were copied." and the notice after them "Nothing was copied yet." The second is about the second paste. "What you pasted last wasn't copied." would be clear.

## New faults in the changed lines

None found that blocks. Looked for: focus that is lost, a message that is lost or comes twice, a wrong promise about files, calls with a wrong number of arguments, compile errors, and texts that aren't in the catalog. The texts of `RestartReport`, `DeleteFlow` and `TransferFlow` were compared with `translations/glancelot_en_XA.ts`: none is missing and none is left over.

**Tests:** no fixed sleeps, deadlines of 10 s or more, and only folders that the tests made. `restart_report_ui` used up its 300 s probably because each failed row waited for its deadlines. If nothing fails, it should need far less than 200 s.

## Unverified

- The build and all tests, on Linux and on Windows. The rows of `restart_report_ui` after the place where it stopped have never run; they were only read.
- The widths in S1, which are calculated. Pictures are needed at 540 x 360 with 100 % and 200 % text, beside each panel.
- The run time of `restart_report_ui`.
- A real screen reader, right-to-left on a real screen, and high contrast.

The skills application-interface-design and design-review were available and used.

## The answers to these notes, December 30, 2026

All four verdicts stay **APPROVED**, again by reading only.

| Pull request | Head | Read | Result |
| --- | --- | --- | --- |
| 125 | `266a9711` | `git diff f92bd2d7 266a9711` | The finding about the tests is closed. The change in `src/app/operation_journal_reconcile.cpp:466-500` does what its handoff says. With the same drive and the same number it gives the same results as before. The new rows of `anOriginalOnADriveWithAnotherNumber` should pass, and each can fail. Two non-blocking notes were sent to the lead |
| 126 | `65bf2ecf` | Unchanged | |
| 128 | `1019b2bb` | `git show 1019b2bb` | Note 2 is closed: "What you pasted last wasn't copied." or "moved.", in the catalog as well, and the test expects it |
| 129 | `03fc03ad` | `git diff 2732b21d 03fc03ad` | Nothing else came in: the code, test and catalog lines are those of the two commits above, and the rest is handoffs. Note 1 stays |

Unverified: the build and every test at these heads, on Linux and on Windows.
