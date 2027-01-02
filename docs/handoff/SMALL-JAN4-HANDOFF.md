# SMALL-JAN4 handoff: commands from the command list, making a folder, and warnings in two tests

| | |
| --- | --- |
| Branch | `claude/small-jan4`, draft PR with base `lead/integrate-27` |
| Base | `64738daf` of `lead/integrate-27` |
| Status | Not yet compiled. One Linux run and one run with faults are queued; the lead adds their results. A Windows plan is ready |

One commit for each point, so that each can be taken out alone.

## 1. What a command from the command list acts on

"Copy", "Cut", "Rename" and "Move to the trash" from the command list act on what the pane shows that had the keys before the list opened: the folder tree, the grid or the preview.

| Situation | What makes sure of it |
| --- | --- |
| Settings is opened with its button while the folder tree has the keys | A click on that button no longer takes the keys. Tab still reaches it. Escape gives the keys back to the tree |
| The grid or the preview has a window of its own | `focusBack()` in `ui/Main.qml` keeps that pane as the one with the keys until its window is active |
| The main window's folder tree had the keys last, and another pane has them now | `focusBack()` no longer leaves the tree as the pane for commands |
| The list asks which pane a command is for, while it has the keys itself | `currentSelectedFolder()` in `ui/FolderTree.qml` still names the folder that the keys come back to |

Nothing waits for a delay: the list closes, the pane is set, then the command runs.

**Other ways to run a command from a dialog.** There is no menu bar. Settings also has buttons for the display settings, for arranging panes and for the next backdrop, and the display settings start commands for displays and panes. None of them acts on a file. The sheet of shortcuts runs no command.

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

Granted: the files above, new tests with their cmake file, one line in `CMakeLists.txt`. Also changed: `tests/path_writes_tests.cpp`, whose list of places that write follows point 2.

## Tests

`command_from_list_ui` (new) uses one window and one folder of generated photos. The list is opened by key and with the Settings button, and the command is chosen by Enter and with a click. For each pane it runs all four commands and prints every difference. Further rows have the grid or the preview in a window of its own, in the single view and in the Both view.

**Results:** none yet. Nothing was built or run when this was written. All tests of the Linux run must be green.

**Fail-before:** the patch builds the faults in, one for each value of `CFL_FAULT`.

| Test | What is taken back | Must be |
| --- | --- | --- |
| `cfl_fault_0` | Nothing | Green |
| `cfl_fault_1` | The pane in its own window stays the one with the keys | Red: own window, single view |
| `cfl_fault_2` | A click on the Settings button leaves the keys | Red: the tree, opened by button, and `escapeGivesTheKeysBack` |
| `cfl_fault_4` | The tree's folder while the list is open | See below |
| `cfl_fault_8` | The tree is no longer the pane for commands | See below |
| `cfl_fault_15` | All four, which is the state before | Red. Its lines say what each command took |
| `cfl_fault_16` | The tree gets the keys back at all | Red: the tree, all rows |

Faults 4 and 8 depend on whether Qt keeps the focus mark of the tree while a dialog has the keys. If it doesn't, 4 is red in the rows of the tree ("the list speaks of the …"). If it does, 8 is red in the own-window rows of the Both view. **If one of the two stays green, its line in the app has no effect and should be removed before the review.**

Point 2 has no new test here. The race exists only on Windows, and `make_folder` in PR 193 tests the function.

## Conflicts with open pull requests

| PR | Where | What to do |
| --- | --- | --- |
| 193 | `src/app/make_folder.hpp` | The same file on both sides, so no conflict |
| 193 | `ui/FolderTree.qml` | No lines in common. `lent` and its `listKeepsKeys` say the same, so after the join `currentSelectedFolder()` can use `listKeepsKeys` |
| 193 | `tests/path_writes_tests.cpp` | 193 replaces `mkpath()` too, but doesn't change this list. After the join the numbers of `settings_file.cpp`, `settings_recovery.cpp`, `window_slot.cpp` and `instance_router_line.cpp` have to follow |
| 205 | `ui/Main.qml` | No lines in common. Its `holdsBack()` asks `namingPane()`, which is right for the tree while the list is open only with point 1 |
| 206 | `tests/path_writes_tests.cpp`, `kept_marks.cpp` | 206 says 7 there and this branch 5; together it is 6 |
| 204, 210 | `CMakeLists.txt`, `ui/Main.qml` | Different lines |

## Decisions taken

1. **A click on the Settings button doesn't take the keys.** Otherwise the button's bar would be the pane before the list, and the tree's folder would be lost. The marks in the culling bar work the same way. The other buttons of the top bar are unchanged.
2. **Whoever goes to the Settings button with Tab has left the tree.** The command then acts on the grid or the preview, as from any other button of the bar.
3. **`kept_marks` no longer fails on warnings of other threads.** Its pattern names `QThread`, and such a warning is now only printed. That is what the shared check does in the other programs.

## Unverified

- Everything until the runs are in, and everything on Windows.
- A system that refuses to activate the pane's own window after the list closes.

No new strings, so the test translation is unchanged. Of the ui-design-skills, application-interface-design was read for its rules on focus: focus goes back to where it came from. Nothing changes in looks, text or layout.
