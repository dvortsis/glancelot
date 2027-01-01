# KEPT-FILES-CLEAR: second review

**Verdict: APPROVED.** Nothing blocks. Points 1 and 2 are wrong or misleading messages with small fixes; they are worth doing before the merge.

| | |
| --- | --- |
| Pull request | 154, `claude/kept-files-clear` |
| Reviewed head | `f0385fc790527da4a32b3280053c3764c9323083` (code `f84a55cb9743c1af27b9f4989cdc5f4a1d622a12`) |
| Scope | Only the changes since the first review: `git diff a7f279a5 f0385fc7`, 8 files. First review: `KEPT-FILES-CLEAR-REVIEW.md` on `claude/review-kept-files-clear` |
| Base | `a975192021264ee4a99c8c4a6308ca20db447ac2` (`claude/c1b`, PR 131) |
| Method | Reading only, by a new reviewer. Nothing was built, run or measured |

## Not blocking

1. **Files that are still in use are reported as "No longer in the list"** (`ui/RestartReport.qml`, `goneOf`).
   - Case: another window holds the record of a change until after the second turn. The last look at the list then finds the record in use too, and `lookAt` replaces all file rows of that change with one row, "In use right now". `goneOf` finds none of the marks.
   - The person reads "Moved to the Trash: 2. No longer in the list: 2." The two files are untouched, and their rows come back with a later look, while the sentence stays. Before this change it said "Not moved: 2. The list says why."
   - The same happens to files that stayed for another reason, if the record is in use just at the last look.
   - Fix: count nothing as gone while `service.state` is `"partly"`. The list is known to be incomplete then, and its own note already says so. No test sees this now: the row "later" of `whatIsInUseGetsASecondTurn` doesn't look at `kept`, and the window's test uses a stand-in.
2. **Three locked files give the text about a missing trash** (`restart_report.cpp`, `moveAllToTrash`).
   - `trashBackup` answers `Unwritable` for a file that another program has open, for a refused permission and for a drive without a trash. All three count as a refusal without a reason. So does a record that can't be opened for writing, where the trash was never asked.
   - The text is careful ("may not have one"), but for locked files it names the wrong cause and no next step.
   - The person can go on: the button stays on, a later try starts counting from zero, and each file has its own button. But the order is always the same. While the same first three files are refused, "Move all" never gets to the others. The list also doesn't say which three were tried, because all files get the same reason.
   - Fix: add a next step, such as "Try again, or move a file by itself." Trying one file from the end of the folder before giving up would also solve the case with the same three files.
3. **"So the others weren't tried" is wrong when there are no others.** In a folder with exactly three files, all refused, all three were tried. Use `noTrash` only if at least one file of the folder was skipped.
4. **"A file in use gets a second turn"** (`restart_report.hpp`, and the handoff) is true only for a journal record that is in use. A sidecar version that another program has open gets no second turn. Say so in the comment.
5. **Two gaps in the tests of the second turn.** The code is right in both cases.
   - In the row "cancelled", Cancel comes before the wait begins. A plain pause of half a second would pass too, so nothing shows that Cancel and closing end the wait.
   - No test changes a file between the two turns. A second turn without the checks would stay green.
6. **Fault K19 runs two tests under one name**, so one red test is enough for it. Look in its output that `aRunningCopyOfAnotherWindowIsNoLeftover` is red by itself. That was the open question of B1.
7. **"Stopping after this file…" is announced by an element that is hidden from screen readers at that moment** (`statusCaption`, `Accessible.ignored: flow.movingShown`). By the source of Qt 6.8.3, an ignored item gets no new accessible interface, and Windows drops an event without one. It should still be heard, because "Moving 300 files…" was announced by the same item before, and Qt keeps that interface. It isn't heard if the screen reader was started in between. The test hears the event in both cases. Announcing from an element that is never ignored would be safer.

## What was checked

- **The second turn.** It runs through the same function as the first one. The record is read again (`last.reset()`), and then everything is checked again for each file right before its move: still listed with the same path and state, the record's item, no error of the drive, the sidecar in place and readable to its end, and the content as recorded. The journal and the trash code check the file's identity after that.
- **Numbers.** Each file ends as exactly one of moved, stayed or not tried. A file that waits for its second turn isn't counted as done before that turn.
- **Cancel and closing during the wait.** The wait ends at once on a stop request. What is left counts as not tried, and closing isn't held up.
- **No trash.** Skipped files go through all checks but never to the trash. One file that went switches the rule off for its folder, and other folders count by themselves. Nothing in this change touches what keeps a file from being deleted for good: on Windows an item that wouldn't be recycled is refused, and on Linux the trash only renames.
- **Files that are gone.** If the drive is away, "No longer in the list" is true, and the list has a row that says that the place can't be checked. The numbers add up, and the result is marked as not complete.
- **B1.** The three tests install a journal now and reach the sweep again, with their expectations unchanged. In `aRunningCopyOfAnotherWindowIsNoLeftover` the other program removes its journal before it copies, so no record names its copy, and only the lock keeps it. Both of its last checks can fail again. In `aTransferDoesNotWaitForTheSweep`, a record that is just being written by the second transfer doesn't stop the sweep.
- **Faults.** K19 to K22, U16 and U17 are aimed at the right lines. K19 changes the code for Linux only, so it says nothing about Windows.
- **Focus.** It goes to the list before Cancel is switched off, and it stays in the window at the end.
- **The rest.** No fixed sleep or deadline under 10 s in the new lines, no compile error found, all new texts are in the translation file, and all 8 files are in the packet's grant. It still joins PR 148 (`82f95f95`) without a conflict.

## Unverified

- Everything that needs a build: compiling, all tests and the faults.
- The real Recycle Bin and the real trash, files that are really locked, a drive without a trash, and a real screen reader.
