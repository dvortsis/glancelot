# SMALL-JAN4 handoff: commands from the command list, making a folder, and warnings in two tests

| | |
| --- | --- |
| Branch | `claude/small-jan4`, draft PR with base `lead/integrate-27` |
| Base | `64738daf` of `lead/integrate-27` |
| Reviewed | `8de822ff`, changes required. Round 2 is `a208f72b` (`ui/`) and `ef72c82d` (`tests/`, `cmake/`) |
| Status | Round 2 is not yet compiled. Testing is paused, so its runs are not queued |

Points 2 and 3 are one commit each. Point 1 has several, all with `ui` or `test(ui)` in the subject, and they can only be taken out together.

## 1. The command list keeps the pane it was opened from

The list notes the pane, not its files: the folder tree, the grid or the preview. `listPane` in `ui/Main.qml` holds it.

| Step | What happens |
| --- | --- |
| The list, or the sheet of shortcuts, opens | The pane that has the keys is noted |
| "Customize…" in the sheet, or the sheet chosen in the list | The pane goes along |
| While either is open | The reasons in the list are about that pane |
| A command is chosen | `invokeListed()` runs it for that pane, then forgets the pane |
| The pane is hidden by then | Its commands say so ("Needs the folder tree", "Needs the folder grid", "No photo is shown") and do nothing. Other commands still run |
| The list or the sheet closes | The keys go back to the pane that had them (`focusBack()`). The sheet gave them to the photos before |

So nothing depends on which window the system makes active afterwards. `focusBack()` is again as it was before this packet: the two lines that round 1 added are gone. A click on the Settings button still leaves the keys with their pane.

**Ways into the list:** its shortcut, the Settings button, the sheet of shortcuts, and the sheet opened from the list. A search for every caller of `openSection`, `openSettings` and `invoke` found no other. The other buttons in Settings run no command about a file.

## 2. Making a folder while another window makes it

On Windows, `QDir::mkpath()` can fail when another window makes the same folder at the same moment. `makeFolder()` looks again.

| File | Done | Why |
| --- | --- | --- |
| `src/app/operation_journal.cpp` | Changed | Without the folder there is no journal |
| `src/app/kept_marks.cpp` | Changed | The marks weren't kept that time |
| `src/app/copy_move_service.cpp` | Changed, only the folder that a transfer goes to | Its first folder couldn't be created. The folder's own creation and "it is new" are as they were |
| `src/render/graphics_losses.hpp` | Changed | The loss of the graphics card wasn't noted for the next start |
| `src/app/shell_associations.cpp` | Not changed | The call is compiled only for other systems than Windows, where this can't happen |

`src/app/make_folder.hpp` is the file of PR 193, byte for byte, because the base doesn't have it. Its test (`make_folder`) comes with PR 193.

## 3. Warnings in `kept_marks` and `kept_marks_ui`

Both use `failOnMainThreadWarning()` now.

## Files against the grant

Granted: the files above, new tests with their cmake file, one line in `CMakeLists.txt`. Also changed: `tests/path_writes_tests.cpp`, whose list of places that write follows point 2. Round 2 also changes `ui/SettingsDialog.qml` and `ui/ShortcutCheatSheet.qml`, which hand the pane on, and one condition each in `ui/CompareFlow.qml`, `ui/RenameFlow.qml` and `ui/TransferFlow.qml`, which now ask `actionPane`.

## Tests

`command_from_list_ui` uses one window and one folder of generated photos for all rows, with a limit of 200 s. For each row it runs copy, cut, rename and delete, and prints every difference. New in round 2:

- the way through the sheet, for each pane, also for a pane in a window of its own, and the sheet opened from the list
- the Settings button of the main window after another window had the keys
- a pane that is hidden while the list is open
- the folder that "New folder" offers
- a window that the system doesn't make active again. The test gives it `Qt::WindowDoesNotAcceptFocus`, so Qt itself refuses, and the app needs no hook
- Escape from the sheet and from the list, back to the folder tree and back to another window

**Results on `8de822ff` (Linux):** all six runs with faults were red, also `cfl_fault_0`, which has no fault and had to be green. It had 17 passed and 6 failed. The causes are from reading, not from a trace:

| Failed | Cause | Round 2 |
| --- | --- | --- |
| Preview in its own window, single view (2 rows) | The list didn't keep its pane yet | It does |
| Folder tree, `delete-selection` right after `rename` (4 rows) | The test: a closed dialog gives the focus back a moment later, and the test had set it before that | `forget()` lets that run first |

**Round 2:** nothing was built or run. The expectations below come from reading the code.

| Test | What is taken back | Must be |
| --- | --- | --- |
| `cfl_fault_0` | Nothing | Green |
| `cfl_fault_1` | The list notes no pane | Red: panes in their own window, and the hidden pane |
| `cfl_fault_2` | A click on the Settings button leaves the keys | Red: the tree opened by button, `theSettingsButtonIsAboutItsOwnWindow(tree)`, `escapeGivesTheKeysBack` |
| `cfl_fault_4` | A hidden pane is noticed | Red: `aPaneThatIsGoneTakesItsCommandsAlong`, 3 rows |
| `cfl_fault_8` | The sheet gives the keys back to their pane | Red: `escapeGivesTheKeysBack` |
| `cfl_fault_16` | The sheet hands the pane on | Red: own window, through the sheet |
| `cfl_fault_32` | `treeHadKeys` follows the noted pane | Red: `escapeGivesTheKeysBackToAnotherWindow` |
| `cfl_fault_64` | The main window's panes count again after another window | Red: `theSettingsButtonIsAboutItsOwnWindow(grid)`, and rows with a pane in its own window, already while they give a pane the keys |
| `cfl_fault_256` | "New folder" asks for the noted pane | Red: `aNewFolderGoesWhereThePaneIs(preview)` |
| `cfl_fault_128` | Settings gives the keys back to their pane | Red: the tree, and `escapeGivesTheKeysBack` |

Point 2 has no new test here. The race exists only on Windows, and `make_folder` in PR 193 tests the function.

## Conflicts with open pull requests

| PR | Where | What to do |
| --- | --- | --- |
| 193 | `src/app/make_folder.hpp` | The same file on both sides, so no conflict |
| 193 | `tests/path_writes_tests.cpp` | 193 replaces `mkpath()` too, but doesn't change this list. After the join the numbers of `settings_file.cpp`, `settings_recovery.cpp`, `window_slot.cpp` and `instance_router_line.cpp` have to follow |
| 205 | `ui/Main.qml` | No text conflict. Its `holdsBack()` asks `actionPane`, which is the noted pane while the list is open. This branch leaves the older `holdsBack()` alone, so that the two don't collide |
| 206 | `tests/path_writes_tests.cpp`, `kept_marks.cpp` | 206 says 7 there and this branch 5; together it is 6 |
| 193, 210 | `ui/Main.qml`, `ui/ShortcutCheatSheet.qml`, `ui/SettingsDialog.qml`, `ui/CompareFlow.qml` | No text conflict (`git merge-tree` with `ef72c82d`). `listKeepsKeys` of PR 193 reads `treeHadKeys`, which is kept |
| 204 | `CMakeLists.txt` | Different lines |

## Decisions taken

1. **A click on the Settings button doesn't take the keys.** So the list belongs to the pane that was in use. The marks in the culling bar work the same way. The other buttons of the top bar are unchanged.
2. **Whoever goes to the Settings button with Tab has left the tree.** The command then acts on the grid or the preview, as from any other button of the bar.
3. **`kept_marks` no longer fails on warnings of other threads.** Its pattern names `QThread`, and such a warning is now only printed. That is what the shared check does in the other programs.
4. **The Settings button is about its own window.** Whoever clicks it while a pane in another window had the keys makes the main window active first. The list then belongs to the main window's pane that has the keys.
5. **The reasons for a hidden pane are texts that the list already has.** So the test translation is unchanged.
6. **"Paste" and "New folder" need the pane only if it is the tree.** From the grid and the preview they go to the open folder, whatever is shown.

## Unverified

- The same condition in "Paste" and in the comparison's reasons (`ui/TransferFlow.qml`, `ui/CompareFlow.qml`): one word each, as in `ui/RenameFlow.qml`, and no row of its own.
- Round 2 as a whole: not compiled, not run, on neither system.
- A real desktop with a pane in its own window. The rows run on the offscreen platform on both systems.

No new strings, so the test translation is unchanged. Of the ui-design-skills, application-interface-design was read for its rules on focus: focus goes back to where it came from. Nothing changes in looks, text or layout.
