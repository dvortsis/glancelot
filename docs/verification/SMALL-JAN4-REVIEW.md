# SMALL-JAN4 review: PR 213

**Verdict: CHANGES REQUIRED.** One point about the command list blocks. The lead has it directly, with the place, the fix and the row that it needs. Points 2 and 3 of the packet (making a folder, warnings in two tests) are fine as they are.

- **Reviewer:** a fresh-context Opus subagent. I implemented none of this packet.
- **Reviewed:** `git diff 64738daf..8de822ff` on `claude/small-jan4`, 13 files.
- **How:** reading only, plus `git merge-tree`. Nothing was compiled or run for this review, and there was no finished compile log for `8de822ff` when it was written. A verdict counts only once that head, or the head with the fix, has been compiled.

## Command list

- The dialog closes before the command runs, and `focusBack()` has set the pane by then. For the routes that the new test covers, the pane is the right one by reading.
- The list of ways to the command list in the handoff isn't complete. That is the blocking point.
- `focusPolicy: Qt.TabFocus` on the Settings button is safe: Tab, Space, Enter and a screen reader's press work as before. The existing tests give it the focus with `Qt::TabFocusReason`, so they still hold.

Not blocking:

1. **`keysHost = host` in `focusBack()` also holds for the information panel and the tree.** Only the grid and the preview need it. `CompareFlow.say()` chooses the place of a message by `keysHost`. Limit the line to those two panes.
2. **Recording the pane is sturdier than restoring the focus.** The list could note the pane when it opens, and `invoke()` could use it only while the command runs, as `menuChoice` does for the grid's menu. Then nothing depends on when a window becomes active. Note the pane and not the files, so that a command still acts on what the pane shows at that moment. This can be a packet of its own.
3. **What the rows with a pane in its own window can't show.** They run on the offscreen platform on Windows too. The handoff expects them to show the order in which Windows activates windows, and they can't. That stays unverified until somebody tries it on a real desktop.

## Making a folder

No finding. `makeFolder()` gives the same result and the same permissions as `mkpath()` in all four places.

- **Journal:** whether the folder existed is asked before, as it was, so its permissions are set in the same case.
- **Transfer:** only the destination's own folder is made this way. `createNewFolder()`, `created` and `removeNewFolder` are unchanged.
- **Kept marks and graphics losses:** the result is used as before.
- `shell_associations.cpp` is rightly left alone.
- The new numbers in `path_writes` agree with my count: 5, 2, 11 and 2.

## Tests

- Each fault of the patch is in the line that its rows are about. Fault 8 matters in the Both view, where the focus call goes to the other window and nothing in this window changes the region.
- There are no fixed sleeps, and every wait has 10 s. The files are in a subfolder of a temporary folder, nothing is pasted or confirmed, and the trash refuses.
- No compile error found by reading.
- The program opens the list about 80 times. If it takes more than 200 s on either system, it needs fewer rows.
- `kept_marks` and `kept_marks_ui` use the shared check correctly.

## Joins

| PR | Result |
| --- | --- |
| 193 | No text conflict, and `make_folder.hpp` is the same file. 193 doesn't change the list in `path_writes`, so by reading that test is red on 193 alone too. After the join: `settings_file.cpp` 6, `window_slot.cpp` 2, `instance_router_line.cpp` 9, and no entry for `settings_recovery.cpp` and its `mkpath` |
| 205 | No text conflict. Its `holdsBack()` asks `actionPane`, which fits |
| 206 | Conflict in `tests/path_writes_tests.cpp`. The number for `kept_marks.cpp` is 6 |
| 204, 210 | No text conflict |

## Rows that count, on Linux and on Windows

- `command_from_list_ui`, all rows, with the new one
- `cfl_fault_0`, `_1`, `_2`, `_8`, `_11` and `_16`, as the handoff says. If 8 stays green, its line goes
- `b1_followup_opened_ui`, `command_list_ui`, `command_routing`, `command_handlers_ui`, `menu_target_ui`, `shortcuts_help`, `compare_panes_ui`
- `keys_ui` (`settingsButton`), `culling_ui`, `input_ui`
- `path_writes`, `kept_marks`, `kept_marks_ui`, `copy_move`, `operation_journal*`

## Unverified

Everything that needs a build or a run, a real desktop with a pane in its own window, and a system that refuses to activate a window.
