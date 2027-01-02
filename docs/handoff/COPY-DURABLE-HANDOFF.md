# COPY-DURABLE handoff: a copy counts once the drive has it

A copy is recorded as done, reported as finished and counted as reason enough to remove its original only once its contents and its name are on the drive. This holds with and without a journal. The journal is still not switched on in the app (`install()` comes with part 3 of B2-SLIM-B).

| | |
| --- | --- |
| Branch, PR | `claude/copy-durable`, PR 126 |
| Exact base | `main` at `5bcb9bdf`, merged in with `2d4a7cd5`. Before that `b5ad5d48`, the tip of PR 106, which is on `main` now |
| To see only this packet | `git diff 5bcb9bdf HEAD` |
| Reviewed so far | round 1 at `fafb106d` (`docs/verification/COPY-DURABLE-REVIEW.md` on `claude/review-copy-durable`): changes required. Round 2 at `5511fe1c` (`COPY-DURABLE-REVIEW-R2.md` on `claude/review-copy-durable-r2`): approved. Round 3 at `846db7cb` (`COPY-DURABLE-REVIEW-R3.md` on `claude/review-copy-durable-r3`): approved by reading. Round 4 at `e95a04f3` (`COPY-DURABLE-REVIEW-R4.md` on `claude/review-copy-durable-r4`): approved by reading. Rounds 5 and 6 at `80f9ff88` (`COPY-DURABLE-REVIEW-R5.md` on `claude/review-copy-durable-r5`): changes required. Rounds 7 and 8 at `c6f6aabd` (`COPY-DURABLE-REVIEW-R6.md` on `claude/review-copy-durable-r6`): changes required, by reading. Rounds 9 and 10 at `82164c66` (`COPY-DURABLE-REVIEW-R7.md` on `claude/review-copy-durable-r7`): approved by reading, for a head that builds and passes |
| Round 11 | approved by reading at `65bf2ecf` (`B2-SLIM-B3-LAST-FIXES-REVIEW.md` on `claude/review-b2-slim-b3-last`) |
| Still to review | the merge of `main`, `2d4a7cd5`: its hand-resolved places are listed below |

## Where this stands on December 31, 2026

- **Rounds 4 to 8 are built and tested on Linux,** see point 4. **Rounds 9 to 11 were written without a compiler;** their first run is under point 4 too. The numbers for the flush step were calculated, not measured.
- **Rounds 2 to 11 have never been built or run on Windows.**
- **Next steps, in this order:** (1) a reader for the merge of `main`; (2) the run with one fix taken away at a time, for rounds 2 to 11, and its rows in point 1; (3) the same programs on Windows; (4) the pull request becomes ready, then the full gate.

## The merge of `main` (December 31, 2026)

`main` at `5bcb9bdf` brought DIALOG-FRAME, LONG-PATHS and the integration batches 14 to 17. These places were resolved by hand; everything else merged by itself and was read against `main`:

| Place | Resolution |
| --- | --- |
| `src/app/copy_move_service.cpp`, `processItem` | Both stay: first `main`'s check of the names (`proven`), then this packet's "nothing is moved into such a folder". "File first, then folder" and its comment are `main`'s, unchanged |
| the same file, `recordAhead` | Both sides had added the same check of the names. One is left, `main`'s, with a longer comment |
| `ui/RenameFlow.qml`, New folder | The progress line is in the body of the new dialog frame, and the buttons are in its `actions`, with this packet's texts and states |
| `ui/TransferFlow.qml`, results | The list, its footer and its rows are `main`'s. The line about unconfirmed copies moved from above the list into the list's header, below the outcome. It is also part of the dialog's message, so a screen reader hears it when the dialog opens |
| `tests/asset_group_ui_tests.cpp`, the same line | Looks for it in the message and in the header, not for a separate announcement |
| `translations/glancelot_en_XA.ts` | Both new entries |
| `docs/WORK-QUEUE.yaml` | `main`'s, except this packet's own row |
| root `CMakeLists.txt` | The include line for `cmake/LastingNoticeTests.cmake`, granted by the lead for this merge |

## What changed

- **Order:** write the contents, flush them, give the file its name, flush the name, record the outcome, report the item. The name is flushed by flushing the file again on Windows, and its folder elsewhere. New folders of a planned copy follow the same rule. Copies, "Keep both", replacing copies and in-place writes through `replaceInPlace` share the code.
- **Large files are flushed on the way,** first after 1 MB, then after what the drive takes in within about a tenth of a second (between 1 and 32 MB), or longer where every flush has a high cost of its own (round 4). So the progress doesn't run ahead of a slow drive, and Cancel doesn't wait for a whole file. A cancelled copy isn't flushed.
- **When the drive reports an error,** the item fails with "Could not save the copy to disk. Source preserved." and the new file is removed again while the original is proven to be there. After a replace the new file stays and the item is reported as unconfirmed. `replaceInPlace` then leaves the held original where it is.
- **When the drive has no such command,** as some network drives, a copy counts as done, because no error was reported, and one notice says so. A move stops there and keeps the originals that aren't moved yet.
- **A name that Windows can't keep apart from another** (`notes` and `notes.`) is refused for that item only. With a journal it stopped the whole transfer.
- **The path rules for recording also hold for reading.** A record with a line that breaks one counts as damaged, and no file of it is touched.
- **Recovery** marks a partial also when the target's name can't be read, or when the record can't be opened for writing. It also marks one on a file system that counts no names (link count 0).

## Round 2: what the review asked for

| Finding | What was done |
| --- | --- |
| 1 (blocking) | A new folder is asked about by the same rule as a file. A move goes on only when the drive confirmed it |
| 2 | `holdAndReplace` keeps the first answer and returns the worse of the two |
| 3 | Not changed, see "For B2-UNDO" |
| 4 | A new folder that isn't saved is removed again, if this item made it and it is empty |
| 5 | `removeName` refuses only more than one name |
| 6 | Stricter checks of records: see "Damaged and cut records" in the contract |
| 7 | A move stops at the first "can't tell" and says that copying works. A copy there says once that the drive can't confirm it |
| 8 | The amount between two flushes follows the measured speed (changed again in round 3) |
| 9, 10 | The contract says for which file systems the sentence holds, and notes the folders made outside of a plan |

Recovery now also saves its results before it goes on.

## Round 3: the notes of the second review

| Note | What was done |
| --- | --- |
| 1, Cancel on slow drives | The step starts at 1 MB and is about 0.1 s of the measured speed. Each file's last flush is measured too, and the next file goes on with the result. It grows only after a whole step; a short end of a file doesn't count, because most of its time is what any flush takes. At a steady 1 MB/s Cancel waits about a second. After a sudden slowdown one flush can take longer. Round 4 changed the step again; see there for how long |
| 1, closing during such a flush | `closingWhileTheDriveDoesNotAnswer`: closing gives up after five seconds and the program ends. The item has no result, the original is there, and the next start removes the unfinished copy, or reports both files when the copy was finished |
| 2, an item that couldn't be checked | In the contract. A copy is done, with the small notice. In a move only that item fails, its original stays, and the message says that it can be tried again (lead decision, December 26, 2026) |
| 3, recovery on Windows | A file that can't be opened counts as "can't tell". For a folder there is nothing to ask |
| 4, recovery settles by place | Fixed in PR 129 (`b7e0686e`), not built yet |
| 5 | Done |
| 6 | Not changed: no service writes in place yet. **For the packet that does:** `holdAndReplace` has to flush the folder after it put the original back |
| Missing tests 1 to 5 | Added. 6 is in PR 129. 7, the order of the system calls with `strace`, is open |

The small notice now says "Copied, but Glancelot couldn't confirm that every file is saved", which is true in both cases.

## Round 4: the findings of the third review

| Finding | What was done |
| --- | --- |
| 1, copies slow where a flush has a high cost of its own | `FlushStep` replaces `nextFlushBytes`. It compares two flushes of different sizes and so tells that cost from the drive's rate. See the table below |
| 2, the message for a whole copy that stays | `CopyNotChecked`: the copy is complete, wasn't checked and couldn't be removed; where it is; the original is unchanged |
| 3, files below 1 MB | They count from 256 KB on. Such a flush at most halves the step, so one uneven answer doesn't decide it |
| 4, a folder that can be written but not read | **Open.** A move still copies each file there and takes it back. It needs a decision per folder instead of per file, which is more than a few lines. Nothing is lost; it only costs time |
| 5, the contract on closing | Corrected |
| 6, notes | The Windows row without a hook is gone. `aSavedCopyInUseSaysSo` is the Windows test for recovery. The comment in `ui/Main.qml` is corrected |

Also in this round:

- **New folder confirms the folder's name.** It runs on a worker (`startCreateFolder`), so the window goes on. After 0.4 s the dialog says that it is still creating the folder. An error is shown where it was before, and Create tries again. If the dialog was closed, an error comes as a notice.
- **A move also confirms the name of the folder that everything goes into,** once per transfer.
- **The notice about unconfirmed copies stays visible:** when the list of results opens, it is the first line in it, and no notice is sent. Without a list it is a notice, as before.

Speed on a drive that writes 100 MB/s, for 1 GB, and the longest single flush. **Calculated with a model of the drive, not measured:**

| Cost of any flush | Steps of 0.5 s (round 2) | Steps of 0.1 s (round 3) | Now | Longest flush now |
| --- | --- | --- | --- | --- |
| 2 ms | 99 MB/s | 98 MB/s | 98 MB/s | 0.2 s |
| 20 ms | 94 MB/s | 80 MB/s | 89 MB/s | 0.3 s |
| 50 ms | 86 MB/s | 50 MB/s | 81 MB/s | 0.4 s |
| 100 ms | 76 MB/s | 9 MB/s | 73 MB/s | 0.4 s |
| 0, at 2 MB/s | | | 2 MB/s | 1.0 s |
| 100 ms, at 2 MB/s | | | 1.7 MB/s | 0.6 s |

When a drive becomes many times slower in the middle of a file, one flush takes that much longer, once; the next ones take half a second. In the model that one took 4 to 6 seconds from 60 to 3 MB/s, and up to about 11 seconds from 100 to 3 MB/s where a flush costs 100 ms. The limit is a step of 32 MB. The lead accepts this without a smaller limit (December 29, 2026).

## Round 5: the notes of the fourth review

| Note | What was done |
| --- | --- |
| 1, the longest flush | Corrected above |
| 2, a failure behind the next dialog | A failure of a New folder dialog that was closed is said once no dialog is open |
| 3, the waiting state blinks | `folderWaiting` changes last |
| 4, screen readers | The waiting state, the error and the line about unconfirmed copies are announced |
| 5, the failure's words | "The folder “Trip” wasn't created. The drive reported an error." If it couldn't be removed again, the text says that it is there and may not be saved |
| 6, the contract | Says that Windows has no call for the folder's name |
| 7, closing the window while a folder is created | Not changed: the end of the program can then wait up to 5 seconds for the drive, without asking first |
| 8, two missing tests | "one uneven flush" in `aDriveThatBecomesSlowGetsSmallSteps`, and `aSecondNewFolderWaitsForTheFirst` |

Also in this round:

- **A move stops when a folder can't be confirmed because the drive reports an error.** The rest is `Cancelled`, and an empty new folder is removed. A copy goes on with the next item.
- **The name of the folder that a move goes into** is also confirmed when the destination was reached through a link, and for a moved folder without files.
- **The plain notice about unconfirmed copies stays until it is closed** (lead decision, December 29, 2026). It has a close button that Tab reaches in every view. A short notice may show in between; then the text comes back. While a transfer runs, the notice is above its progress. If both don't fit, it waits for the end of that.

## Round 6: the lead's answers to round 5 (December 29, 2026)

- **What a stopped move didn't try has a reason and a text of its own,** `FolderNotSaved`: "It wasn't moved, because the destination folder couldn't be saved to the disk. The original is unchanged." Only a move stops this way. The item that met the error keeps its own text.
- **Recovery follows the same rule:** after an error for a folder, nothing more in it is settled. Round 7 changed for how long.

## Round 7: the fifth review (December 29, 2026)

| Finding | What was done |
| --- | --- |
| With the lead | **An error for a folder counts until the program is started again,** for every part of the program (lead decision). The contract has the rule. The code is `isInUnsavedFolder` and `askAboutFolder` in `copy_safety.hpp`; copies, moves, New folder, in-place writes, recovery, putting back and saving a kept copy all use it |
| 1, Escape | On "Close this message" it closes the notice and does nothing else |
| 2, the bar at the top | The notice stays below it in every case. If it doesn't fit between the bar and the progress, it waits for the end of the transfer |
| 3, a folder that can't be opened | That is never an error of the drive now. For the folder that a file goes into, only that item fails (`NotConfirmed`). For the folder above that, the move stops with a reason of its own, `FolderNotChecked`, unless we aren't allowed to open it |
| 4, a folder that was moved in part | Its line says why the rest wasn't moved: an error, a drive that can't confirm, or a folder that couldn't be checked |
| 5, New folder that couldn't be removed again | Uses the notice that stays |
| 6, spoken twice | By reading: our code announces each of these texts once. `keepNotice`, New folder's error, its progress and the line in the results are announced and also have the role `AlertMessage`; `showNotice` relies on the role alone. Whether a screen reader reads the role as well can only be heard, so nothing is changed |

Also in this round: a second notice that stays doesn't replace the first one. The last two are shown together. The notice has a right-to-left row.

## Round 8: the first runs on Linux (December 29, 2026)

| What | Cause | What was done |
| --- | --- | --- |
| `aNoticeThatAsksForSomethingStays(view-preview)` failed | A fault of the app, also on `main`: without the filmstrip, Tab on the photo did nothing. A handler for one key takes the key unless it says otherwise | Tab goes on. By reading, the same in the folder's address field when it has no suggestion; fixed too |
| `aNoticeThatStaysLeavesTheProgressFree`, `aSecondNewFolderWaitsForTheFirst` failed | A fault of the tests: `QTRY_VERIFY` asks its condition once more after it was true, and the condition took a permit from a semaphore | It waits until a permit is there, and takes it afterwards |
| `afterAnErrorNothingIsSettledInThisRun` ("something else", two rows) failed with 2 instead of 0 | **The test was wrong, not the count.** Its hook reports an error for the first question. In these two rows nothing had asked before the next start, so that start got the error, and it rightly settled nothing | The hook is taken away before the next start |
| `afterAnErrorItsFolderWaits(originals to put back, two operations)` failed | The test took the order of the two operations for granted | It doesn't depend on the order any more |

- **An original in a folder that waits gets its own name back at once** (lead decision, December 29, 2026), beside the other name it is kept under. Nothing is settled, and it keeps both names until the next start. Where the drive has no second names, and for a folder, it waits for the next start.
- **"Put back" knows a file that has both names.** It said that the name is taken. Now it says that the file has its name again and that the drive reported an error, or it removes the other name once the first one is confirmed.
- **The list of kept files doesn't call it an older copy.** A file with both names is listed as one that the next start looks at, without an action.
- **Windows: a read-only file can lose one of two names.** The attribute stays as it is. Before, the second name stayed there and was reported.
- **The text for what a stopped move didn't try** now also says that copying works and that Glancelot has to be restarted before anything can be moved there.
- **The tests of the notice have a program of their own,** `lasting_notice_ui`, with one window for all cases, because `asset_group_ui` came close to 200 seconds. **For the lead:** `include(cmake/LastingNoticeTests.cmake) # COPY-DURABLE` beside `AssetGroupTests` in the root `CMakeLists.txt`.

Lessons for the list of red runs: a condition inside `QTRY_*` must not change anything, because it is asked again. A hook that fails "the first" question also fails it in a later part of the test, if nothing asked before. A handler such as `Keys.onTabPressed` takes the key; where it does nothing, it has to set `event.accepted = false`.

## Round 9: the sixth review (December 30, 2026)

| Finding | What was done |
| --- | --- |
| With the lead | The rules for a folder with an earlier error also hold for in-place writes, for a file with two names and for a further New folder (lead decisions). The contract has them, with the two exceptions for an original that moves in one step |
| 1, another drive at the same place | The path counts only while the same volume is there. The volume number was read already, so this costs no further call |
| 2, a full disk | It stays remembered (lead decision). The texts of a move, of a copy and of New folder say to free some space if the drive is full, and to restart |
| 3, a quick Tab in the address field | Left as it is (lead decision) |
| 4, "An older copy" | The report says that the file also has another name, which couldn't be removed, and that the next start tries again |
| 5, Windows and an error of a copied file | Remembered for the file's folder, for a new copy and for a replace |
| 6, a third notice | Notices that stay are shown one after the other, the oldest first. Each is spoken when it comes, and again when it is its turn. A key that is held down closes only one |

## Round 10: what the parts on top of this one asked for (December 30, 2026)

- **A folder that was moved or copied in part says so, also when the journal stopped it:** `Incomplete: NotRecorded: ...`. Before, it was reported with the reason alone. If nothing of the folder was moved or copied, the new empty folder goes again, as after an error of the drive, and only the reason is reported.
- **Put back has an answer of its own, `Code::Unconfirmed`,** for a file that has its name again when that isn't settled: the drive reported an error for the name, or the other name can't be removed. Before, both were `Unwritable`, the answer for a place that can't be written to. The public header has the new value at the end of the list.

## Round 11: the seventh review (December 30, 2026)

| Finding | What was done |
| --- | --- |
| With the lead | Stricter checks before one of two names goes, before a held file goes to the trash, and before a saved copy is reported. The contract has them |
| 1, "could not be put back" for a file that has its name | It says that the file also has another name, which couldn't be removed, as for one that had both names before |
| 2, a third exception | The contract names it: without second names, and for a folder |
| 3, many notices to close | Those that differ only in a name share one, with a count and the first three names (lead decision). So far that is the one about New folder. Each new folder is still spoken by itself |
| 4, the first reason stays | An error of the drive that comes later takes the place of a milder reason, in the notice and in the results |
| 5, a held Space key | It acts once, like Enter and Escape |
| 6, the handoff | Corrected |

After the first run of round 11: at a photo, Space did nothing on "Close this message", because Space is also the shortcut for playing an animation there. The button takes the key now (`pressesNotice` in `ui/DeleteFlow.qml`). **For the lead:** by reading, the same goes for the buttons of the top bar at a photo, also on `main`. `UiButton` could take the key for all of them; that is a change of its own.

### For B2-UNDO (finding 3 of round 1)

Overwrite isn't offered in 1.0. Before it is, `replaceFileAtomically` has to return the `Saved` answer instead of a text, because three routes need it:

- `inPlace()` turns `CannotTell` and `NotAsked` into plain success. `NotAsked` is also the answer for a folder that had an error before. A move must keep its original in both cases, and a copy must say it.
- A move on one drive that replaces a file ignores the text in `replaceError` and reports success.
- On Windows the old file is deleted even when the flush of the new name failed. It should stay, as in `replaceInPlace`. That changes the Windows rows "name, replace" of `aCopyThatTheDriveDidNotSaveIsNeverDone` and needs a message of its own, because two files are there then.

## Round 12: the source in the record (January 1, 2027)

Branch `claude/copy-claim`, cut from `lead/integrate-24` at `41504d5ee8bc1507925566c451b720ee9c62b307`. It answers point A1 of `BATCH-24-FIXES-REVIEW-R3.md` (on `claude/review-batch-24-r3`) and some of its notes.

| Point | What was done |
| --- | --- |
| A1 | The record of a copy takes its source from the first look, never from a later one. One value, `copied` in `copy_move_service.cpp`, is used by all three places that record a copy: before its temporary file is made, when its name is taken, and when a whole copy is kept under another name. A record made ahead that names another file is replaced before the temporary file is made. For a link, and when it isn't sure that the first look and the open file are one, the record has only the path |
| A2 | `originalAt`, without a change time: a source that can't be read again counts as another file, as in the other branch. No test of its own: it needs a file that disappears between two system calls |
| A3 | Not done: it takes a second way to save a closed copy, with a test of its own |
| A4 | Not done: one word in the code, but it also decides which copies stay, so it needs its own tests |
| A5 | Not done: nothing to correct without a better way to know such drives |
| A6 | The branch is gone |
| C1 | The comment says which processes a test watches, and which not |
| C2 | `theMainThreadsWarningFailsATest` in `window_slots`: a program of its own fails on a warning of the main thread, and passes on one of another thread |

**Looked at for the same question** (which file does this record or this check describe): `recordAhead`; the rename on one drive, which makes no temporary file; new folders; Keep both, and Skip when the name is taken late; Overwrite, which isn't recorded; merging, which only Overwrite does; the trash, whose records take the confirmed snapshot; rename; sidecars, which recovery judges by content; undo, which doesn't exist yet; every use of `untouched`, `matches` and `isOriginal` in recovery and in Discard; the sweep after 24 hours. Only the places in the table had to change.

**Tests,** all in `operation_journal_service` except the last:

| Test | On `41504d5e` with only the tests | Here |
| --- | --- | --- |
| `aCopyThatIsToBeCheckedStays`, the four rows with "late" (they existed) | red at the last comparison | green |
| `aCopyThatNeedsAnotherNameSurvivesAnyCrash(replaced)`: the name is taken, ended at every step after that | red | green |
| the same, `(replaced, not saved)`: a copy that is kept | red | green |
| the same, `(there)`: the control. The source is unchanged, and no temporary file is left | green | green |
| `theRecordNamesTheFileThatWasCopied`: three rows, on Windows only "recorded ahead, replaced, and back again" | red | green |
| `theMainThreadsWarningFailsATest` in `window_slots` | green. Red in its first row when the header passes nothing on | green |

These are expectations from reading. The runs on the test machines are queued for the tip, and the lead reads their logs.

**Decisions taken:** a copy of a link that is cut short by a crash now stays and is reported, where it was removed before. *Alternative:* record the link and what it leads to; the format has no place for that. A record made ahead is compared with the first look, which costs nothing while they agree, and one more line in the journal when they don't.

**Files:** `src/app/copy_move_service.cpp`, `tests/operation_journal_service_tests.cpp`, `tests/window_slot_tests.cpp`, `tests/main_thread_warnings.hpp`, `docs/contracts/OPERATION-JOURNAL.md` and this page. No texts of the window changed.

## Pre-handoff checklist

**1. Fail-before evidence.** One place changed at a time, rebuilt, the tests of this packet run, the source restored. **These rows are from round 1. For rounds 2 to 10 there are none yet,** except the failed rows of round 8, which failed on the code before it. The table after this one lists what to run.

| Change | Tests that failed |
| --- | --- |
| W1: contents flushed only for moves | `aCopyIsOnTheDriveBeforeItCounts`, `aCopyThatTheDriveDidNotSaveIsNeverDone`, `aLargeFileIsSavedOnTheWay` |
| W2, W3: a failed flush of the name, or of the folder, is ignored | `aCopyThatTheDriveDidNotSaveIsNeverDone` |
| W4: a replace whose name wasn't flushed counts as done | `aCopyThatTheDriveDidNotSaveIsNeverDone` |
| W5: a move trusts a drive without the command | `aDriveThatCannotConfirmASave` |
| W6: a copy fails there | `aDriveThatCannotConfirmASave` |
| W7, W8: no flush on the way, or its error is ignored | `aLargeFileIsSavedOnTheWay` |
| W9: a cancelled copy is flushed too | `aCancelledCopyIsOnlySavedToKeepIt` (added after this change had passed all tests) |
| W10: the state from before the read-only mark | `aCopyThatTheDriveDidNotSaveIsNeverDone` |
| W11: a kept copy isn't flushed | **Not shown yet.** It passed the older tests. The row "it is kept" was written for it and passes on the unchanged code; the change itself belongs to the open run |
| W12: one refused name stops the folder | `oneRefusedNameDoesNotStopTheFolder` |
| Y1, Y2: a partial isn't marked when the target, or the record, can't be used | `aPartialIsMarkedWhateverElseCannotBeRead` |
| Y3: an original that is away is settled for good | `anOriginalThatWasAwayIsLookedAtAgain` |
| No path rules when reading (the code before that commit) | all 9 rows of `aRecordThatBreaksTheRulesIsDamaged` that change a path; the two unchanged rows pass |

`oneLineThatBreaksTheRulesIsEnough` hasn't been run in either form.

**To run for rounds 2 to 11,** each with the test that should fail. `oneLineThatBreaksTheRulesIsEnough` belongs to the last row of the table above:

| Change | Test |
| --- | --- |
| A new folder is asked about, and the answer ignored | `aMoveNeedsTheNewFolderConfirmed` |
| A move accepts "can't tell" for the name | `aMoveNeedsItsNameConfirmed` |
| `replaceInPlace` removes what it held after an error | `anInPlaceWriteThatWasNotSavedKeepsWhatItHeld` |
| The notice comes with every copy | `aDriveThatCannotConfirmASave` |
| A move goes on after "can't tell" | `aMoveStopsWhereNothingCanBeConfirmed` |
| An empty new folder stays after a stop, or after an error | `aFolderThatCannotBeConfirmedLeavesNothing`, `aNewFolderThatWasNotSavedGoesAgain` |
| Each of the path rules for reading, left out by itself | `aRecordThatBreaksTheRulesIsDamaged` |
| Links on the way are followed | `aLinkedFolderIsNotFollowed` |
| An error is ignored when a file is put back, by recovery or by the person | `aFilePutBackIsSettledOnceItIsSaved`, `whatTheUserPutsBackIsSettledOnceItIsSaved` |
| A saved copy never says that it wasn't confirmed | `aSavedCopyThatIsNotConfirmedSaysSo` |
| The journal ignores an error of its own folder, at the start or for a kept copy | `aRecordIsOnTheDiskBeforeAnythingStarts` |
| The dialog shows the notice as a list | `aCopyThatTheDriveCannotConfirmIsSaidOnce` |
| The last flush of a file isn't measured; the step starts anew with every file | `theStepGoesOnFromFileToFile` |
| No notice for a copy that couldn't be checked; a move stops there, or removes the original | `aCopyThatCannotBeChecked` |
| The reason isn't passed on at the end | `aMoveThatStopsInTheMiddleOfAFolder` |
| The answer for a new folder is ignored, or the folder stays | `aNewFolderCountsOnceItIsSaved` |
| A folder that was there before is removed as well | `aFolderThatWasThereBeforeStays` |
| Round 4: the cost of a flush counts as writing; a whole step is never doubled to compare | `aDriveIsNeitherSlowedNorWaitedFor` |
| Files below 1 MB don't count; a flush of 2 KB counts | `aDriveThatBecomesSlowGetsSmallSteps` |
| The name of a move's folder isn't confirmed, or its error is ignored | `aMoveSavesTheNameOfItsFolder` |
| New folder doesn't use the worker | `aNewFolderIsCreatedOnAWorker` |
| The results don't have the line, or the notice is sent as well | `whatCannotBeConfirmedIsSaidInTheResults` |
| The dialog doesn't know `CopyNotChecked` | `whatCouldNotBeCheckedIsSaid(whole copy left, unchecked)` |
| Round 5: a move goes on after an error for a folder, or an empty new folder stays then | `anErrorInTheFolderEndsAMove`, `aMoveSavesTheNameOfItsFolder`, `aFolderThatCannotBeConfirmedLeavesNothing` |
| A link's own folder is asked about; a folder without files doesn't ask | `aMoveSavesTheNameOfItsFolder` |
| One uneven flush decides the step | `aDriveThatBecomesSlowGetsSmallSteps(one uneven flush)` |
| Nobody is told that a new folder couldn't be removed | `aNewFolderCountsOnceItIsSaved`, `aNewFolderIsCreatedOnAWorker` |
| The notice goes like the others; its close button isn't in the Tab order of the Both view | `aNoticeThatAsksForSomethingStays` |
| The notice covers the progress; it shows where it doesn't fit | `aNoticeThatStaysLeavesTheProgressFree` |
| The failure is said behind the next dialog; the waiting state blinks | `aSecondNewFolderWaitsForTheFirst` |
| Nothing is announced | `aNewFolderIsCreatedOnAWorker`, `whatCannotBeConfirmedIsSaidInTheResults`, `aNoticeThatAsksForSomethingStays` |
| Round 6: recovery settles something in a folder after an error | `afterAnErrorItsFolderWaits` |
| Round 7: a part of the program doesn't remember an error for a folder, or doesn't look | `afterAnErrorNothingIsMovedThere`, `afterAnErrorNothingIsSettledInThisRun` |
| Folders below don't count, or a link hides the folder | `afterAnErrorNothingIsMovedThere` |
| A file that has its name again is settled without asking | `aFileThatHasItsNameAgainIsSettledOnceItIsSaved` |
| A folder that can't be opened counts as an error, is remembered, or doesn't stop the move | `aFolderThatCannotBeOpenedIsNoErrorOfTheDrive` |
| Two ask about one folder at the same time; there is no limit | `aFolderIsAskedAboutByOneAtATime`, `thereIsALimitForTheFolders` |
| A folder is known only by its path, or only by its number | `aFolderIsKnownByItsNumberAndItsPath` |
| A folder that was moved in part gives no reason | `aMoveThatStopsInTheMiddleOfAFolder`, `whatCouldNotBeCheckedIsSaid` |
| Escape does something else, or nothing; the second notice replaces the first | `escapeClosesTheNoticeOnly` |
| The notice covers the bar at the top | `aNoticeThatStaysLeavesTheProgressFree` |
| A new folder that couldn't be removed uses the short notice | `aNewFolderIsCreatedOnAWorker` |
| What wasn't tried has the text of a removed copy | `anErrorInTheFolderEndsAMove`, `aMoveSavesTheNameOfItsFolder` |
| The dialog doesn't know `FolderNotSaved` | `whatCouldNotBeCheckedIsSaid(not tried after an error)` |
| Round 8: Tab does nothing on the photo without the filmstrip, or in the address field without a suggestion | `aNoticeThatAsksForSomethingStays` |
| An original in a folder that waits is moved there, or doesn't get its name beside the other one | `afterAnErrorItsFolderWaits`, `afterAnErrorNothingIsSettledInThisRun` |
| "Put back" takes the file's own second name for another file, or removes a name before the first one is confirmed | `afterAnErrorNothingIsSettledInThisRun` |
| The list of kept files takes a file with both names for two versions | `afterAnErrorNothingIsSettledInThisRun` |
| Round 9: one of the three conditions of `inPlaceBeside` is left out | `anInPlaceWriteThatWasNotSavedKeepsWhatItHeld` |
| Round 10: a folder that the journal stopped gives only the reason, or keeps its empty new folder | `aFolderSaysWhyItStopped` |
| Round 10: Put back answers `Unwritable` after an error of the drive | `whatTheUserPutsBackIsSettledOnceItIsSaved`, `afterAnErrorNothingIsSettledInThisRun` |
| Round 10: Put back answers `Unwritable` when the other name stays | `aSecondNameThatCannotBeRemovedIsNoOlderCopy` |
| One of the second comparisons of two names is left out | `aNameThatIsTakenWhileTheDriveSavesItStays`, `anUnfinishedCopyStaysWhenItsNameIsTaken` |
| `trashBackup` doesn't ask whether the file has two names | `afterAnErrorNothingIsSettledInThisRun` |
| The notice about copies doesn't know the reason | `afterAnErrorNothingIsMovedThere`, `afterAnErrorTheNoticeSaysWhatToDo` |
| Nobody is told that a new folder couldn't be confirmed | `aNewFolderCountsOnceItIsSaved`, `aNewFolderIsCreatedOnAWorker`, `aSecondNewFolderWaitsForTheFirst` |
| Another drive at the same place counts as the same folder | `aFolderOfAnotherDriveIsAnotherFolder` |
| A second name that can't be removed is called an older copy | `aSecondNameThatCannotBeRemovedIsNoOlderCopy` |
| A later notice replaces an earlier one; a held key closes several | `escapeClosesTheNoticeOnly` |
| Round 11: a milder reason stays, or an error for a copy isn't noted | `anErrorReplacesAMilderReason`, `whatCannotBeConfirmedIsSaidInTheResults` |
| Round 11: a name goes without proof that both are one file | `bothNamesStayWithoutProof` (POSIX) |
| Round 11: a file without a number gets a second name | `volumeWithoutFileIndex` (POSIX) |
| Round 11: a file that has its name again "could not be put back" | `aSecondNameThatCannotBeRemovedIsNoOlderCopy(this start gave it its own name back)` (POSIX) |
| Round 11: a saved copy counts although its name is taken, or can't be checked | `aSavedCopyWhoseNameIsTakenIsNoSuccess` |
| Round 11: a held file goes to the trash while its folder can't be read | `heldFileGoesToTheGivenTrash` |
| Round 11: each new folder has a notice of its own; a held Space key closes several | `noticesOfOneKindShareOne`, `aHeldSpaceClosesOne` |
| Round 11: Space doesn't press the close button at a photo | `aHeldSpaceClosesOne(at a photo)` |
| Windows only: a new file at a name that is free again isn't checked | `anInPlaceWriteThatWasNotSavedKeepsWhatItHeld(the original is gone, …)` |
| Windows only: an error for a copied file isn't remembered | `afterAnErrorNothingIsMovedThere(a move with an error for the file, …)`, `anInPlaceWriteThatWasNotSavedKeepsWhatItHeld(the new file has an error)` |
| Windows only: a read-only file keeps its second name | `afterAnErrorItsFolderWaits(read-only originals to put back)` |
| Windows only: the service doesn't send it | `aWholeCopyThatCannotBeChecked` |
| Windows only: recovery takes a file in use for saved | `aSavedCopyInUseSaysSo` |

**2. Grant check.** `git diff --name-only b5ad5d48 HEAD`: `docs/contracts/OPERATION-JOURNAL.md`, `src/app/copy_move_service.cpp`, `src/app/copy_safety.hpp`, `src/app/mutation_journal.{cpp,hpp}`, `src/app/operation_journal.cpp`, `src/app/operation_journal_{format,reconcile}.cpp`, `src/app/operation_journal_internal.hpp`, four test files, this document, and the wording of the packet's own queue row. All belong to B2-SLIM-B or were granted with this packet. Round 2 adds `ui/TransferFlow.qml` (two reasons and one notice, from the lead's answer to finding 7), its three entries in `translations/glancelot_en_XA.ts`, `tests/asset_group_ui_tests.cpp` and `tests/path_writes_tests.cpp`. Round 3 adds `src/app/mutation_service.cpp`, a file of B2-SLIM-B. Round 4 adds `ui/RenameFlow.qml`, `tests/asset_group_tests.cpp` and `tests/operation_journal_tests.cpp`, and `ui/Main.qml`: the comment the lead asked for, and one line that shows RenameFlow's notice, as for the other dialogs. Round 5 adds `ui/DeleteFlow.qml`, granted for the notice, and more of `ui/Main.qml`. **Granted by the lead on December 29, 2026:** the call of `keepNotice(text, kind)`, a function of its own in `ui/DeleteFlow.qml`, and in `ui/Main.qml` the settings `noticeFloor`, `ownTabOrder` and `onNoticeLeft` and the functions for Tab and Shift+Tab in the Both view. Round 6 adds no file. Round 7 changes the line of `ui/Main.qml` that shows RenameFlow's notice, asked for with finding 5, and adds no file. Round 8 adds `tests/lasting_notice_ui_tests.cpp` and `cmake/LastingNoticeTests.cmake`, asked for by the lead. Round 9 adds no file. **Outside of the grants, one line each, for the Tab key that the first run found:** the photo's handler in `ui/Main.qml` and the address field in `ui/FolderTree.qml`. The merge of `main` adds the include line for that program to the root `CMakeLists.txt`, granted by the lead. Round 10 changes one shared header, `include/glancelot/operation_journal.hpp`: one value and two comments, asked for by the lead. Round 11 adds no file.

**3. Exact base.** `main` at `5bcb9bdf`. The work up to `65bf2ecf` was done on `b5ad5d48`, the tip of PR 106.

**4. Tests.** Round 5 changes the notice and the Tab order of the Both view, so these programs belong to a run of it as well: `failed_open_ui`, `stack_confirm_ui`, `b1_followup_opened_ui` and `folder_grid`.

On the Linux test machine (Ubuntu 24.04, GCC, Release, off screen), round 2 at `f27cf334`:

```text
file_operation_service, mutation, copy_move, copy_safety, operation_journal (17.9 s), translation_coverage_ui,
asset_group, asset_group_ui (66.0 s), distinct_names, path_writes, meta_roles: passed
operation_journal_service: 1 row failed, aCopyThatTheDriveDidNotSaveIsNeverDone(folder, moving replace)
```

Round 3 at `a7fd96f8`:

```text
operation_journal 19.1 s, operation_journal_service 43.5 s, asset_group 13.4 s, asset_group_ui 67.8 s, translation_coverage_ui 20.5 s,
file_operation_service, copy_move, copy_safety, mutation, path_writes, distinct_names: passed (11 of 11)
```

`meta_roles`, the twelfth program, last passed at `f27cf334`; round 3 doesn't touch what it tests.

Rounds 4 to 6 at `80f9ff88` and round 7 at `98afb480`, each with 16 programs, three at a time:

```text
operation_journal_service 46 and 49 s, asset_group 12 s, translation_coverage_ui 21 s, stack_confirm_ui 112 s, b1_followup_opened_ui 72 s,
failed_open_ui 190 s, folder_grid 203 s (alone), meta_roles 16 s, file_operation_service, copy_move, copy_safety, mutation, path_writes,
distinct_names: passed at both
operation_journal: passed at 80f9ff88 (19 s); 3 rows failed at 98afb480 (20 s)
asset_group_ui: the same 4 rows failed at both (165 and 193 s)
```

Round 8 at `fe32a4fe`, the programs it changes. The include line of the new program came from a patch, together with lines that only print:

```text
operation_journal 27.9 s, operation_journal_service 57.3 s, path_writes 0.1 s, asset_group_ui 83.2 s, lasting_notice_ui 3.6 s: passed (5 of 5)
```

`asset_group_ui` took 193 s before the tests of the notice moved, with other programs beside it. The rest of the 16 programs hasn't run at round 8. `7b7f810d` changes how a file with both names is listed; there operation_journal (32.94 s), operation_journal_service (62.94 s) and path_writes passed again. The commits after that change only documents.

`c6f6aabd` changes only documents since then. These three programs ran there once more, one after the other:

```text
operation_journal 208 passed, 0 failed, 8 skipped (23.9 s); lasting_notice_ui 10 passed (4.5 s); asset_group_ui 92 passed (118.6 s)
```

Rounds 9 to 11, with everything that is stacked on them, at `26d86531` (Ubuntu 24.04, off screen, three programs at a time): all programs of this packet passed except `lasting_notice_ui` (11 passed, 3 failed). Two causes:

- `escapeClosesTheNoticeOnly` (both rows) and `aHeldSpaceClosesOne`: a fault of the tests. A change of the view gives the photos the keyboard a moment later, and the test had already put it on the button. Lesson: let the window finish what a command began before the test sets the focus.
- The same cause hid the fault with Space at a photo, which `restart_report_ui` of PR 129 found. It is described under round 11.

Both are corrected after that run.

Skipped on Linux: in `operation_journal_service` the rows of `aLeftoverIsADayOld` (5), `aNameThatEndsInADotIsLeftAlone` (1) and `aProgramThatHasTheCopyOpen` (8); `oneRefusedNameDoesNotStopTheFolder` and the rows "name, …" exist only on Windows. `aWholeCopyThatCannotBeChecked` exists only on Windows, and `aSavedCopyInUseSaysSo` (`operation_journal`) skips itself elsewhere. The rows "through a link" of `aMoveSavesTheNameOfItsFolder` and `afterAnErrorNothingIsMovedThere` exist only on POSIX, and `aFolderThatCannotBeOpenedIsNoErrorOfTheDrive` skips itself on Windows. `aCopyThatCannotBeChecked` exists only on POSIX and skips itself for root, as in the Docker image. `distinct_names` runs only the cases about how such a name is written.

About `f27cf334`: that row was a fault of the test: its hook was meant to fail only the first replace, and failed the second one too. Fixed in `915fd268`, where the program passes (30.3 s).

Round 1 on Windows (MSVC, Release, off screen, targeted), one small step before its code tip. **Rounds 2 to 11 haven't been built or run on Windows.** Rows that only Windows can prove: those named "Windows only" in point 1.

```text
mutation                    11 passed, 0 failed, 0 skipped
file_operation_service       9 passed, 0 failed, 3 skipped
copy_move                   27 passed, 0 failed, 1 skipped
copy_safety                 11 passed, 0 failed, 1 skipped
operation_journal          187 passed, 0 failed, 1 skipped
operation_journal_service  122 passed, 0 failed, 1 skipped
asset_group                228 passed, 0 failed, 2 skipped
```

**5. Measured** with 1,000 files of 60 KB and 20 files of 8 MB on this PC's SSD, five rounds in turns, median per file. The PC was in use, so read them as orders of magnitude.

| | Before | After |
| --- | --- | --- |
| 60 KB, with a journal | 4.9 ms (2.9 to 7.4) | 10.3 ms (5.4 to 13.1) |
| 60 KB, without | 4.7 ms (2.6 to 5.8) | 7.9 ms (5.0 to 12.3) |
| 8 MB, with a journal | 15 ms (9 to 16) | 39 ms (23 to 81) |
| 8 MB, without | 17 ms (12 to 31) | 45 ms (19 to 61) |

An earlier, quieter run of the first version gave 2.06 and 3.65 ms for 60 KB with a journal. **Open:** the time per file is measured on the test machines later.

## Decisions taken

1. **One file at a time, no flush workers.** Measured without the rest of the service: 60 KB files took 3.23 ms with both flushes, 2.06 ms with two workers and 2.09 ms with four. 8 MB files took 51 ms, 61 ms and 52 ms. The gain for small files is about a second per thousand, and it would need an order between workers, results and Cancel. *Alternative:* two workers, later, behind the same functions.
2. **A copy to a drive without a flush command is done.** *Alternative:* fail it; then nothing could be copied to such a drive.
3. **A move there stops and keeps the originals,** since no copy can be confirmed (lead decision). The copy is removed again.
4. **A rename on one drive isn't flushed.** After a power cut the file has its old name or its new one.
5. **The other backup of a finished Overwrite is still removed** when only the name's flush failed. Overwrite isn't offered in the app.
6. **When recovery puts a file back and the drive can't tell,** it goes on. Otherwise nothing could ever be put back on such a drive. Only an error stops it.
7. **A file or folder that can't be opened to ask for the flush** isn't the same as a drive without the command. The item fails as unconfirmed, and the move goes on with the next one.
8. **A partial isn't marked while the lock of its operation can't be taken,** because then it can't be told whether the operation is still running.
9. **A flush step takes about 0.1 s, and longer only where a flush costs much by itself:** twice that cost is added, up to a second in all. To see the cost, every fourth whole step is doubled, unless it took more than half a second. *Alternatives:* 0.5 s for every drive, which is simpler, but Cancel then waits that long everywhere, and a drive that suddenly becomes slow holds it longer; or 0.1 s for every drive, which made some drives many times slower.
10. **For the folder above the destination, no permission to open it doesn't count.** That folder isn't ours. Anything else that keeps us from asking stops the move (round 7).
11. **The line about unconfirmed copies scrolls with the list,** so that Close stays in the window at 540x360.
12. **The notice that stays has a function of its own,** `keepNotice`, instead of a third argument of `showNotice`. Tests call `showNotice` with two arguments, and Qt finds a function of a component only by its exact number of them.
13. **The close button is also there under a short notice** and closes what is on screen, so it never disappears while it has the keyboard.
14. **After an error for any folder a move stops,** not only for the folder above the destination. *Alternative:* only for that one.
15. **What a stopped move didn't try** has a text of its own (lead decision, December 29, 2026).
16. **After an error in recovery every item of that folder waits,** also one that had nothing to ask the drive. An original gets its name back meanwhile, if it can have two (round 8). *Alternative:* only those that ask.
17. **A copy into a folder that had an error asks again,** and the best answer is then "couldn't be confirmed", with the notice. *Alternative:* no question at all; then a second error would go unnoticed.
18. **The rule for moves holds for a rename on one drive too,** and for each item by itself: items for another folder go on.
19. **A folder is known by its number on the drive and by its path.** Some file systems give a folder a new number. *Alternative:* the number alone. Round 9: the path counts only while the same volume is there, or when the volume can't be read.
20. **The texts about a full drive are the same for every error:** "free some space if the drive is full, then restart Glancelot". *Alternative:* a reason of its own for a full drive; but the drive can also fill up later, and its first error may name another cause.
21. **On Windows, not being allowed to open the new file for writing counts like a folder that we may not open.** It is read-only then, and that is so every time. A file that another program has open is different: what was held stays.
22. **The notices that stay are shown one at a time,** without a number of how many wait. *Alternative:* all together; that wouldn't fit at 540x360 with 200 % text.
23. **Notices share one only when they differ in nothing but a name** (round 11). `joinNotice` is a function of its own, for the reason in decision 12, and gets the common text from the one who sends it. *Alternative:* also failures with different reasons; their reasons would be lost.

## Unverified

- **The flush step on real drives.** Its numbers come from the model. Worth measuring: an SSD, a hard disk, a USB stick and a network drive, each with one file of 1 GB.
- **The new texts, the notice that stays and the waiting state of New folder** haven't been looked at on a screen, nor heard with a screen reader.

- **Still to run on Windows,** when its test machine is ready: all twelve programs of point 4, and the times above. The Windows rows of the tests ("name, …") have never run since round 1. `copy_move` needs `GLANCELOT_CROSS_VOLUME_DIR` for `testOverwriteMoveCrossVolume`.
- **Linux:** what flushing the folder costs there isn't measured. The order of the flushes is checked through the fault hook, not with `strace`.
- **Real slow or odd drives:** USB sticks, and network drives without a flush command. Tests simulate both through the fault hook.
- **A real power cut.** The kill tests end the program, not the PC.
- **Link count 0:** no such file system here; checked by reading.

## Open questions for the lead

- `src/core/selection_export.cpp` writes path lists with its own code and without a flush. Out of this packet; no photo is involved.
- Folders that are created outside of a plan (missing parents of a typed destination) aren't flushed on their own.
