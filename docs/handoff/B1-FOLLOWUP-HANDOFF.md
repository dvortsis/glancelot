# B1-FOLLOWUP handoff: targets, closing during a batch, safe rename

Written for the lead and the fresh reviewer. Implementer: a local Claude subagent.

- **Branch and PR:** `claude/b1-followup`, [#59](https://github.com/dvortsis/glancelot/pull/59).
- **Exact base:** `ca629621b4d5cde734a5555188e9851068851627` (batch 4, now in `main`). `main` was not merged in; GitHub reports no conflict.
- **Code tip:** `2d19762`. Later commits are only this handoff and its evidence.
- **Reviewed:** `057bb96` (CHANGES REQUIRED). **Fix range:** `1da9976..2d19762`, described in the next section.

## Review fix round

| Review item | Result |
| --- | --- |
| 1. Wrong target | A command acts on what the focused pane shows, or on nothing. There is no fallback to another pane. The preview's item is `previewItem` in `ui/Main.qml`, built from `previewState` and `previewSubject`, which the preview itself draws from. Ctrl+Delete and the canvas menu's row use it too, and the row is disabled when it is empty. A previewed folder is treated as the grid treats one selected folder |
| 2. Closing tests | The Recycle Bin test counts the files the fake was asked for. A second close while the question is open is tested for copy, move and Recycle Bin |
| 3. Large text | Verb and destination stay in full. The menu grows with its widest row up to the window's width, then the row wraps. Tested at 100 to 200% in windows 1180 and 540 pixels wide ([capture at 200%](../verification/B1-FOLLOWUP/canvas-menu-200.png)) |
| 4. Surviving mutations | Seven have a test that fails, listed below. The eighth, "no fallback to the other pane", is now the rule, and putting a fallback back fails a test |

**The target table** (`tests/b1_followup_targets_ui_tests.cpp`) runs delete, rename, cut and copy, by command and by key:

- Grid, details view, Both view with each pane focused, Both view with everything selected, detached grid and detached preview: each with a photo, `notes.txt` and a folder.
- Viewer and filmstrip: a photo, and a photo that failed to open. Both view and the detached preview: a photo that failed to open.
- Both view: a photo that hasn't opened yet, and nothing under the cursor.
- A second test removes the item meanwhile. A third runs commands from command search while the tree has the keys.

**The surviving mutations:**

| Reviewer's change | Test that now fails |
| --- | --- |
| Recycle Bin batch not stopped, or its failure not shown | `closingDuringARecycleBinBatchAsksFirst` |
| Second close goes through | that test and `closingDuringATransferAsksFirst` |
| Minimized window not restored | `aMinimizedWindowComesBackAsItWasToAsk` |
| Name filled in with plain `replace` | `destructiveRowsKeepTheirVerbAndDestination(name with markers)` |
| Copy loop ignores Cancel | `destroyingTheServiceMidCopyLeavesNoPartialFile`, which now counts chunks |
| Case-only condition dropped | `aRefusedRenameIsNotTriedAnotherWay` |

**Other notes in the review:**

- Fixed: a maximized window that was minimized comes back maximized.
- Fixed: a command from command search acts on the tree's folder if the tree had the keys.
- Not changed: in Photo view during a slow load, the target is the incoming photo, which the title already names. This is older behaviour.
- Not changed: a Linux folder called `a:b` is still titled "Rename File".

### Merging with PR 55

Tried on a merge of `0b5dc27` with `claude/failed-open-clear` at `7311f1b`, not pushed:

- **`ui/DeleteFlow.qml` merges by itself.** PR 55's `showNotice(text, kind)` now defaults to "info", so the two notices need no extra argument. `actionTarget()` stays.
- **`ui/Main.qml` has one conflict,** just before `previewSubject`. Keep PR 55's whole block, then one copy of the `previewSubject` line (the same in both), then `previewItem`. Keep this PR's `actionTarget()`.

On that merge (Windows, offscreen):

```text
b1_followup_ui .......... Passed   57.00 sec   28 passed
b1_followup_targets_ui .. Passed  116.30 sec   38 passed
failed_open_ui .......... Passed  332.65 sec   75 passed
```

## What changed

This table is the first round, corrected where the fix round changed it.


| Item | Result |
| --- | --- |
| F-113, targets | `actionTarget()` in `ui/Main.qml` is the one rule for delete, rename, cut and copy. It is the tree's folder when the tree has the keys, the grid's selection when the grid has them, and otherwise the item in the preview. If that pane has nothing, the commands do nothing. That includes a drive selected in the tree |
| Destructive menu rows | `ui/CommandMenuItem.qml` has `pattern`, `targetName` and `destination`. Only the name is shortened, in its middle. `CommandMenuItem.Rule` is the separator. Done in the canvas and folder-row menus, which are at least 368 wide |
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

[fail-before.txt](../verification/B1-FOLLOWUP/fail-before.txt): 17 UI changes, 6 service changes and 3 Linux-only changes in the first round, each caught, plus the new tests against the base. Part 5 is the fix round: 22 more, each caught. The test that removes the item fails when the fallback to the open photo is put back.

- `theGridsSelectionIsTheTargetWhileTheGridHasTheKeys` guards behaviour the base already had. The `photo-first` change shows that it can fail.
- The `other-item-not-checked` change first survived on Linux: the file was moved aside and put back. The test now checks that it is never moved.
- One more change, a menu background wider than the window, broke nothing, because the menu's margins already keep it in the window. The background's own limit was removed.
- The `FakeTrash` lock has no failing run. The race follows from the code: the worker appends while the test reads. No thread sanitizer was run.

## Grant check

`git diff --name-only ca62962..2d19762`, without this handoff and its evidence: 15 files. Three are outside the row's list:

- `src/app/copy_safety.hpp`: one optional `osError` parameter on `renameNoReplace`. It is internal, and without it the real reason can't be reported.
- `tests/asset_group_ui_tests.cpp`: item 5 of the lead's brief.
- `tests/b1_followup_targets_ui_tests.cpp`: new, because the lead asked for the target table to be its own program.

In `ui/Main.qml` the fix round also touches `onInputFocusItemChanged` and `settingsDialog.onClosed`, for commands run from command search over the tree. Clicking into the metadata panel now also ends the tree's claim on the commands.

`translations/glancelot_en_XA.ts` is regenerated (792 messages, 16 new). `ui/TransferHud.qml` didn't need a change. `scripts/ci/pr_guard.py --base origin/main`: 0 errors.

The target's `folder` still comes from `viewer.directory`. It can't differ from the grid's folder, which `src/app/file_grid_wiring.hpp` sets from it, and only the read-only-drive notice uses it.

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

These are the first round's runs. The fix round, Windows:

```text
b1_followup_ui .......... Passed   73.24 sec   28 passed
b1_followup_targets_ui .. Passed   85.12 sec   38 passed
folder_grid ............. Passed  388.51 sec   74 passed, 4 skipped
input_ui ................ Passed  116.82 sec   35 passed, 1 skipped
mutation ................ 11 passed
copy_move ............... 27 passed, 1 skipped
asset_group_ui .......... 70 passed
command_handlers_ui ..... 35 passed
literal_text_ui ......... 79 passed
translation_coverage_ui . 10 passed
layout_presets_ui ....... 15 passed, 1 skipped
monitor_customization_ui  13 passed, 1 skipped
```

Linux:

```text
b1_followup_ui .......... Passed   31.02 sec   31 passed
b1_followup_targets_ui .. Passed   42.13 sec   38 passed
```

- The first four Windows suites and both Linux suites ran at `2d19762`, `folder_grid` and `input_ui` under the gate lock.
- The other eight ran at `007b84a`. Only `ui/CommandMenuItem.qml` (the background's own limit), a test wait and the position of one property in `ui/Main.qml` changed after that.
- `copy_safety` and `asset_group` weren't run again, because no C++ product code changed in the fix round.
- The other suites and the Linux-only mutations weren't run again.

## Decisions taken

- **"Stop and close" keeps the window until the batch has stopped.** Closing at once would leave the user no way to see a failed clean-up.
- **A batch that ends by itself doesn't close the window.** The user didn't choose to close.
- **Ctrl+Delete in the grid-only view still means the open photo,** as an existing test in `tests/grid_ui_tests.cpp` requires. Its dialog names the photo.
- **The filmstrip isn't a pane of its own.** In Photo view its target is the photo on the canvas. In the Both view the target stays with the grid or preview, whichever had the keys last. That case is read, not tested.
- **After command search closes, the tree gets the keys back** if it had them. Before, they went to the photo or grid.
- **Cut and copy act on the tree's folder when the tree has the keys**, as delete and rename already did.
- **A direct rename is tried first.** The two-step rename is used only if the new name differs only in case and belongs to the item itself.
- **On Linux filesystems with no no-replace rename,** a file is renamed over an empty file of our own, created exclusively. A folder is refused with the reason.
- **A stuck worker is left behind after 5 seconds.** The alternative is a closed app that never exits.

## Open questions for the lead

- Should `export-selection` and the three commands in `ui/PhotoGrid.qml` move to `actionTarget()`, and in which packet?

## Unverified

- A real drive that stops answering: only a held worker was tested.
- Windows sign-out or shutdown during a batch. The close is refused while the question is open, which can delay sign-out.
- macOS.
- A real window manager: minimizing, the detached panes and large text were run offscreen only.

UI skills read before the QML changes: application-interface-design, layout-spacing and component-geometry.
