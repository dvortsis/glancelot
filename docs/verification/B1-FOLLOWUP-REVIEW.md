# B1-FOLLOWUP review: CHANGES REQUIRED

For the lead and the implementer. Fresh reviewer (Claude Opus); implemented none of this.

- **PR:** [#59](https://github.com/dvortsis/glancelot/pull/59)
- **Base:** `ca629621b4d5cde734a5555188e9851068851627`
- **Reviewed code:** `057bb96e7685dcec53a8599ad1e18e08580a0b74`
- **PR head:** `1da99763e26f9ea638f88c2cffa1f24bf2eb16c6` (adds only the handoff and evidence)

Three things must change: a wrong target in the Both view, two closing protections that no test covers, and a destructive menu row that loses its destination at large text. The closing and rename behaviour itself held up in every case I ran.

## Must fix

### 1. In the Both view, a command can act on a photo the preview isn't showing

`ui/Main.qml:527`. When the preview has the keys, `actionTarget()` takes `viewer.filePath`. But the preview follows the grid's cursor and shows `previewSubject`. If the cursor is on a folder or a file that can't be previewed, `viewer.filePath` is still the photo opened before it. Cut and copy ask nothing, so the wrong file moves without a word.

Steps, with real keys:

1. Open a folder with `notes.txt`, a subfolder and photos. Choose Both.
2. In the grid, move the cursor to `p2.png`, then to `notes.txt`. The preview shows "notes.txt. Glancelot can't preview this file type", and only `notes.txt` is selected.
3. Press Tab. The focus ring goes to the preview, which still shows `notes.txt`.
4. Press Ctrl+X and paste in another folder. **`p2.png` is moved.**

Output of my probe (temporary test, not committed; wrapped lines joined):

```text
combined(unsupported) grid focus  previewState= unsupported | preview shows= notes.txt | viewer.filePath= p2.png | gridScope= true
combined(unsupported) target with grid focus: notes.txt
combined(unsupported) after Tab   previewState= unsupported | preview shows= notes.txt | viewer.filePath= p2.png | gridScope= false
combined(unsupported) target after Tab: p2.png
combined(unsupported) Ctrl+X marked: QList(<dir>/p2.png)
combined(unsupported) F2 renames: p2.png
combined(unsupported) Delete asks about: p2.png
combined(unsupported) after paste elsewhere, moved there: QList(p2.png)
```

- With the cursor on the subfolder, the paste also moved `p2.png`.
- It also happens for a moment on an ordinary photo: right after the cursor moves to `p3.png`, before it opens, the preview says it is loading `p3.png` and the target is `p2.png`.
- Delete and rename name `p2.png` in their dialog. That is the only warning.
- By reading, this is new: the base used the grid's cursor item here for all four commands.

**Fix:** while the preview has the keys, the target must be what the preview shows (`previewSubject`), or nothing. "Nothing" must not fall through to the grid on line 529, which can be a whole multi-selection while the preview shows one item. Add a test for a folder, an unsupported file and a photo that hasn't opened yet, and one with several tiles selected. Check Ctrl+Delete and the canvas menu's row too (`ui/DeleteFlow.qml:148`, `ui/Main.qml:1455`): by reading, they use `viewer.filePath` in the same state.

### 2. Two closing protections have no test

**Stopping a Recycle Bin batch.** `ui/TransferFlow.qml:208`. With `trashFlow.stopRunning()` removed, `closingDuringARecycleBinBatchAsksFirst` still passes: its fake Recycle Bin accepts every file and the test never counts them. The product code is right today (my probe: 5 files, stopped during the first, 1 handled). Count the files the fake is asked for.

**Pressing X twice.** In `mayClose()`, letting a second close through while the question is open breaks no test, and the window would then close mid-batch without an answer. The product code refuses it (by reading). Call `close()` again while the question is open and check that the window stays.

### 3. The destructive row loses its destination at large text

`ui/Main.qml:1414` and `ui/FolderTree.qml:821` fix the menu at 368, while the text and the key hint grow. The queue row and the comment in `ui/CommandMenuItem.qml` promise that verb and destination always show, and they don't. Canvas menu, 60-character name:

| Text size | English | en_XA |
| --- | --- | --- |
| 100% | whole; name shortened | whole; name shortened |
| 125% | whole, but the name is only "…" | cut off by 1 pixel; name only "…" |
| 150% | cut off (249 needed, 191 available) | cut off (263 needed, 191 available) |
| 175% | cut off (291 needed, 169 available) | cut off (307 needed, 169 available) |
| 200% | "Move “…” to…" (333 needed, 158 available) | cut off (351 needed, 158 available) |

Let the width grow with `Theme.textScale`, within the window, or drop the key hint or wrap when space is short. Test at 200%. The screen-reader text is whole at every size.

## Notes, not blocking

- **Tests that miss a change** (table below): a failed Recycle Bin item after Stop, restoring a minimized window, the fallback when the focused pane has nothing, and a name containing `%2`.
- `destroyingTheServiceMidCopyLeavesNoPartialFile` passes even if the copy loop ignores Cancel, because the slowed 4 MB copy finishes inside the 5-second wait. A larger file or a time check would catch it.
- `ui/TransferFlow.qml` `mayClose()`: a maximized window that was minimized comes back at normal size, because `showNormal()` is used (by reading).
- With the tree in use, running "Cut selected files" from command search cuts the open photo, not the tree's folder. The base did the same (by reading).
- Photo view, slow load: `viewer.filePath` changes before the picture does (`viewer_controller.cpp:1586`), so cut takes the incoming photo. Older behaviour, by reading.
- `validateName()` returns before `isFolder` for a name it refuses, so a Linux folder called `a:b` is titled "Rename File".

## What held up

**Closing**

| Case | Result |
| --- | --- |
| Close button path, `close()` again, Escape or "Keep running" | The window stays and the batch runs on (author's tests; Escape by reading) |
| Quit event with a detached tree pane | Refused; the question shows; the pane stays detached |
| Move of 6 files as if across drives, stopped midway | 2 moved, 4 in place, none in both or neither, all bytes intact |
| Copy or move of one file, stopped | No partial file; original intact |
| Recycle Bin batch of 5, stopped | The first item finishes; the other 4 aren't touched |
| Batch ends while the question is open | The question goes; the window stays |
| Worker that never answers | "Close anyway" after 5 seconds; the destructor returns within 5 more |

- The worker uses only `Private`, which is released, not freed, when the wait runs out. Results go through `relay`, and `owner` is a `QPointer` read on the service's thread. I found no use of freed memory. Freeing the state instead hangs the test, so that is covered.
- After "Close anyway" an unfinished copy can remain. The dialog says so. The original is removed only after its copy is checked.
- Sign-out: not run. By reading, a refused close should hold it up until the user answers, or Windows ends the app; then a partial copy can remain and originals stay.

**The plan can't change between the question and the action** (by reading). `DeleteFlow` shows one captured summary, `confirm(id)` accepts only that plan and only once, and the batch runs from it.

**Rename (Windows):** a read-only file with a sidecar (the sidecar keeps its name), a 255-character name on a path over 260 characters, and case-only renames of a file, that long name and a folder with a dot all worked. A name taken after the check is never replaced. Failed rollback names the file as it is now.

**Menu names:** `<b>x</b>`, `%1 %2 $& $1.png`, `R&D.png`, Hebrew, and a name with a right-to-left override are drawn as plain text with verb and destination in place. No Hebrew font was loaded, so letter shapes weren't checked.

**`src/app/copy_safety.hpp`:** needed and harmless. One optional last argument; callers that don't pass it behave as before. Without it the real reason can't reach the dialog.

**No fixed sleeps** without `// sleep-ok:`.

## Mutations

Each changes one thing, runs the matching tests in `b1_followup_ui_tests`, and is put back.

| Change | Result |
| --- | --- |
| "Keep running" not focused | caught |
| Transfer not cancelled by "Stop and close" | caught |
| Rename allowed again after it stopped halfway | caught |
| Worker state freed instead of released | caught (hangs; stopped after 300 s) |
| Case-only rename without the second route | caught |
| Recycle Bin batch not stopped | **survives** (item 2) |
| Recycle Bin failure not shown before closing | survives |
| Second close while asking goes through | **survives** (item 2) |
| Minimized window not restored | survives |
| No fallback to the other pane | survives |
| Name filled in with plain `replace` | survives |
| Copy loop ignores Cancel | survives |
| Case-only condition dropped | survives; the identity check beside it still protects the other file |

## Test runs

Windows 11, MSVC 2022, Qt 6.8.3, offscreen, software renderer, performance cores, in a build slot:

```text
b1_followup_ui_tests  23 passed, 0 failed, 0 skipped, 59379ms
copy_move_tests       27 passed, 0 failed, 1 skipped, 2021ms
mutation_tests        11 passed, 0 failed, 0 skipped, 150ms
copy_safety_tests     11 passed, 0 failed, 1 skipped, 1063ms
```

Hosted CI on the head (run 51184689441) is green: `guard`, `viewer`, `linux-viewer`, both `core` jobs, `fuzz-smoke`, `ci-ok`. `guard` is no longer red.

## Overlap

- **PR 7 (`07b660c`) and PR 58 (`82696e3`):** `git merge-tree` reports no conflict. PR 7's part of `ui/Main.qml` is the status bar.
- **PR 55 (`9ff5ffc`):** a real conflict in `ui/DeleteFlow.qml`, in the `delete-selection` handler. Keep this PR's `actionTarget()` lines and add PR 55's `"info"` argument to both notices. PR 55's side uses `gridPane` and `treePane`, which this PR removes. PR 55 also changes `previewState` and `previewSubject`, which the fix for item 1 will use, so check that fix again after the merge.

## Unverified

- A real sign-out, a real drive that stops answering, a real second volume and the real Recycle Bin.
- Linux: read only; I rely on the author's run and hosted CI.
- Alt+F4 and the title bar with a real window manager, and a real minimized window.
- Quit or close with a reference or presentation window open; only a detached tree pane was run.
- Targets after a failed open.
- Targets with the grid or preview detached, in details view, in the filmstrip and while rows move: read, not run. There is no compare view with its own selection.
- `folder_grid`, `input_ui`, `asset_group_ui` and the other UI suites weren't run here; hosted CI ran them.
