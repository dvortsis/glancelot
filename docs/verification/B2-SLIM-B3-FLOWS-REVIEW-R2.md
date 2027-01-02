# B2-SLIM-B3 (b1) review, second round: the file dialogs

**Verdict for head `23853b44`: APPROVED, by reading. Points 3 and 6 still need a short look by a new reviewer before `fresh-review` is posted.** See "Follow-up" at the end. The verdict for head `49897d5d` was CHANGES REQUIRED, and the text up to there is about that head.

Only tests blocked: one test program doesn't compile, and two cases, in two programs, call a function that has another number of arguments now. The fixes are one line each. No blocking fault was found in the product code.

| | |
| --- | --- |
| PR, branch | 128, `claude/b2-slim-b3-flows` |
| Reviewed | head `49897d5d`: commit `0c8d6870`, the hand resolution in `2192dc1e`, the docs after it, and the state as a whole against `41816af0` |
| Also read | `joinNotice` in `ui/DeleteFlow.qml` and `foldersUnconfirmed` in `ui/RenameFlow.qml`, from PR 126 |
| Not reviewed | The files of DIALOG-FRAME, and PR 125 and PR 126 beyond those two functions |
| Method | By reading only. Nothing was built or run, and this head has never been built by anybody. The skills application-interface-design and design-review were used |

One finding was sent to the lead. It is minor and doesn't count towards the verdict. The two points that the author got privately after the first round are closed.

## Blocking

### 1. `operation_journal_ui_tests` doesn't compile

`tests/operation_journal_ui_tests.cpp:780` and `:1079` call `invoke(object("newFolderDialog"), "close")`. The helper at `:129` has no default for its third parameter, so both calls have too few arguments. The target is part of a normal build with tests, so that build fails as a whole. The helper of the same name in `dialog_frame_ui_tests.cpp:88` has the default and handles the case.

**Fix:** take over that form of the helper.

### 2. Two cases call a QML function with too few arguments

A QML function that is called from C++ needs all of its arguments. Otherwise the call fails, and the `QVERIFY` around it too. QML's own calls with fewer arguments are fine.

- `tests/asset_group_ui_tests.cpp:1487` calls `executeRename` without an argument. Since `0c8d6870` it has one, `agreed` (`ui/RenameFlow.qml:181`). **Fix:** pass `true`. That is also the stronger check, because it is what the button passes, and a set must be refused then as well.
- `tests/operation_journal_ui_tests.cpp:1094` calls `tellLater` with two arguments. Since the merge it has three, with `group` (`ui/RenameFlow.qml:277`). **Fix:** pass `false` as the third one. It has to be a valid value, because the helper leaves out an invalid one.

A script compared all such calls in `tests/` with the functions in `ui/`; there are no others.

## Important, not blocking

3. **Cancel is lost when a copy is offered again.** `src/app/copy_move_service.cpp:2034-2045`, `ui/TransferFlow.qml:176`. The journal is asked after the files have been counted, which takes a while for a large folder, and Cancel is on screen by then. If the person presses it and the journal then refuses, the service offers the plan again without looking at `cancelled`. For a copy, and for a move whose reason was agreed to before, `offerAgain` confirms at once, and the new batch resets `cancelled`. So the copy runs although it was cancelled. The trash handles its Stop (`stopIsAnAnswerToo`), and so does the window that is closing. **Fix:** a batch that was cancelled by then ends as a cancelled one and isn't offered again; what was cut stays cut. Add a test beside `stopIsAnAnswerToo`.
4. **The keyboard can end up behind the closing question.** `ui/RenameFlow.qml:227`, `:242`, `:329`, `:367`, `ui/DeleteFlow.qml:174`. When a rename or new folder with an open dialog fails or can't be recorded while the question is up, its dialog takes the focus. Usually the question goes in the same moment. When a copy still runs as well, it stays, and the keys then go to the dialog under it. Not blocking, because it needs both at once and the lower dialog can be answered. **Fix:** set that focus only when no question is open, and otherwise when it has closed.

## Minor

5. **The notice is spoken twice after a quick Enter.** `ui/RenameFlow.qml:385` sets the plan, which speaks the notice, and `holdRename` (`:223`) then puts "Not renamed yet." in front, which speaks it again. This is the usual case for somebody who types a name and presses Enter before the check is done. Fix: set `renameHeld` before the plan when a press is waiting and the notice stops it.
6. **A paste whose check is still running when only a rename is being waited for.** `ui/TransferFlow.qml:177`, `:289`, `:362`, `:711`. The question then promises to close "as soon as this is done", also when the paste has started behind it. If that paste is a move that can't be recorded, `workChanged()` is called before the offer is marked as waiting (`:178`), so the window closes without saying that nothing was moved. The same goes for "Close anyway" in "Close Glancelot?": it no longer asks about a copy that began meanwhile. No file is lost. Fix: mark the offer first, and work out `closeWhenDone` anew when a transfer starts.
7. **"Stop and close" empties a paste dialog that is open under the question.** `ui/TransferFlow.qml:309` means an offer that waits, but also meets a dialog that the person is looking at. If the window then stays, that dialog has nothing in it but Cancel. Fix: ask for `confirmWaits`.
8. **The question isn't spoken again when its text grows.** `ui/TransferFlow.qml:690`. A trash batch that comes back adds a line that only a sighted person notices.

## The points of the first round

| Point | Result | Where |
| --- | --- | --- |
| 1. What still waits is dropped with the window | Closed | `RenameFlow.qml:70-77`, `:207`, `:222`; `TransferFlow.qml:275`, `:334-341` |
| 2. The notice isn't announced | Closed; see 5 | `RenameFlow.qml:416-440`; `DeleteFlow.qml:191`, `:333`; `TransferFlow.qml:517` |
| 3. A failure is shown for six seconds | Closed | `RenameFlow.qml:247`, `:259`, `:372`; `DeleteFlow.qml:620` |
| 4. Enter agrees to the notice | Closed. Only the button passes `true` | `RenameFlow.qml:188`, `:319`, `:625`, `:728` |
| 5. New folder shows an old reason | Closed | `RenameFlow.qml:164`, `:643` |
| 6. New folder asks every time | Closed: once per session and reason, then the small notice | `RenameFlow.qml:321`, `:355-358` |
| 7. A dialog opens over the question | Closed | `DeleteFlow.qml:178-186`, `:280`; `TransferFlow.qml:180-186` |
| 8. The reason is lost | Closed in all three services | `mutation_service.cpp:436`; `copy_move_service.cpp:1983`; `file_operation_service.cpp:442` |
| 9. The companions stay faded | Closed | `RenameFlow.qml:585` |
| 10. The question goes and the copy starts again | Closed | `TransferFlow.qml:176` |
| 11. "Rename File" for a folder | Closed | `RenameFlow.qml:245`, `:272` |
| D1 to D4 | Closed by reading; D1 needs its pictures | `RenameFlow.qml:416-475`; `TransferFlow.qml:342-349`, `:710` |
| A second copy with the same reason | Closed: no notice | `TransferFlow.qml:73`, `:130`, `:142` |
| Gaps in the tests, 10 s for an end of 5 s | Closed; that test allows 30 s | `operation_journal_ui_tests.cpp` |

## Design

Judged from the source. There is no picture of this head.

- **Good:** one component for all four notices, so they look and read the same. At 540x360 with 200 % text the item and the destination stand above the part that scrolls, and the buttons below it. By the theme's sizes about four lines of the notice are left in paste and trash.
- **Good:** "Not moved yet." makes clear that nothing happened. The titles "Still renaming", "Still creating a folder" and "Close Glancelot?" say what is going on, and waiting is no longer the weaker button.
- **Merged notices:** the count, the first three names and "and 2 more" are clear, the next one is spoken by itself, and closing starts anew. The names are cut in the middle to 40 characters, not within a character. Two folders of the same name in different places read as the same name twice, which is acceptable.
- **Wording:** plain and consistent. Every string of the three flows and of the notice is in `translations/glancelot_en_XA.ts`, none is missing, unused or double (checked with a script). The older texts in `DeleteFlow.qml` that can't be translated are unchanged.

**Pictures still needed:** all four notices at 540x360 with 200 % text, also with a long name and a long destination; the three forms of the question about closing, one of them with a waiting line; the merged notice with three long names at 540x360 with 200 % text; the small notice after a copy; light, high contrast and en_XA; one on Windows with the graphics card.

## What was checked

| Subject | Result |
| --- | --- |
| Can the window always be closed? | Yes. A second close goes through when nothing runs, "Close anyway" is there at once for a rename or folder, and after 5 s for the rest |
| Does anything run that wasn't agreed to? | Only 3 |
| Asked twice | No. A new folder that was agreed to runs again by itself, once |
| Stale answers | Right. Plans are compared by id, and an older offer can't reach a newer dialog |
| The merge | Both sides are kept in `RenameFlow.qml`, `DeleteFlow.qml`, `Main.qml` and the catalog. The only thing that broke is the call of `tellLater` in 2. The frame's focus, Escape, held keys and scrolling are used as they are |
| Thread of the UI | Nothing new waits for a drive |
| QML by reading | No error found |
| Tests | Apart from 1 and 2, each new assertion can fail, and each should pass on correct code. One window except where a case closes it; no fixed sleep; deadlines of 10 s or more; only folders that the test made |

**Not tested:** 3 to 8.

## Unverified

Everything that needs a build: the compiler, all tests, the sizes at 540x360, Windows, and a real screen reader. The fail-before evidence is still to come, as the handoff says. That such a call with too few arguments fails (2) and that the lower dialog gets the keys (4) are known from Qt, not tried here.

## To approve

1 and 2, then a build and a Linux run of `operation_journal_ui`, `operation_journal_service`, `lasting_notice_ui`, `asset_group_ui`, `b1_followup_ui` and `dialog_frame_ui`. 3 is small and belongs in the same round. The others can follow, or be declined in the handoff.

## Follow-up, head `23853b44`

**Verdict: APPROVED, by reading. Points 3 and 6 still need a short look by a new reviewer before `fresh-review` is posted** (see "Not mechanical"). Nothing blocks. Nothing was built or run here either.

Reviewed: `git diff 49897d5d d3d8c89a`. The merge of PR 125 after it (`07b037ba`) has no resolution by hand, and `23853b44` changes only the handoff.

| Point | Now | Where, and the test |
| --- | --- | --- |
| 1. The helper `invoke` | Closed | `operation_journal_ui_tests.cpp`: it has the default, and calls without an argument |
| 2. Two calls with too few arguments | Closed | `executeRename` gets `true`, `tellLater` all three. The script finds no other such call |
| 3. Cancel while files are counted | Closed | `copy_move_service.cpp:2042` ends the batch as a cancelled one; `cancelWhileCountingIsAnAnswerToo` |
| 4. The keyboard behind the question | Closed for all four places | `focusIn` in `RenameFlow.qml`, `focusWaits` in `DeleteFlow.qml`; `theQuestionKeepsTheFocus` |
| 5. The notice was spoken twice | Closed | `saySoon` in `RenameFlow.qml`; `theNoticeIsSpokenOnce` |
| 6. A paste that is being checked | Closed | `stillChecking` and `onActiveChanged` in `TransferFlow.qml`; `closingWaitsForAPasteThatIsBeingChecked` |
| 7. The emptied paste dialog | Closed | `stopAndClose` in `TransferFlow.qml`; `stopAndCloseLeavesAnOpenDialogAlone` |
| 8. The question grows | Closed | `sayNew` in `TransferFlow.qml`; `nothingOpensOverTheQuestion` |

The finding that was sent to the lead is closed too.

**The two behaviours that go further:**

- **A cut stays cut for every paste that was cancelled before its first item.** Right in every case that was followed. A file that was stopped or a folder that was moved in part leaves a row in the results, so the cut is spent then, as before. A newer cut or copy isn't replaced.
- **The question turns into the one about a copy or move.** No message is lost and the window can always be closed. While the paste is checked there is "Close anyway". After the change there is "Stop and close", and "Close anyway" if stopping takes 5 s. The change counts as new buttons, so the rest of a double-click doesn't stop anything. A move that has to ask first is marked as waiting before the question goes, so the window stays and asks. When the copy ends by itself, the window stays, as it does after any copy.

**One rare case is left; nothing has to be done about it.** A paste dialog says that it is still checking, a trash batch runs, "Stop and close" is pressed, and the window stays because the trash failed. If the check ends only after that and there is nothing to ask, the paste then runs. It was asked for, and the dialog with Cancel is on screen until then.

**Calls and QML:** no error found. The catalog has every string of the flows once, with the two new ones, and none is unused. The new tests hold the copy on its worker, not on the thread of the UI, have no fixed sleep, wait up to 10 s, and use only their own folders. By reading, each can fail.

**Not mechanical:** 3 and 6 change how a batch ends and what the closing question does. AGENTS.md asks for a new reviewer for such a fix. That look can be limited to `copy_move_service.cpp:2042-2046` and, in `TransferFlow.qml`, `stillChecking`, `offerAgain`, `stopAndClose`, `onActiveChanged`, `onTransferPlanReady` and `onBatchFinished`.

**Unverified:** the compiler, all tests, Windows, the pictures and a real screen reader. The build, the Linux run of the six programs above, `copy_move` and `restart_report`, and the changes Y53 to Y62 of the handoff are still to come. The only conflict with `main` is in `docs/WORK-QUEUE.yaml`.
