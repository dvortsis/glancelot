# Review: the last fixes of the kept-files window

**APPROVED**, by reading only. PR 129, `claude/b2-slim-b3-report`, `git diff d33ca668 66fef92c49cb5c7e6d7a066eab56db3cdb780cbf`. The review before is `B2-STACK-MERGE-REVIEW.md` at `d33ca668`; both of its points are dealt with. Nothing was built or run, and this head has no run results yet. That is an open item for the lead: see "What the runs have to show".

## 1. `theNoticeFitsBesideAPanel`, the rows with the folder tree

**The change of the test is right, and it hides nothing.** The cause that the handoff names fits the code, but reading doesn't prove it for every row.

| Step | Where |
| --- | --- |
| Showing the tree queues its focus for the next turn of the event loop | `onTreeShown` in `ui/Main.qml`, `Qt.callLater(treePanel.focusList)` |
| The test could get to the key without such a turn: `QTRY_*` runs the event loop only when its condition is false at first | Qt 6.8.3, `QTRY_LOOP_IMPL` |
| `QTest::keyClick` runs the event loop after the press and again after the release | Qt 6.8.3, `simulateEvent` in `qtestkeyboard.h` |
| So the tree can take the focus while Space is down, and the release goes to the tree. "Show" never gets its click | |

- **The author's doubt is justified.** If a row pressed Down first, that key already gave the tree its turn, and the explanation doesn't hold for that row. It holds only where the text needed no scrolling. Which rows scrolled can't be told from the source.
- **Not a fault that a person meets, if this is the cause.** The tree takes the focus in the same turn in which it opens. A key would have to be down on "Show" at that moment, and the result would be one press without effect. Nothing is lost.
- **The new wait is sound.** The tree is hidden by default and no other case leaves it open, so each row really opens it. The check at the end is unchanged, and now always runs with the keyboard coming from the tree, which is the harder case.

## 2. The keyboard after closing

`focusBack()` has the rule that the Settings dialog had, word for word, so nothing changes there. The other dialogs keep `focusContent()`.

| Case | Result |
| --- | --- |
| The tree was closed or hidden meanwhile, also by focus mode or with the bars | `treePanel.visible` is false: photo or grid |
| The item in the tree is gone | The reference is empty: photo or grid |
| Another dialog is open | Nothing happens until it closes, as before |
| Grid, Both view, full screen | The last region decides, otherwise `focusContent()` as before |
| Loupe | It ends when a dialog opens, as before |
| The folder tree in a window of its own | See note 3 |

## 3. Move to Trash

- **Nothing can be deleted for good.** `trashBackup` goes through `executeDeletion`, whose only change to a file is the trash backend. The Windows backend compares the item once more and refuses whatever wouldn't go to the Recycle Bin.
- **The right file.** Name, kind, link, size, time and file number come from the look that the journal has just taken, and are compared again right before the move. Another file there gives "something has changed". Only a missing file number is read a second time. Where the drive has none at all, size and time decide, as for Delete. If the second look fails, the move is refused.
- **The record stays whenever the file stays.** Every result but "moved", and a "moved" after which something is still at the place, returns before anything is recorded.
- **Partial failures and a stopped shell operation** count as not moved. The shell shows no dialog that could be cancelled.
- **Words.** Each reason has its sentence, in the window and after it was closed, and none blames the person. `pathTooLong` rightly gives no advice: renaming a folder above would make the recorded place wrong. Two sentences can be inexact in rare cases, see notes 1 and 2.
- **Translations.** All 147 texts of `RestartReport.qml` are in the catalog once, none is unfinished, none is left over.
- `path_writes_tests.cpp`: the removed row belongs to a line that is gone.

## 4. Tests

| Test | Can it fail? |
| --- | --- |
| `moveToTrashChecksWhatDeleteChecks` | Yes: on the trash being asked, the code, the reason, the file and the row. The journal's own check for links doesn't answer first here, because the record names no destination |
| `aFolderGoesToTheTrashWhole` | Yes, but it guards what worked before, so it has no state without the fix in which it fails |
| `whatAnActionSays`, `whatIsSaidAfterTheWindowClosed`, the new rows | Yes: without the sentences they get the general one |
| `theKeyboardGoesBackToWhereItWas` | Yes: the two rows from the tree without `focusBack()`, and the row from the photo if it always chose the tree. The dialog closes without a transition, so the check doesn't see a state in between |

No fixed sleeps, deadlines of 10 s or more, and only files in the temporary folder of the test. The Windows row removes its long paths itself.

## Notes, none blocks

1. **The sentence for a link can be untrue** (`ui/RestartReport.qml:397`). The check also says no when a folder above can't be read. Delete's own text says both. Smallest fix: "because its folder can't be read, or is reached through a link".
2. **The sentence for `notChecked` can be about a file** (`ui/RestartReport.qml:399`). On Windows a path with "~" is asked for its long form, and the names that Glancelot gives kept files can have one (`.~gb….tmp`). If that can't be answered, a single file gets "not everything in it could be checked". Smallest fix: another sentence when the row is no folder, or one that fits both, such as "because its path couldn't be checked".
3. **The folder tree in a window of its own** (`ui/Main.qml:561`). The item gets the focus there, but that window isn't made active, so the main window can be left without a focused item. Settings has this already. Smallest fix: `focusDetachedPane("tree")` when the tree is detached.
4. **The reasons are found by their English words** (`src/app/restart_report.cpp:619`). Two of them exist as `kPathTooLong` and `kNotChecked` in `src/core/read_target.hpp`; using these would keep both sides together. Only `link` and `pathInsideTooLong` are tested through the real service. A changed message would give the general sentence, nothing worse.

## What the runs have to show

| Run | Supports point 1 | Speaks against it |
| --- | --- | --- |
| This head, `restart_report_ui` | The three tree rows pass, and so does `theKeyboardGoesBackToWhereItWas(from the folder tree, by the notice)` | A tree row still fails at its last check. Then the cause is in the product |
| The same without the new line | Each of the three fails at the last check with a message that begins with `closed` and ends in the folder tree (`folderTree`) | `opening` or `opened`, a focus outside of the tree, or the rows pass |

A tree row that had to scroll and still failed in this way needs another explanation than the one above.

## Not verified

- Anything by running, on Linux or Windows: this head has never been compiled.
- The row "a path in it is too long" runs on Windows only, the row for the link on Linux only.
- The real Recycle Bin, and a drive without file numbers.
- The fail-before runs Z64 to Z67 of the handoff.
