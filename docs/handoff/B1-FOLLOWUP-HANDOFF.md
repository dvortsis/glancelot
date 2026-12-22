# B1-FOLLOWUP handoff: targets, closing during a batch, safe rename

Written for the lead and the fresh reviewer. Implementer: a local Claude subagent.

- **Branch and PR:** `claude/b1-followup`, [#59](https://github.com/dvortsis/glancelot/pull/59).
- **Exact base:** `ca629621b4d5cde734a5555188e9851068851627` (batch 4, now in `main`). `main` was not merged in; GitHub reports no conflict.
- **Code tip:** `057bb96`. Later commits are only this handoff and its evidence.

## What changed

| Item | Result |
| --- | --- |
| F-113, targets | `actionTarget()` in `ui/Main.qml` is the one rule for delete, rename, cut and copy. The tree's folder comes first when the tree has the keys. Then it is the grid's selection if the grid has the keys, otherwise the open photo. If that pane has nothing, the other is used. With a drive selected in the tree, the commands do nothing |
| Destructive menu rows | `ui/CommandMenuItem.qml` has `pattern`, `targetName` and `destination`. Only the name is shortened, in its middle. `CommandMenuItem.Rule` is the separator. Done in the canvas and folder-row menus; the folder-row menu went from 232 to 368 wide |
| F-114, closing | Closing during a copy, move or Recycle Bin batch asks first, with "Keep running" focused. "Stop and close" stops with the window still open, then closes it. If stopping left something to report, the results are shown instead. If the batch ends by itself, the question goes away and the window stays |
| F-114, the service | `~CopyMoveService` cancels and waits for its worker, so an unfinished copy is removed |
| F-116, rename | Every step uses the no-replace rename. The dialog gives the system's reason, such as "It's open in another app". If a case-only rename can't be finished or undone, the message names the temporary name and the folder, and stays until the dialog closes |
| F-128 | The rename dialog asks the service whether the item is a folder, instead of looking for a dot |
| `FakeTrash::asked` | Now behind a mutex in `tests/asset_group_ui_tests.cpp` |

Captures: [the canvas menu](../verification/B1-FOLLOWUP/canvas-menu.png), [the question](../verification/B1-FOLLOWUP/close-question.png), [a drive that doesn't answer](../verification/B1-FOLLOWUP/close-anyway.png).

## The worst wait

- **The window doesn't freeze while a batch stops.** Stopping happens with the window open and the dialog showing "Stopping...".
- A cancel is seen at the next 64 KB chunk. One flush to disk, or one very large folder listing, can't be interrupted.
- After 5 seconds without an answer the dialog offers "Close anyway".
- **After "Close anyway", the destructor waits at most 5 seconds for the transfer worker.** The transfer planner, Recycle Bin and rename services each have their own existing 5-second limit, which adds up only if they are stuck too.
- If the limit is reached, the worker's state is left behind on purpose. An unfinished or unchecked copy can then stay at the destination. The original is not removed before its copy is complete.

## For B2-SLIM-B

Most of the `copy_move_service.cpp` diff is mechanical. The batch worker used `self->d->`, and now uses a captured `state` pointer to the same `Private`, so it stays valid if the service gives up waiting. Results reach the service through `state->relay`, which lives on the service's thread. The batch runs in its own pool with the default thread count, so concurrency is as before. Copy, verify, replace and delete logic is unchanged.

## Not in this PR

- **MENU-TARGET's:** a right-click on empty grid space, three selected tiles, and the grid menu's destructive row and separator. `ui/PhotoGrid.qml` and `menuName()` in `ui/Main.qml` are untouched; `menuName()` can go once the grid row uses `pattern`.
- `copy-path`, `copy-file` and `reveal-in-file-manager` (`ui/PhotoGrid.qml`) and `export-selection` (`exportFlow` in `ui/Main.qml`) keep their own older target rules, so they can still differ from the photo in view.

## Fail-before

[fail-before.txt](../verification/B1-FOLLOWUP/fail-before.txt): 17 UI changes, 6 service changes and 3 Linux-only changes, each caught, plus the new tests against the base.

- `theGridsSelectionIsTheTargetWhileTheGridHasTheKeys` guards behaviour the base already had. The `photo-first` change shows that it can fail.
- The `other-item-not-checked` change first survived on Linux: the file was moved aside and put back. The test now checks that it is never moved.
- The `FakeTrash` lock has no failing run. The race follows from the code: the worker appends while the test reads. No thread sanitizer was run.

## Grant check

`git diff --name-only ca62962..057bb96`: 14 files. Two are outside the row's list:

- `src/app/copy_safety.hpp`: one optional `osError` parameter on `renameNoReplace`. It is internal, and without it the real reason can't be reported.
- `tests/asset_group_ui_tests.cpp`: item 5 of the lead's brief.

`translations/glancelot_en_XA.ts` is regenerated (792 messages, 16 new). `ui/TransferHud.qml` didn't need a change. `scripts/ci/pr_guard.py --base origin/main`: 0 errors.

## ctest

Windows 11, MSVC 2022, Qt 6.8.3, offscreen, on the performance cores, in a build slot (the last two under the gate lock):

```text
mutation ................ Passed    0.15 sec   11 passed
copy_move ............... Passed    1.43 sec   27 passed, 1 skipped
copy_safety ............. Passed    0.73 sec   11 passed, 1 skipped
asset_group ............. Passed   16.96 sec   228 passed, 2 skipped
asset_group_ui .......... Passed  120.74 sec   70 passed
command_handlers_ui ..... Passed   48.11 sec   35 passed
literal_text_ui ......... Passed   11.94 sec   79 passed
translation_coverage_ui . Passed   25.84 sec   10 passed
layout_presets_ui ....... Passed   36.50 sec   15 passed, 1 skipped
folder_grid ............. Passed  359.53 sec   74 passed, 4 skipped
input_ui ................ Passed   97.61 sec   35 passed, 1 skipped
b1_followup_ui .......... Passed   60.59 sec   23 passed
```

Linux (Ubuntu in WSL, Qt 6.8.3, offscreen):

```text
mutation ................ Passed    0.47 sec   11 passed
copy_move ............... Passed    1.22 sec   23 passed, 5 skipped
copy_safety ............. Passed    0.74 sec   10 passed, 2 skipped
asset_group ............. Passed   10.94 sec   211 passed, 13 skipped
asset_group_ui .......... Passed   44.28 sec   70 passed
b1_followup_ui .......... Passed   21.85 sec   26 passed
```

The suites other than `b1_followup_ui` ran before the last two commits, which change only `tests/b1_followup_ui_tests.cpp`.

## Decisions taken

- **"Stop and close" keeps the window until the batch has stopped.** Closing at once would leave the user no way to see a failed clean-up.
- **A batch that ends by itself doesn't close the window.** The user didn't choose to close.
- **Cut and copy act on the tree's folder when the tree has the keys**, as delete and rename already did.
- **A direct rename is tried first.** The two-step rename is used only if the new name differs only in case and belongs to the item itself.
- **On Linux filesystems with no no-replace rename,** a file is renamed over an empty file of our own, created exclusively. A folder is refused with the reason.
- **A stuck worker is left behind after 5 seconds.** The alternative is a closed app that never exits.

## Open questions for the lead

- **The hosted `guard` is still red,** and my pushes didn't clear it. It uses the base commit in GitHub's event, which is still `98455c1`, so it counts batch 4 (12,324 lines). The other jobs run anyway.
- Should `export-selection` and the three commands in `ui/PhotoGrid.qml` move to `actionTarget()`, and in which packet?

## Unverified

- A real drive that stops answering: only a held worker was tested.
- Windows sign-out or shutdown during a batch. The close is refused while the question is open, which can delay sign-out.
- macOS.
- A blocked reason in the folder-row menu may still be shortened.

UI skills read before the QML changes: application-interface-design, layout-spacing and component-geometry.
