# WINDOW-START-COST: a window opens faster than before batch 22

Branch `claude/window-start`, base `lead/integrate-25` at `96f96d4f`. Two fixes and one test, no QML changed.

## What was slow

Measured on the Linux machine, offscreen, at `9274a7a4` against `main` before batch 22 (`23a067d7`): one window took 1063 ms then and 1509 to 1559 ms with batch 25 (median of 20 windows each, noise about 50 ms). In the app itself the first picture came after 1448 ms instead of 1091 ms.

| Cause | Cost of a window before the fix | Old or new |
|---|---|---|
| The list of commands was made anew for each element that a QML loop takes from it. Four loops (keys, command names, Settings, list of shortcuts) go through 167 commands. | about 580 ms, by Qt's profiler | Old, but it grows with the square of the number of commands, and batches 22 to 25 added 29. |
| Reading the settings compared every pair of commands and looked both scopes up in the whole registry first, also for keys that have nothing in common. | about 40 of the 82 ms that the services take (42 ms before) | Old, and it grows with the third power. |
| Settings makes a row with four controls for each command, before anyone opens it. | 134 ms | Old, grows with the commands. |
| New bars, menus and marks (CullingBar, MarkFilterMenu, RecoveryState, SavingMarks). | about 120 ms together | New, and seen at the start or on the first right click. |

The profiler makes everything slower, so its 580 ms are a share and not a promise. The run below measures it.

## What changed

- `ViewerController::commands()` keeps its list until a shortcut or the language changes. It compares the shortcuts themselves, so no place that changes them has to remember to say so.
- `bindingsCollide()` compares the keys first and then the scopes. The answer is the same.

Changing a shortcut in Settings ran the same four loops, so that gets faster too.

## Before and after

Linux, `b0cfe456`, tag `measure2`: one build with switches that turn each fix off, offscreen, 20 windows each after the first one, in turns. Every process had both variables of `claude/qml-gc-crash` set (`QV4_FORCE_INTERPRETER=1`, `QV4_GC_TIMELIMIT=0`), the old commit included. Median in ms:

| | One window | Services | QML made |
|---|---|---|---|
| `main` before batch 22 | 1039 | 42 | 815 |
| Batch 25, without the fixes | 1642 | 87 | 1287 |
| Only the list kept | 771 | 84 | 459 |
| Only the keys compared first | 1482 | 3 | 1232 |
| **Batch 25, with both fixes** | **698** | 3 | 459 |

So a window opens 944 ms sooner than without the fixes, and a third sooner than before batch 22. The first window of a process took 1532 to 2673 ms without the fixes and 754 to 974 ms with them. All 19 programs of the run passed.

Windows, the same commit and the same switches (offscreen, 20 windows each): 1868 ms before batch 22, 2599 ms in batch 25 without the fixes, **1501 ms with both**. The app with its compiled QML shows its first photo 1028 ms after its start, 2097 ms without the fixes and 1458 ms before batch 22 (Linux: 894, 1700 and 1256 ms). Twelve starts each.

## The check that stays

`window_start_ui`, one window:

- While the window opens, the names of commands are asked for at most three times each. Without the fix it is about 660 times each.
- The list follows a changed shortcut, "restore defaults" and a new language.
- At most 30,000 objects are made with the window. There were 27,851 at `9274a7a4` and 21,801 before batch 22. The message lists them by component, and the same line is in the log of a green run.

The order of the two comparisons in `bindingsCollide()` has no check, because nothing that a test can count differs.

## Runs

Queued at `b0cfe456`, both open:

- **Plain, with the measurement** (`measure2`), all expected green: `window_start_ui`, `window_slots`, `command_routing`, `command_handlers_ui`, `command_list_ui`, `shortcuts_help`, `input_layout_ui`, `input_ui`, `ui_settings`, `persisted_format`, `recovery`, `recovery_startup`, `culling_controller`, `translation_coverage_ui`, `literal_text_ui`, `dialog_frame_ui`, `reference_pin`, `portable_settings`, `window_start_measure` (prints only).
- **Faults** (`faults`). The patch gives every icon 12 more items, so the object limit is red in all four tests, and its message names the components. Besides that:

| Test | Also red |
|---|---|
| `window_start_ui` | nothing |
| `window_start_ui_made-each-time` | `theCommandListIsMadeOnceForTheWindow` |
| `window_start_ui_shortcuts` | `theCommandListFollowsTheShortcuts` |
| `window_start_ui_language` | `theCommandListFollowsTheLanguage` |

Windows: a plan with the same runs is ready, and nothing has run there. The measurement can build the old commit only where CMake finds Qt without help; else it says so and compares before and after alone.

## Files

`src/app/viewer_controller.cpp`, `src/app/binding_validation.hpp`, `tests/window_start_ui_tests.cpp`, `cmake/WindowStartTests.cmake`, one include line in the root `CMakeLists.txt` (granted), this file. No text that a person sees changed, so no translations.

## Decisions taken

- **The dialogs are still made with the window.** Settings on first use would save more, but it takes more than 100 ms to make, so it would have to be built in idle steps. That touches the focus, `modalOpen`, the handlers of the diagnostics folder and about 20 test programs, in files that four open branches change. The second table of the run says what it would bring.
- **The shared table for icons was left out.** One measurement showed 74 ms less, with 50 ms of noise. The profiler finds no such cost. It is measured again in the same run.
- **The list isn't made shorter for the key loops.** With the list kept, each read is a copy of a pointer.

## Open

- `folder_grid` wasn't put in the run, because it takes almost five minutes. The next joined run shows its time (286 s in batch 25).
- The limit of 30,000 objects leaves room for about 2,100. Branches that are still open may use some of it.

## Open questions for the lead

None.
