# KEYS review, round 2: PR 191

**Verdict: CHANGES REQUIRED.** One blocking point, in the paste of a cut. The two blocking points of the [first review](KEYS-REVIEW.md) are fixed, by reading.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of these packets and didn't write the first review.
- **Reviewed:** `git diff 097d1a70 769d0354` on `claude/keys`, what it touches, and how `329a1ab2cd1ba16196f9727a69b77b01011f1e02` joins it with `lead/integrate-25`.
- **Method:** reading only, also in the source of Qt 6.8.3. Nothing of this head had been compiled or run, and the logs of its runs were still empty. Reading found no compile error. The verdict on everything except that point depends on the runs named at the end.

## Blocking

### B-1. A cut can be pasted in another folder without the question (CLIPBOARD-FIX)

The decision of January 2, 2027 is: after a cut, a paste in another folder asks every time ([2027-01-02-lead-decisions.md](../decisions/2027-01-02-lead-decisions.md)). The code asks only if another folder was opened since the cut (`old`, `ui/TransferFlow.qml:139`). It doesn't compare the folder of the cut with the one that is pasted into. Two ordinary ways go past the question:

1. Cut a photo in the grid, go to the folder tree, move to another folder with the arrow keys and press Ctrl+V. The paste goes into the folder under the cursor (`:510-511`). No folder was opened, so the photo moves at once. One row too far, and it lands in the wrong folder without having been named.
2. Cut a folder in the tree, click into the grid and press Ctrl+V. That folder moves into the open one at once.

`aFreshCutMovesAtOnce` (`tests/clipboard_ui_tests.cpp`) expects the first way. `docs/SUPPORTED-CAPABILITIES.md:153` and the handoff ("Choosing another folder in the tree without opening it doesn't ask") describe it.

**Fix:** let every paste of a cut ask. A paste into the cut's own folder ends earlier with its notice (`alreadyHere`), so it still doesn't ask. `old` is then the same as `move`, and the counting of visits (`visit`, `folderShown`, `clipboardVisit`, `request.visit`) can go. Turn `aFreshCutMovesAtOnce` into a test that the question comes in both ways above, with the file and both folders named, and keep its check that the clipboard is empty after the move. Correct the two documents. Other tests that paste a cut and expect no question need the extra press: look through `asset_group_ui`, `operation_journal_ui`, `b1_followup_ui`, `compare_panes_ui`, `mark_filter_ui` and `shown_file_identity_ui`.

## Notes

- **N-1.** The question names five items, or three in a low window, and then "and 12 more". With a large cut, not every file is named. The number is right. The lead decides whether that is enough.
- **N-2.** What is cut in the folder tree is remembered only by its path (`actionSeen()` gives nothing for the tree, `ui/Main.qml:688`). If another folder has taken that name since, it is the one that moves. With B-1 fixed, it is at least named first.
- **N-3.** A cut whose files are all gone has no test. By reading, a dialog says "Nothing can be moved" and gives the reason for each file, and nothing moves.
- **N-4.** `keys_ui` and `clipboard_ui` call `QTest::failOnWarning` themselves. The joined base brings `failOnMainThreadWarning` (`tests/main_thread_warnings.hpp`), because the other one isn't made for warnings from other threads. Use it in both.
- **N-5.** The handoff still lists the question about asking each time as open, and names the runs of `769d0354`, which were taken out of the line.

## The points of the first review

| Point | Result by reading |
| --- | --- |
| B-1, the test for Back | Fixed. The range is raised to the top folder first, and the second row shows that the same step reaches `c`. With the old condition, the row "with Back" has to be red |
| B-2, private | Fixed. Each test now has a reason to fail |
| N-1, two windows | Fixed. Each mark begins with a part of its own for each window. A cut or copy of another window gives the notice and moves nothing. A new cut in one window ends the cut in the other |
| N-2, a copy that fails | Fixed. The older list and its marks go, but only if the clipboard no longer counts for it |
| N-3, a folder cut in the tree | Fixed. The notice comes also with the grid open |
| N-4, N-5, tests | Fixed, except for the clipboard of the real system |

## What else I checked

| Question | Result by reading |
| --- | --- |
| Does the app still start in each way that it is used? | By reading, yes. It takes its plugins from its own folder, and an installed, unpacked or built app finds the same files as on the base |
| Programs that are opened from the app | They get the variables as they were |
| Is a file moved that the person didn't see named? | Yes, in two cases: through B-1, and with more than five items (N-1) |
| A key held while a folder opens | It waits until the folder is there, and then goes on with one step at a time. Nothing is changed by it |
| A key held while a dialog opens | The step ends, and goes on only after a new press. Escape ends it as well |
| A held Return or Ctrl+V | Commands other than Next and Previous don't repeat, and a repeat doesn't press "Move here" |
| A paste while a folder is still opening | It goes to the folder that is still shown, and a question names that folder |
| The join with `lead/integrate-25` | The two fit. In `ui/PhotoGrid.qml` the cut mark and the new rating are separate properties of a tile. `ui/TransferFlow.qml` has both changes in different functions. The command registry and the clipboard class are changed on one side only |

## What the runs have to show

The next head needs runs of its own. For the parts that stay as they are, the lead checks these.

- **`keys-329a1ab2-plain`:** every target compiles. Green: `own_plugins`, `keys_ui`, `clipboard_ui`, `input_ui`, `folder_grid`, `command_routing`, `command_handlers_ui`, `menu_target_ui`, `mark_filter_ui`, `asset_group_ui`, `operation_journal_ui`, the `b1_followup` programs, `compare_panes_ui`, `handed_paths`, `copy_move`, `recovery_startup`, `translation_coverage_ui`, `diagnostics`.
- **`keys-329a1ab2-faults`:** red in `backGoesBackWithoutTheNextFolder` (only the row "with Back"), `platformPlugin` (both rows), `platformPluginArgument` (all rows), `qmlModules` (all three rows), `anOldCutAsksFirst`, `anotherWindowsFilesArePastedThere` and `aFolderCutInTheTreeIsSaid`, and in the other rows of the handoff's table.
- **`keys-329a1ab2-faults2`:** red in `aDialogEndsIt`, `aCopyThatFailsLeavesNoMarks` (both rows, because the older copy stays in the list too) and `platformPlugin` (row "with QT_PLUGIN_PATH"), and nowhere else.
- **`win-keys-329a1ab2`:** the same programs compile and are green on Windows. `own_plugins` has to be among them, because the start has lines that only Windows compiles.

## Unverified

- Everything until the runs are in.
- The real clipboard of Windows with two windows, a real keyboard, and how the question looks.
- A start from a path with other letters than ASCII, from a link and from a mapped drive. By reading nothing changes there, but no test does it.
