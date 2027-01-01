# B2-SLIM-B3 (report window), the merge of batch 18 and "Show in folder"

**APPROVED** by reading. Nothing blocks. N1 is recommended, at the lead's choice; a fix needs only its own diff reviewed.

| | |
| --- | --- |
| Pull request | 129, branch `claude/b2-slim-b3-report` |
| Reviewed | `ba6279484f98e8d289178bb6bc1bf52c08d96359`, only what came after the approved `cfeda6a6244ac6a31f6d998f8810a39d88cec4b2` |
| Part 1 | The merge of `main` at `f4e12ffd`: `git show --remerge-diff 809d44b8` |
| Part 2 | `git diff 809d44b8 ba627948`, 7 files |
| Method | Source reading, Qt 6.8.3's headers, and a second, automatic merge to compare with. Nothing was built or run |

Line numbers are those of `ba627948`.

## The merge

- **Only `docs/WORK-QUEUE.yaml` was resolved by hand.** An automatic merge of the same two commits differs from `809d44b8` in the two conflict places of that file and nowhere else. `B2-SLIM-B` keeps the branch's `granted_files` and takes `main`'s `state_note`; `COPY-DURABLE` takes `main`'s `state_note`. Its `outcome` also differs from `main`: that is the branch's own earlier text, without a conflict. No row is missing or extra.
- **Five more files were changed on both sides,** and Git joined them: `CMakeLists.txt`, `include/glancelot/viewer_controller.hpp`, `src/app/viewer_controller.cpp`, `ui/Main.qml` and the catalog. In the first four, the two sides touch different lines with nothing in common: `main`'s `Binding` for animations doesn't depend on the branch's focus rules or on the kept-files window, and the start-up check in `app/main.cpp` doesn't use anything that batch 18 changed.
- **No caller reads the old meaning.** `ui/RestartReport.qml` was the only one on the branch that used the return value, and it doesn't ask the viewer any more. `ui/ExportDialog.qml:521` and `ui/PhotoGrid.qml:1526` ignore it, as on `main`.
- **Link lists:** every target with `restart_report.cpp` links `glancelot_platform`, which has `platform_integration.cpp`.

## "Show in folder"

| Question | Result |
| --- | --- |
| The service goes away first | Safe. The continuation has the service as its context, and the queued call too, so neither runs without it |
| An answer before the call has returned | Not possible: the signal is always queued, also for a refusal that is there at once. So `showing` has its number by then |
| Late, twice, out of order | Only the number in `showing` counts, and it is cleared with the first answer. A request that was replaced while it waited gets no answer, and the newer one has its number by then |
| The row is gone | The name was stored with the request |
| Closed, or closed and opened again | `onClosed` clears `showing`, so nothing is said |
| Mixed up with another button | Not possible: both kinds take numbers from one counter, and `pending` and `showing` are compared with their own signal. `begin()` clears `showing`. `pendingRow` and the busy state aren't touched |
| A hanging drive | Neither the window nor the worker of the journal waits. See N2 |
| Focus and keyboard | The focus stays on the button; no dialog and no focus change comes with the answer |
| Text | Plain text, wrapped, read out by a screen reader, `qsTr`, and in the catalog. The old sentence is gone from both |

**Dropping a late failure once the person did something else with a file is right.** Put back and Move to Trash change the very path that was asked for, so the failure can be about a name that the action has just taken away. It would also replace the result of the action, which matters more. What is lost is one message about a window that visibly didn't open, and the button is still there.

## Not blocking

**N1. The sentence says less than is known, and undoes an earlier fix.** `ui/RestartReport.qml:359`. Every failure now reads "Could not open file manager."

- *The file is gone.* The list is open, the person deletes or renames the kept file elsewhere, then presses "Show in folder". The answer is "no" because the file isn't there (`src/app/platform_integration.cpp`, `reveal()`), but the window blames the file manager. N2 of `B2-SLIM-B3-REPORT-REVIEW.md` was about this, and the sentence that closed it, "It may be gone, or its folder can't be opened", is what this change removes.
- *The path is too long (Windows).* The viewer has a sentence of its own from 260 characters on (`src/app/viewer_controller.cpp:2241`). This window doesn't, although a kept file's temporary name can be longer than the photo's own, and Move to Trash in the same window does name this reason.
- *A name in the path ends in a dot or a space (Windows).* The request is refused at once, and the viewer says why (`name_guard::text()`). So does Move to Trash here. The file services normally refuse such a path earlier, so this is rare in the list.

*Fix:* bring back the sentence from before, "“%1” couldn't be shown. It may be gone, or its folder can't be opened.", with its catalog entry, and change the text that the two tests expect. It fits a missing file, the likeliest case, and only loosely the other two; sentences of their own for those would be better still.

**N2. On a drive that doesn't answer, the button seems to do nothing.** `ui/RestartReport.qml:326-330`. The press only clears the status line. The answer comes when the drive gives up, or never, and nothing says that Glancelot is waiting. The drives in this list are the ones that were in trouble. The viewer does the same, so it can wait. *Idea:* after a moment, a line such as "Waiting for the file manager…", without turning any button off.

**N3. A failure can wait behind "Waiting for an answer".** `ui/RestartReport.qml:640-641`. Opening the window looks at the list again, which counts as `busy`, and the line for that takes the place of `statusText`. The buttons of a row stay on meanwhile. So when that look waits for a slow drive, a failure of "Show in folder" isn't seen until the look has ended. It is read out by a screen reader at once, and it isn't lost.

**N4. One step of `aFileIsShownAndTheAnswerComesLater` can't fail for the reason in its comment.** `tests/restart_report_tests.cpp`, "and nobody heard the one before". The spy listens to `service`, but the request came from `gone`, so the count is 4 whoever hears the other answer. Nor does the test wait until the stand-in has the request from `gone`: the next one can take its place while it still waits, and then there is no answer after the service has gone. The code is right by reading, and this doesn't make the test fail now and then.
*Fix:* let the stand-in say that it has begun, wait for that, and only then delete `gone` and let the answer go, as `aViewerThatIsGoneHearsNothing` does in `tests/open_in_file_manager_ui_tests.cpp`.

**N5. Two sentences of the handoff aren't exact.** "In the words of the viewer" and decision 22, "the one that the viewer uses everywhere", hold for one of the viewer's three sentences (see N1).

## The tests

| Fault | By reading |
| --- | --- |
| Z87, Z88, Z89 | Each makes its row of `aLateAnswerFromTheFileManagerIsNoNews` fail. The stand-in answers in the same call, so the check that nothing was said doesn't depend on time |
| Z90, Z92 | Fail in `aFileThatCannotBeShownIsNamed`: no sentence, or no call to the service |
| Z91 | Fails at the first path that can't be shown |

An answer before the call returns also fails, in the call with the empty path. The stand-in for the system replaces the real one, so no file manager opens. It is held back with a semaphore that has its count, and waits have a deadline of 10 s. There is no fixed sleep.

## Unverified

- Nothing was compiled or run at this head, on Linux or Windows. Z87 to Z92 are read, not seen to fail.
- The look of the window with the new sentence, also with large text and right to left.
- On Windows: whether Explorer comes to the front of the open window, and what it does with a name that starts with a dot.

## Confirmation at `4f3c94fc631237e45b0cf5d20406f2d18ab5616d`

**APPROVED** by reading. Only `git diff ba627948 4f3c94fc` was looked at: one commit, 5 files.

| Note | Result |
| --- | --- |
| N1 | Closed. The sentence from before is back. The catalog has it again, and the entry that nothing in this window uses any more is gone. The tests expect the new text, also in the check that nothing was said |
| N4 | Closed. The stand-in says that it has begun before the service is deleted, and the answer is let go after that. Answers come in order, so a wrong use of the deleted service would come before the next answer. The comment and the handoff say what the step can show: most likely a crash, and no fault was run for it |
| N5 | Closed. The handoff calls the sentence the window's own |
| N2, N3 | Left for `B3-FOLLOWUPS`, as the handoff says |

Nothing new was found. Nothing was compiled or run at this head either, so the points under "Unverified" stay open.
