# B1-FOLLOWUP handoff: targets, closing during a batch, safe rename

Written for the lead and the fresh reviewer. Implementer: a local Claude subagent.

- **Branch and PR:** `claude/b1-followup`, [#59](https://github.com/dvortsis/glancelot/pull/59).
- **Exact base:** `ca629621b4d5cde734a5555188e9851068851627` (batch 4). `main` is merged in three times since: batch 6 (`55f646d`) as `98a1244`, batch 7 (`32cd4c5`) as `19ad1eb`, and batches 8 and 9 (`03906e6`) as `f68512be`, without a conflict.
- **Code tip:** `7b2c3f7e`. Later commits are only this handoff and its evidence.
- **Reviewed:** `057bb96`, `bc387c5`, `2fd7a52`, `e59c4b1` and `f0fa213` (all CHANGES REQUIRED; the last for missing tests only).
- **Review now:** `f68512be..7b2c3f7e`: three tests, no product code.

## Fifth fix round: three tests

The fifth review found no fault in the product code, but three protections without a test. Its three tests are added to `tests/b1_followup_opened_ui_tests.cpp` word for word. No product code changed.

| Test | Fails without |
| --- | --- |
| `aPhotoOpenedInAnotherSpellingIsTaken` (Windows only, skipped elsewhere) | `pathKey()` in `awaitsPhoto()` |
| `aRightClickOnAnotherTickedFileShowsIt` | The cursor move in `chooseForMenu()` |
| `theChangedMessageTakesTheKeysFromADetachedGrid` | `changedNotice` in the list that sets `keysHost = ""` |

Each protection was removed on its own, and its test failed: part 9 of [fail-before.txt](../verification/B1-FOLLOWUP/fail-before.txt).

Windows 11, MSVC 2022, Qt 6.8.3, offscreen, performance cores, in a build slot, at `7b2c3f7e`:

```text
b1_followup_ui ................. Passed   67.69 sec  28 passed
b1_followup_targets_ui ......... Passed  133.63 sec  38 passed
b1_followup_opened_ui .......... Passed  130.97 sec  59 passed, 116 skipped (the tables below)
b1_followup_opened_grid_1_ui ... Passed   66.50 sec  31 passed
b1_followup_opened_grid_2_ui ... Passed   61.05 sec  31 passed
b1_followup_opened_preview_1_ui  Passed   55.37 sec  31 passed
b1_followup_opened_preview_2_ui  Passed   48.71 sec  31 passed
```

- The review ran `folder_grid` and `input_ui` at `f0fa213`: both passed. They weren't run after this merge.
- Not run on Linux here. The hosted `linux-viewer` job covers it.
- The review's points that don't block were left as they are, as the brief asked for these three tests only.

## Fourth fix round: the file that the preview names, or nothing

**The gap:** the preview already named the opened photo while its folder was still being listed, and Ctrl+X in the grid took the folder just left.

**The lead's rule:** in the Both view, a command given in the grid takes the file that the preview names, or nothing. It holds while the photo isn't listed yet and while a filter hides it.

| Part, in `ui/PhotoGrid.qml` | What it does |
| --- | --- |
| `awaitsPhoto()` | True while `goTo` names a photo that the cursor isn't on, compared with `pathKey()` |
| `deletionTargets()` | The one place that decides. While `awaitsPhoto()`, the cursor's own item doesn't count. Ticked files still do |
| `targetPath()` | The same for commands that take one item: rename and showing the file in its folder |
| `chooseForMenu()` | A right-click counts as a click: it acts on the item pressed, also if that was selected already. If the item is one of several ticked files, the ticks stay |
| `changeSelection()` | Select all and Invert count as choosing if they leave only the cursor's item selected |

- **Followed by** cut, copy, delete (key, command and button), rename, export, copying the path or file, showing in the folder, the menu key and Enter. The grid has no drag.
- **Taken again** after the next cursor move, a click on the item (also if it was selected already), a right-click or Ctrl+Space.
- **Nothing to take:** cut, copy, rename, Enter and the delete button now say "Select a file first." No existing text fitted all of them. Delete by key keeps its own message. Copying the path or file, and export, take the photo in the preview, as before when the grid has no target.
- **The comment** above `onPhotoOpened` in `ui/Main.qml` is corrected.

### Tests, fourth fix round

| Test | What it covers |
| --- | --- |
| `theFolderJustLeftIsNotTaken` | The listing is held after the folder's own row. Tab switch, closing the tab, drop, open and tree: nothing from the grid, the photo from the preview. Then the rest is listed, or the folder is clicked or right-clicked |
| `aPhotoTheFilterHidesIsStillShownAndTaken` | **Changed expectation:** with the grid focused, nothing is taken. With the preview focused, the photo is, as before |
| `aPhotoThatOpensByItselfBehindTheFilterTakesNothing` | The review's `notes.txt` case |
| `choosingTheSelectedItemAgainTakesIt` | Click, right-click, Ctrl+Space, Home, Select all and Invert |
| `tickedFilesAreStillTakenWhileTheFilterHidesThePhoto` | Two ticked files, and one ticked file with the cursor on another |
| `theGridAloneTakesItsOwnItem` | The rule doesn't reach the Grid view |

- **The table's check** no longer skips the moments when the photo isn't listed. It skips one kind of moment: while a folder is opening, the preview names nothing, and the grid still shows its old list.
- **Safety:** `tests/b1_followup_test_folder.hpp` puts every temporary folder of the three programs two or more levels below the PC's own one. Before each cut, delete or rename in the tables and helpers, it checks what the window shows and what would be taken. Outside its root it refuses and the test fails. `aCommandOutsideTheTestFolderIsRefused` checks which paths it accepts; the refusal itself was only read, not run. These tests never confirmed a delete or a paste, and they still don't.

### The merge with batch 7

- `ui/Main.qml`: PR 55's block before `previewSubject` is kept whole. The `focusRegion = "canvas"` line is this PR's with `focusWithin(changedNotice)` added. `changedNotice` is also in the list that sets `keysHost = ""`, which Git didn't ask for. The fifth fix round adds its test.
- `ui/PhotoGrid.qml` merged without a conflict. PR 71's right-click passes on the file that was pressed, and `chooseForMenu()` then acts on that row. Its double-click check still holds: the click sends `cursorMoved()`, so the grid doesn't move the cursor away between the two clicks.
- `tests/failed_open_ui_tests.cpp`: `theChangedMessageBelongsToItsPhoto` failed after the merge, because it moved the cursor through the model. It now goes through the grid, as `monitor_customization_ui` does. Two properties that no longer exist (`cursorKey`, writing `previewFollowsCursor`) are replaced. What the test expects is unchanged.

### Test runs, fourth fix round

Windows 11, MSVC 2022, Qt 6.8.3, offscreen, performance cores, in build slots, after the merge:

```text
b1_followup_ui ................. Passed   59.21 sec  28 passed
b1_followup_targets_ui ......... Passed   72.74 sec  38 passed
b1_followup_opened_ui .......... Passed  122.14 sec  56 passed, 116 skipped (the tables below)
b1_followup_opened_grid_1_ui ... Passed   61.74 sec  31 passed
b1_followup_opened_grid_2_ui ... Passed   58.05 sec  31 passed
b1_followup_opened_preview_1_ui  Passed   75.30 sec  31 passed
b1_followup_opened_preview_2_ui  Passed   75.63 sec  31 passed
perf_enum_ui ................... Passed  207.44 sec  194 passed, 2 skipped
command_routing ................ Passed   11.13 sec  7 passed
command_handlers_ui ............ Passed   54.72 sec  35 passed
export_ui ...................... Passed   47.48 sec  55 passed
literal_text_ui ................ Passed   14.65 sec  79 passed
failed_open_ui ................. Passed  284.32 sec  88 passed
monitor_customization_ui ....... Passed   41.00 sec  13 passed, 1 skipped
layout_presets_ui .............. Passed   48.09 sec  15 passed, 1 skipped
asset_group_ui ................. Passed  157.76 sec  70 passed
```

Linux (Ubuntu in WSL, offscreen), at `7913063`: all seven `b1_followup` entries passed, with 31, 38, 56 (116 skipped) and four times 31 passed.

- Product code is the same since `19ad1eb`; the commits after it change only `tests/failed_open_ui_tests.cpp`. `failed_open_ui` failed once at `19ad1eb` and once with a wrong first repair (`40ed52f`), then passed at `7913063`.
- **Not run since the fix:** the budget suites `folder_grid` and `input_ui`, because a full gate needed the PC, and `stack_confirm_ui`, `pathbar_ui`, `tabs_recovery`, `viewer_acceptance` and `fs_watch_ui`. The hosted run on `3a52d0f`, before the merge, passed all suites on Windows and Linux except one row of `b1_followup_opened_ui` that pressed the wrong key; that row is fixed. The hosted run on the head was still queued.

## Third fix round: say why the photo or the cursor changed

The three findings had one cause: `ui/Main.qml` guessed why something had changed. Now the two places that know say so, and one property holds the answer.

| Part | What it does |
| --- | --- |
| `photoOpened(path, automatic)` in `include/glancelot/viewer_controller.hpp` | Sent once for every deliberate opening. Never for a reload, a retry, a rename from outside or a state refresh. `automatic` is true only if a folder's listing picked its first photo by itself |
| `cursorMoved()` in `ui/PhotoGrid.qml` | Sent when the user moves the cursor: a key, type-ahead, a click, or a folder entered from the grid. Never when the grid places its own cursor. With a click it goes with the photo that was pressed, not with the row number |
| `previewSource` in `ui/Main.qml` | "opened" or "cursor". The first signal sets "opened", the second "cursor". Without an open photo it is "cursor" |
| `goTo` in `ui/PhotoGrid.qml` | The opened photo, while `previewSource` is "opened". The grid puts its cursor there as soon as the listing has that row, also while rows are still arriving |
| `enteredFolder` in `ui/PhotoGrid.qml` | The folder the user entered from the grid. An automatic opening in it leaves `previewSource` alone; any other opening sets "opened". Any other navigation clears it |

**Gone:** `tabMoved`, `cursorDue`, `cursorKey`, `cursorMaybeMoved()`, `openedKey`, `gridEnters`, `noteOpened()`, `takeCursor()` and `startPreview()`.

**The rule for the user is unchanged:** whatever opens a photo decides what the preview shows. If a filter hides that photo, the preview still shows it and its commands act on it (with the keys in the grid, nothing is taken, see the fourth fix round). Moving the cursor by hand makes the preview follow the cursor again.

### The merge with batch 6

- `goUp()` keeps this PR's version. All of A1's click and arrival handling is kept.
- `reveal()` and `onCountChanged` also look for `goTo`, so an opened photo takes the cursor when its row arrives, as A1 does for the photo in view.
- Scrolling by hand while rows arrive stops the grid from scrolling to the opened photo later (`showGoTo`). The cursor still goes there. No test covers the scrolling part.

### Tests

| Test | What it covers |
| --- | --- |
| The 29 ways below, for each pane | Now with one tab and with two. After each: name shown = file taken, and the cursor is where the rule puts it |
| `onlyTheEnteredFoldersFirstPhotoStaysBehindTheCursor` | The tree opens the same folder, the path bar goes to another folder and back, and the entered folder is removed: the photo that then opens by itself is shown |
| `aTabInAnotherFolderShowsItsPhoto` | A tab in the parent, a child and a sibling folder, with the listing at once, held back until the photo is open, and with one other row first |
| `theGridPlacesItsOwnCursorWhenItChangesFolder` | Entering a folder, with one tab and with two |
| `aPhotoNamedInAFolderJustEnteredIsShown` | A drop or a step in a folder that is still loading, and in one that holds only subfolders |
| `theBothViewStartsFromWhatWasShown` | Both, cursor elsewhere, Photo, back to Both |
| `aClickWhileRowsArriveTakesThePressedPhoto` | The row moves between press and release. Rows that arrive never send the signal |
| `theControllerSaysThatAPhotoWasOpened`, `aRestoredWindowSaysThatItsPhotoWasOpened`, `theGridSaysThatTheUserMovedTheCursor` | The signals themselves: sent once, and not on a reload |

The listing is held by A1's test seam (`GLANCELOT_PERF_ENUM_TESTING`, in this test program only), not by repeats.

**The five surviving mutations of the last review:** `!tabMoved` and the two `photoOpened()` calls no longer exist, and neither does the check for the grid's focus. `keysHost` for a detached preview is caught by `theDetachedPhotoIsNoTargetForTheGrid`.

### Test runs, third fix round

Windows 11, MSVC 2022, Qt 6.8.3, offscreen, performance cores, in a build slot; the last two under the gate lock:

```text
b1_followup_ui ................. Passed   40.83 sec  28 passed
b1_followup_targets_ui ......... Passed   65.55 sec  38 passed
b1_followup_opened_ui .......... Passed  101.71 sec  38 passed, 116 skipped
b1_followup_opened_grid_1_ui ... Passed   49.36 sec  31 passed
b1_followup_opened_grid_2_ui ... Passed   52.10 sec  31 passed
b1_followup_opened_preview_1_ui  Passed   55.34 sec  31 passed
b1_followup_opened_preview_2_ui  Passed   58.70 sec  31 passed
perf_enum_ui ................... Passed  320.44 sec  192 passed, 2 skipped
layout_presets_ui .............. Passed   37.98 sec  15 passed, 1 skipped
monitor_customization_ui ....... Passed   25.71 sec  13 passed, 1 skipped
command_routing * .............. Passed    8.16 sec  7 passed
command_handlers_ui * .......... Passed   46.50 sec  35 passed
asset_group_ui * ............... Passed  107.94 sec  70 passed
stack_confirm_ui * ............. Passed  168.88 sec  30 passed, 1 skipped
export_ui * .................... Passed   41.60 sec  55 passed
literal_text_ui * .............. Passed   10.66 sec  79 passed
pathbar_ui * ................... Passed    7.25 sec  4 passed
tabs_recovery * ................ Passed   64.69 sec  72 passed
viewer_acceptance * ............ Passed   11.66 sec  21 passed
fs_watch_ui * .................. Passed    4.90 sec  3 passed
late_baseline * ................ Passed    2.34 sec  6 passed
contract_headers * ............. Passed    0.05 sec
folder_grid * .................. Passed  199.03 sec   74 passed, 4 skipped
input_ui * ..................... Passed   82.38 sec   35 passed, 1 skipped
```

Linux (Ubuntu in WSL, offscreen):

```text
b1_followup_ui ................. Passed   23.69 sec  31 passed
b1_followup_targets_ui ......... Passed   23.51 sec  38 passed
b1_followup_opened_ui .......... Passed   31.37 sec  38 passed, 116 skipped
b1_followup_opened_grid_1_ui ... Passed   26.36 sec  31 passed
b1_followup_opened_grid_2_ui ... Passed   30.42 sec  31 passed
b1_followup_opened_preview_1_ui  Passed   22.66 sec  31 passed
b1_followup_opened_preview_2_ui  Passed   20.54 sec  31 passed
```

- The suites marked * ran at the code before the last commit, which removed one redundant line in each of the two QML files (the extra clear of `enteredFolder`, and a repeated look for the photo after a listing). `folder_grid` and `input_ui` ran before only the first of these was removed.
- The four tables and the other unmarked suites ran on the final product code. After that, one row of `b1_followup_opened_ui` was made stricter, and that program ran again.

The skipped cases in `b1_followup_opened_ui` are the two tables. They run as the four entries after it, so that each stays under 200 seconds.

## Second fix round

The mechanism of this round is replaced by the one above. What it covers is still tested.

### Every way a photo opens

`tests/b1_followup_opened_ui_tests.cpp` runs 29 ways, each with the grid and with the preview focused, and with one tab and two. For each it checks that the name shown is the file cut, and that no "Loading" is left.

| Way | Rows, and how they are driven |
| --- | --- |
| Tab switch | Same folder, from a photo, same photo in both tabs, other folder, other folder with its photo gone |
| New tab, closing a tab | New tab; closing in the same folder, with the same photo, in another folder, and closing another tab |
| Slideshow | Its step function, not its timer |
| Next, previous, next folder, wheel | Commands and a wheel event over the preview |
| Folder tree | `viewer.openFolder`, which a click in the tree calls. The click itself isn't driven |
| Path bar | A folder with photos, and one without |
| Drag and drop | Same folder, same photo, other folder |
| File dialog, folder history | Same and other folder, through the function they call. The native dialog can't be driven |
| Change on disk | Reload after a change, reload of the photo shown, photo gone |
| Rename of the open photo | With the cursor on it, and elsewhere |
| Delete | The next photo opens |
| Start | A saved session, and a start with a file, in a separate test |

- **A second program start** opens its own window, so only the start with a file applies.
- **Undo** doesn't exist in the app.

Separate tests cover the ticked selection, scrolling, a filter that hides the photo, folders entered from the grid, and changing to the Both view.

### The review's four small changes

| Change | Now |
| --- | --- |
| `focusWithin(metadataPanel)` | Tested by `theTreeGivesUpTheCommands` |
| `treePanel.visible` in `actionTarget()` | Removed. Hiding the tree already moves the keys to the content, which the same test checks |
| `combinedMode` in `previewSubject` | Tested by `theDetachedGridsCursorIsNoTargetForThePhotoView` |
| `lastFocus` | Argument removed. The dialog gives the tree its focus back first |

### Also found and fixed

With the grid or the preview detached and the keys in the main window, commands acted on the detached pane. Qt counts a child window as active whenever its parent is. `hostHasKeys()` now asks which window has the focused item. Two tests cover both directions.

`controllerOwnsKeys` and the shortcuts in `ui/DetachedPaneHost.qml` also use Qt's "active". They are unchanged and not examined further.

### Merging with PR 55 at `220d62c` (outdated, see above)

Two conflicts, both in `ui/Main.qml`. This replaces the older note further down.

1. Before `previewState`: keep PR 55's whole block.
2. The `focusRegion = "canvas"` line in `onInputFocusItemChanged`: keep this PR's line and add `focusWithin(changedNotice) ||` from PR 55.

**One more edit that Git won't ask for:** a few lines higher, add `changedNotice` to the list of panels that sets `keysHost = ""`. Otherwise, moving the keys from a detached pane straight into PR 55's notice keeps the commands on the detached pane. No test covers this.

A merge with `9e73124` resolved this way was built and tested on Windows, offscreen, and not pushed. `220d62c` adds only a handoff and one line in `cmake/FailedOpenTests.cmake`, and has the same conflicts:

```text
b1_followup_ui ................ Passed   77.58 sec   28 passed
b1_followup_targets_ui ........ Passed  119.59 sec   38 passed
b1_followup_opened_ui ......... Passed   41.03 sec   14 passed, 58 skipped
b1_followup_opened_grid_ui .... Passed  102.32 sec   31 passed
b1_followup_opened_preview_ui . Passed   93.87 sec   31 passed
failed_open_ui ................ Passed  450.96 sec   86 passed
layout_presets_ui ............. Passed   64.70 sec   15 passed, 1 skipped
monitor_customization_ui ...... Passed   41.15 sec   13 passed, 1 skipped
```

### Tests, second fix round

All at `b51b6c1`. Windows 11, MSVC 2022, Qt 6.8.3, offscreen, performance cores, in a build slot; the last two under the gate lock:

```text
b1_followup_ui ................ Passed   64.49 sec   28 passed
b1_followup_targets_ui ........ Passed  117.28 sec   38 passed
b1_followup_opened_ui ......... Passed   42.26 sec   14 passed, 58 skipped
b1_followup_opened_grid_ui .... Passed   91.35 sec   31 passed
b1_followup_opened_preview_ui . Passed   82.08 sec   31 passed
monitor_customization_ui ...... Passed   46.05 sec   13 passed, 1 skipped
layout_presets_ui ............. Passed   60.94 sec   15 passed, 1 skipped
command_handlers_ui ........... Passed   81.34 sec   35 passed
asset_group_ui ................ Passed  214.71 sec   70 passed
stack_confirm_ui .............. Passed  243.23 sec   30 passed, 1 skipped
literal_text_ui ............... Passed   18.87 sec   79 passed
pathbar_ui .................... Passed    7.65 sec    4 passed
folder_grid ................... Passed  278.66 sec   74 passed, 4 skipped
input_ui ...................... Passed  104.62 sec   35 passed, 1 skipped
```

Linux (Ubuntu in WSL, offscreen):

```text
b1_followup_ui ................ Passed   30.15 sec   31 passed
b1_followup_targets_ui ........ Passed   42.34 sec   38 passed
b1_followup_opened_ui ......... Passed   14.78 sec   14 passed, 58 skipped
b1_followup_opened_grid_ui .... Passed   34.50 sec   31 passed
b1_followup_opened_preview_ui . Passed   29.39 sec   31 passed
```

- The 58 skipped cases are the two tables. They run as the two entries after it, so that each stays inside its time limit.
- Hosted CI at `b51b6c1`: every job passed, `viewer` and `linux-viewer` included.

## First review fix round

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

### Merging with PR 55 (outdated, see above)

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

- **MENU-TARGET's:** a right-click on empty grid space, three selected tiles, and the grid menu's destructive row and separator. They and `menuName()` in `ui/Main.qml` are untouched; `menuName()` can go once the grid row uses `pattern`.
- `copy-path`, `copy-file` and `reveal-in-file-manager` (`ui/PhotoGrid.qml`) and `export-selection` (`exportFlow` in `ui/Main.qml`) keep their own older target rules, so they can still differ from the photo in view.

## Fail-before

[fail-before.txt](../verification/B1-FOLLOWUP/fail-before.txt): 17 UI changes, 6 service changes and 3 Linux-only changes in the first round, each caught, plus the new tests against the base. Part 5 is the fix round: 22 more, each caught. The test that removes the item fails when the fallback to the open photo is put back. Part 6 is the second fix round: the new tests against the UI at `bc387c5` (53 failures), and 20 changes, each caught. Part 7 is the third fix round: the new tests against the UI at `2fd7a52`, where the reviewer's three findings show up, and 29 changes, each caught. Part 8 is the fourth: the new tests against the UI at `e59c4b1`, and 18 changes, each caught. Part 9 is the fifth: 3 changes, each caught.

- `theGridsSelectionIsTheTargetWhileTheGridHasTheKeys` guards behaviour the base already had. The `photo-first` change shows that it can fail.
- The `other-item-not-checked` change first survived on Linux: the file was moved aside and put back. The test now checks that it is never moved.
- One more change, a menu background wider than the window, broke nothing, because the menu's margins already keep it in the window. The background's own limit was removed.
- The `FakeTrash` lock has no failing run. The race follows from the code: the worker appends while the test reads. No thread sanitizer was run.

## Grant check

`git diff --name-only origin/main...7913063`, without this handoff and its evidence: 23 files. Eleven are outside the row's list:

- `src/app/copy_safety.hpp`: one optional `osError` parameter on `renameNoReplace`. It is internal, and without it the real reason can't be reported.
- `tests/asset_group_ui_tests.cpp`: item 5 of the lead's brief.
- `tests/b1_followup_targets_ui_tests.cpp`: new, because the lead asked for the target table to be its own program.
- `tests/b1_followup_opened_ui_tests.cpp`: new, the table the lead asked for in the second fix round.
- `include/glancelot/viewer_controller.hpp` and `src/app/viewer_controller.cpp`: the `photoOpened` signal and its calls only, granted by the lead in the third fix round.
- `tests/b1_followup_test_folder.hpp`: new, the guard the lead asked for in the fourth fix round.
- `tests/failed_open_ui_tests.cpp`: one test and two set-up lines, needed after the merge (see the fourth fix round).
- `ui/PhotoGrid.qml`: `cursorMoved`, `goTo` and `enteredFolder`, granted by the lead in the third fix round.
- `tests/monitor_customization_ui_tests.cpp`: one existing test now moves the cursor through the grid instead of the model, because only the grid can say that the user moved it.
- `tests/grid_ui_tests.cpp`: one existing assertion, at the end of `cursorMoveUpdatesPreviewAfterDebounceAndNewestWins`. It required the grid's cursor to stay when the preview steps to another photo. The lead's decision reverses that.

In `ui/Main.qml` the second fix round also adds `hostHasKeys()` and `keysHost`, for detached panes. The first one also touches `onInputFocusItemChanged` and `settingsDialog.onClosed`, for commands run from command search over the tree. Clicking into the metadata panel now also ends the tree's claim on the commands.

`translations/glancelot_en_XA.ts` is regenerated (17 new messages). `ui/TransferHud.qml` didn't need a change. `scripts/ci/pr_guard.py --base origin/main`: 0 errors.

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

Fourth fix round:

- **While a folder is opening, the grid acts on its own item,** because the preview names nothing then and the grid still shows the old folder.
- **Copying the path or file, and export, take the photo in the preview** when the grid has nothing to give. That is the file the preview names, so it fits the rule.
- **Rename with several ticked files while the cursor isn't on the photo** says "Select a file first." There is no one file to name.
- **A right-click on one of several ticked files moves the cursor to it.** Before, the cursor stayed where it was.

Third fix round:

- **`enteredFolder` is cleared only by the next navigation,** not also by the photo that opens. No sequence was found where the second clear changed anything, so the lead agreed to remove it.
- **A new photo in a folder without photos isn't listed by the grid until a refresh,** because the viewer doesn't watch such a folder. This is older behaviour and unchanged. The preview shows the photo and its commands take it.
- **A rename of the open photo leaves the cursor alone if the user had put it elsewhere.** A rename isn't an opening. In the last round the cursor went to the renamed photo.
- **Showing the photo alone counts as opening it.** Back in the Both view, the photo stays and the cursor is on it.
- **F5 on a tab whose photo wasn't available counts as an opening,** because it opens the photo for the first time.
- **After the preview has opened the cursor's photo by itself, that photo counts as opened.** If a filter then hides it, it stays in the preview.

Second fix round:

- **A selection that is only the cursor's own item moves with the cursor.** Anything else that is ticked stays, so the grid's commands then act on the ticked files, not on the opened photo.
- **A reload of the same photo doesn't move the cursor.** A photo that opens because the old one is gone does.
- **Entering or leaving a folder from the grid counts as moving the cursor by hand.**
- **From Grid to Both, the preview shows the cursor's item. From Photo to Both, it shows the photo.**
- **With no photo open, the preview follows the cursor.**
- **While the grid's list is out of date** the grid acted on its own item. The fourth fix round replaces this.

Earlier rounds:

- **"Stop and close" keeps the window until the batch has stopped.** Closing at once would leave the user no way to see a failed clean-up.
- **A batch that ends by itself doesn't close the window.** The user didn't choose to close.
- **Ctrl+Delete in the grid-only view still means the open photo,** as an existing test in `tests/grid_ui_tests.cpp` requires. Its dialog names the photo.
- **The filmstrip isn't a pane of its own.** In Photo view its target is the photo on the canvas. It is never shown in the Both view.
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
- A click in the folder tree, the slideshow's timer and the native file dialog, as described above.
- A second monitor with a detached pane.
- A real window manager: minimizing, the detached panes and large text were run offscreen only.

UI skills read before the QML changes: application-interface-design, layout-spacing and component-geometry.

## Linux test fix after round 5

Hosted `linux-viewer` on batch 10 (`c0970c74`) failed twice in `theChangedMessageTakesTheKeysFromADetachedGrid`: at 480x320 and 200 % text the message still fits there, so it never becomes scrollable and Tab never reaches it. Test only; the app is unchanged. The test now shrinks the window until the text no longer fits, and a failure prints the sizes.

Docker build stage (Ubuntu 24.04, offscreen, software backend), old size, two runs, both failed:

```text
FAIL!  : ... 'tooSmallForTheText()' returned FALSE. (window 480x320, visible 1, message 186 high, text 168 of 168)
```

With the change: three of three runs passed, and the whole program gave `Totals: 58 passed, 0 failed, 117 skipped`. The skips are the opening tables, which run as tests of their own.
