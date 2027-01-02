# B2-SLIM-B3 (b1) review: the journal notices in the file dialogs

**Verdict: CHANGES REQUIRED**

| | |
| --- | --- |
| PR, branch | 128, `claude/b2-slim-b3-flows` |
| Reviewed | head `04627004`: commits `d84c8b64`, `a5dfdca9`, `289aa86d`, `c870711e`, `19f58dbe`, `7e98fe6f`, and every hand resolution in the merges since `bd204de1` |
| Not reviewed | DIALOG-FRAME (approved separately), PR 125 and PR 126 themselves |
| Method | By reading, plus the pictures of an earlier Linux run (`211414ac`). Nothing was built or run for this review. The skills application-interface-design and design-review were used |
| Linux | The top of the stack (`e3b17a44`) passed all 30 programs, `operation_journal_ui` in 18.8 s. The three flow files and `mutation_service.cpp` are the same there; `mutation_journal.hpp` differs in one line and `Main.qml` in the parts for the restart report |

The core is right. Work runs on a worker, plans have ids and run once, a late result can't reach a newer dialog, a cut that didn't run comes back unless there is a newer one, and nothing that was refused by the journal runs before a second answer. What is missing is at the edges: what a person is told when the window closes, when the dialog is gone, or when they listen instead of look.

Two findings were sent to the lead. They count towards the verdict.

`install()` is called only by tests at this head, so nobody can meet the findings about the journal in the app yet. Finding 1 and the first half of finding 3 don't need the journal.

## Blocking

### 1. A rename that waits for an earlier one is dropped when the window closes, without a word

`ui/RenameFlow.qml:65` (`running`), `:183` and `:190` (`carryOnRename`), `ui/TransferFlow.qml:250` and `:284`.

Rename A runs on a slow drive and its dialog was closed. The person renames B, and the dialog says "Waiting to rename…". They close the window. The question names only A and says that Glancelot closes as soon as this is done. A ends well, and then:

- B's plan isn't there yet: nothing counts as running, and the window closes;
- B's plan brings up the notice, or is refused because the name is taken: `carryOnRename` stops, but doesn't set `endedBadly`, and the window closes.

B was never renamed, and nothing said so. With only B waiting for a slow plan, the window closes at once, without a question. New folder does better: a waiting one starts in the same step.

**Fix:** count `renameWaiting` and `folderWaiting` in `running`, name the waiting item in the question, and set `endedBadly` in both branches of `carryOnRename` that give up. A test for each branch.

### 2. The notice isn't announced, but the answer to it counts

`ui/RenameFlow.qml:183`, `:224`, `:308`; `ui/DeleteFlow.qml:160`; `ui/TransferFlow.qml:366`.

When a press brings up the notice in an open dialog, the focus moves to Cancel and nothing is announced. A screen reader says "Cancel, button". The notice is an `AlertMessage` and part of the dialog's description, but a description is read when the dialog opens, not when it changes. The packet announces the waiting state and the errors for this very reason. In Rename the notice comes up while the focus is in the name, and the next Enter then counts as agreement to a text that was never spoken.

**Fix:** announce the text whenever a notice appears or changes in an open dialog, in all four dialogs. Extend the tests that already listen for announcements. By reading; no screen reader was used.

### 3. A failure is shown for six seconds, also when it is the reason that the window stayed open

`ui/RenameFlow.qml:220`, `:232`, `:314`; `ui/DeleteFlow.qml:163`, `:559`.

A rename or new folder that fails after its dialog was closed is told in a notice that goes away after 6 seconds. It is the only word about it, it comes long after the action, and it can be about 40 words long. The worst case is made by this packet: the question promises that the window closes by itself, the person walks away, the rename fails, and later they find an open window with no explanation. `showNotice` doesn't announce its text either; `keepNotice` does.

Review R4 of COPY-DURABLE already called six seconds short for two sentences, and PR 126 has the lasting notice for this.

**Fix:** pass `keep` for these failures. That also announces them. The copy's small notice may stay short-lived, but its time should follow its length, and it should be announced.

## Important, not blocking alone

4. **Enter can agree to a notice that nobody had time to read.** `ui/RenameFlow.qml:175` takes the notice as read if it is on screen at the press. It appears 150 ms after the last letter, plus the probe. Who types a name and presses Enter a third of a second later has agreed. The decision of December 24 asks for "read the notice and agreed". Smallest way: ask the journal with the first plan too, when the dialog opens, so that the notice is there while the name is typed. The probe is now skipped for an unchanged name (`plan.executable` in `planRename`).
5. **New folder can show a reason that is no longer true.** `folderNotice` goes only when a folder was created (`RenameFlow.qml:303`). After the drive has room again, the dialog still opens with "The drive … is full" until a folder is created, and nothing asks the journal again. Rename does ask again.
6. **New folder needs two presses every time while the journal can't record.** The notice goes with each success, so the next folder starts without it. A move asks once per reason and session, although it touches originals and a new folder doesn't. Remember the agreed reason as `agreedMoveReason` does; together with 5, probe when the dialog opens.
7. **A dialog can open over another question.** `DeleteFlow.offerAgain` (`:161`) and `onTransferPlanReady` (`TransferFlow.qml:364`) open without looking whether the question about closing, or another dialog, is up. Example: a rename and a trash of one item run, the window is being closed, and the trash comes back. `TransferFlow.offerAgain` handles its own case; the others don't.
8. **The reason is lost when something newer was asked for.** `mutation_service.cpp:343` and `:436` then report only the first sentence, without the reason and what helps. `renameFinished` could carry `unrecordedText`.

## Minor

9. After a failed rename, the list of companions stays at half opacity, as if a new one were coming, until something is typed (`RenameFlow.qml:474`, because `renamePlanId` is 0).
10. If the question about closing is up when a copy can't be recorded, the question disappears and the copy starts again. The person has to close the window a second time.
11. A stopped rename that comes back has the title "Rename File" for a folder too, because the old path no longer exists when the dialog asks.

## Design

**Seen** (Linux, software renderer, `211414ac`): the unrecorded move at 1280x800; rename, new folder, move and trash at 540x360 with 200 % text, all dark. The sentence about "Show files kept after an interruption" in the first picture belongs to the next part, not to this head.

What the pictures show: the question comes first, the notice second, and there is one filled button. Cancel has a clear ring in new folder, move and trash; the name has it in rename. The buttons are whole and a bar shows that there is more.

- **D1, important. At 540x360 and 200 % the notice hides what is being decided.** In move and trash its five lines fill the whole body. Neither the item nor the destination is in sight while the person agrees. A line height of 1.4 on already doubled text causes much of it; rename and new folder don't have it and show the same text in about 70 % of the height. Use one component for all four notices, without the extra line height. That also ends the difference that the handoff names.
- **D2, minor.** When a press brought up the notice, nothing says that nothing has happened yet. "Glancelot can't record this change" with a warning sign reads like a failure. A short start such as "Not renamed yet." would settle it.
- **D3, minor.** In the question "Still working", waiting is the good answer, but "Close anyway" is the filled button. Make it an outline button there. "Still renaming" or "Still creating a folder" would say more than "Still working".
- **D4, polish.** The same notice has a warning sign in the dialogs and an information sign as a small notice. At 200 % the sign keeps its size and stands above the first line.
- **Wording:** plain, short, no blame, no promise of undo or history. For a full journal the text names no way out at this head; the next part adds it.
- **Reduced motion:** nothing new moves. The waiting sign is a still picture.
- **Long texts:** all strings of the three flows and of the contexts "Journal" and "Rename" that this part uses are in `translations/glancelot_en_XA.ts`, none unused (checked with a script). Several older texts in `DeleteFlow.qml` can't be translated at all; they were there before.

**Pictures still needed:** the waiting line and an error in rename and new folder; both forms of the question about closing; the small notice after a copy and after a late failure; light and high contrast; en_XA; large targets; one picture on Windows with the graphics card, to confirm that the stray file sign beside the buttons comes only from the software renderer.

## What was checked

| Point | Result |
| --- | --- |
| Refused before the start: does anything run anyway? | No, in rename, new folder, copy, move and trash. The service keeps the plan and offers it once |
| Asked twice | Move: once per reason. Rename and trash: in their own dialog. New folder: see 6 |
| Closing | Can always be answered. "Close anyway" is there at once for a rename or folder, after 5 s for the rest. For what gets lost see 1 and 3 |
| Stale plans and ids | Right. A source that changed since the plan is refused, an older preview is dropped, and the running item keeps its own path |
| Merges | `git show --remerge-diff` of all merges and a line comparison with both parents: nothing of DIALOG-FRAME, PR 126 or this part is lost or doubled. First focus, Escape, held Enter and Tab are the frame's. `DeleteFlow.qml` needed no hand resolution |
| Thread of the UI | Nothing new waits for a drive or the journal there. `validateTargetName` and `suggestNewFolderName` still look at the drive while typing and opening, as before this part |
| Tests | One window, except for the last cases, which close it; no fixed sleep; deadlines of 10 s or more; only folders that the test made |

**Gaps in the tests:** the blocking findings above; a second unrecorded copy in one session; rename and new folder at 540x360 aren't checked for the notice being in sight; no notice is checked for being announced. `closeAnywayEndsInTime` allows 10 s for an end that takes 5 s by design, which can fail on a busy machine.

## Handoff, grants and open points

- **Fail-before evidence is missing.** The handoff lists 33 changes and says "None yet". The checklist needs it before this can be done.
- **Grants.** The list in the handoff leaves out `tests/asset_group_ui_tests.cpp`, which the merges changed: one check of a real announcement became a check of the dialog's `message`. The queue row at this head names neither the three flows nor the catalog, `mutation_journal.hpp`, `cmake/OperationJournalTests.cmake`, `tests/b1_followup_ui_tests.cpp`, and gives `ui/Main.qml` only for one Loader. The handoff says that they are granted; the row should say it too.
- **Question for the lead:** line 5 and test 23 of the B2-slim decision say that a second paste in the same session shows no notice. Here every unrecorded copy shows it. The amendment of December 24 ("a copy keeps the small notice") can be read either way. Decide, and add the test.
- **Unverified:** everything on Windows, a real screen reader, the runs with deliberate faults, and this head built by itself.

## To approve

Findings 1 to 3 and the two that went to the lead, each with a test that fails without its fix. D1 is small and belongs in the same round. The rest can follow, or be declined in the handoff.
