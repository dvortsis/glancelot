# KEYS handoff: BUTTON-SPACE, BACK-STOPS-FOLDER-STEP, KEY-REPEAT-PAN, CLIPBOARD-FIX, OWN-PLUGINS-FIRST

- Branch `claude/keys`, PR 191. Code tip: `097d1a70e845c7b0296d4b2de62a24418fe64029`; what comes after it changes only this file.
- Exact base: `61e072264f492ac4809a5ac9353ba8cdc65ab9ce` (`lead/integrate-25` when the branch was cut).
- **Nothing has been compiled or run when this was written.** Both runs below wait in the line of the Linux machine. Don't review or batch the head before the first one is green.

| Commit | Packet | Can be taken out alone |
| --- | --- | --- |
| `e107127d` | OWN-PLUGINS-FIRST | Yes |
| `e6e0d81a` | BACK-STOPS-FOLDER-STEP | Yes, with the test `backGoesBackWithoutTheNextFolder` |
| `6239a48f` | KEY-REPEAT-PAN | Not with a plain revert. `cmake/KeysTests.cmake` and its include line must stay for the tests of the others; only its line for `ui/HeldStep.qml` goes, and the tests of this packet in `tests/keys_ui_tests.cpp` |
| `bb471103`, `24d1ae1a` | BUTTON-SPACE: the tests of the first three packets | No: `cmake/ClipboardUiTests.cmake` uses the function that `bb471103` adds to `cmake/KeysTests.cmake` |
| `7506ebf0`, `097d1a70` | CLIPBOARD-FIX | Yes |

## What a person notices

- **Space** presses the button that has the keys, at a photo too, and the animation doesn't start as well. The base already did this (`841c011d`); this bundle adds only tests, for the toolbar, the marking bar, a notice and the comparison.
- **Back** after Next folder and Next goes straight back. The next folder no longer shows for a moment.
- **Holding Next or Previous** goes on through the photos as fast as they can be shown, and stops on release. At the end of the folder that is said once.
- **In Pan mode**, a sideways swipe or Shift+wheel moves the photo sideways.
- **Ctrl+C** copies the file, **Ctrl+Shift+C** its path.
- **Cut items** are paler and carry the word "Cut" until they are pasted or anything else is copied.
- **An old cut asks.** If another folder was opened since, Paste names the files, where they come from and where they go, and moves nothing before the answer.

## How it works

- `ui/HeldStep.qml` keeps one wish, never a queue. `KeyInput` follows the physical key by its scan code, so Shift, Ctrl, other layouts and a changed shortcut work the same. A repeat sets the wish; the next step starts when the view has arrived. Release, or a window that loses the focus, ends it. The work per step doesn't depend on the size of the folder.
- `src/app/file_clipboard.*` puts a random mark into the system's clipboard with each list. A paste counts only while that mark is there, so it can't use a list from before another program's copy.
- A cut puts nothing there but the mark. Another program can't move the files without our checks.
- `TransferFlow.qml` counts the folders that are opened. A cut from an earlier one is old. Files that were replaced since the cut are still refused by the checks that were there before.

## Tests and faults

| Test | What takes the fix back | Expected with the fault |
| --- | --- | --- |
| `own_plugins`: `platformPlugin` | `qunsetenv` removed | Red |
| `keys_ui`: `backGoesBackWithoutTheNextFolder` | The old condition in `press()` | Red |
| `keys_ui`: `spacePressesTheButtonThatHasTheKeys` | `pressesButton` always false | Red for `settingsButton`, `cullingPick`, `cullingStar2` |
| `keys_ui`: `repeatsMakeNoQueue`, `noPhotoIsPassedUnseen` | Each repeat steps at once | At least one red |
| `keys_ui`: `aHeldKeyGoesOnUntilItIsLetGo` | The release isn't noticed | Red |
| `keys_ui`: `anotherWindowEndsIt` | No release when the window loses focus | Red |
| `keys_ui`: `nothingElseRepeats` | Buttons repeat again | Red at its last part, the held button |
| `keys_ui`: `aSidewaysSwipeMovesThePhotoSideways` | The old wheel arithmetic | Red for the sideways rows |
| `clipboard_ui`: `theKeysAreTheDecidedOnes` | The old keys | Red |
| `clipboard_ui`: `cutTilesAreMarkedUntilSomethingElseIsCopied` | Another program's copy isn't noticed | Red |
| `clipboard_ui`: `aFreshCutMovesAtOnce` | A spent cut stays in the clipboard | Red |
| `clipboard_ui`: `anOldCutAsksFirst` | An old cut runs straight through | Red, all three rows |
| `clipboard_ui`: `filesOfAnotherProgramAreNotPasted` | The notice is left out | Red |

All faults are in one patch, so a test can be red for a neighbour's fault. These have no fault of their own, and would be green on the base's behaviour or are covered only together with others:

- `spacePressesTheButtonThatHasTheKeys` for the notice's close button and the comparison's button: they have their own protection.
- `spacePlaysAtThePhoto`, `theEndOfTheFolderIsSaidOnce`, `itGoesOnInAComparison`. On the base a held key moves one photo, so the last one fails there by reading the code; that wasn't run.
- `aCutFileThatWasReplacedStays`: it guards checks that were there before.
- `aCopyTakesThePlaceOfTheCut`: red in the fault run only because the keys are swapped there.

## Runs

| Run | Commit | Must be |
| --- | --- | --- |
| Linux, `keys-097d1a70-plain` | The code tip, plus `lead/integrate-25` up to `e9f1f54e` as a patch; all targets, and the tests that load the changed files | Green, except what is red on the base for its own reasons |
| Linux, `keys-097d1a70-faults` | The same, plus the faults; three programs | Red as in the table |
| Windows | Planned only: `keys_ui`, `clipboard_ui` and the tests around them | Not run |

In the last full list for `lead/integrate-25` (`118d903d`), these were red without this bundle: `shortcuts_help`, `perf_enum_ui`, `docker_build_args`, `dialog_frame_ui`, `culling_ui`, `compare_panes`, `compare_follow`, `grid_header_ui`, `grid_keeps_list_ui`, `persisted_format` and one more. Fixes for some of them have come to that branch since. Two runs of `24d1ae1a` were taken out of the line before they started.

`scripts/ci/pr_guard.py --base origin/lead/integrate-25 --head-ref claude/keys`: `pr_guard: code=True, 0 error(s)`.

Against the newest `lead/integrate-25` (`e9f1f54e`), the branch merges without a conflict. PR 186 merges without a conflict too. PR 166 and PR 185 conflict in the same files with and without this bundle; for 185 that is only `app/main.cpp`.

## Files outside the rows' grants

The task grants what the rows name and what BACK-STOPS-FOLDER-STEP needs, which is `src/app/viewer_controller.cpp`. Beyond that:

- `src/app/file_clipboard.{hpp,cpp}`, `src/app/viewer_context.hpp`: the mark in the system's clipboard. No existing class could hold it without a change to a shared header.
- `src/app/viewer_controller.cpp`, for CLIPBOARD-FIX as well: Copy file writes through the same class.
- `src/app/key_input.{hpp,cpp}`, `ui/HeldStep.qml`, `ui/CompareView.qml`, `ui/UiButton.qml`: holding a key, and the same wheel arithmetic in a comparison.
- `ui/Main.qml`, `ui/CompareFlow.qml`, `ui/ShownPhotos.qml`: thin calls.
- `app/main.cpp`, `cmake/OwnPluginsTests.cmake`, `tests/own_plugins_tests.cpp`: item 5 of the task.
- `tests/grid_ui_tests.cpp`: two expected keys.
- `docs/runbooks/*`, `docs/SUPPORTED-CAPABILITIES.md`, `translations/glancelot_en_XA.ts`: the new keys, the question and 8 new strings. `lupdate` isn't installed here, so a script added the strings and `translations/pseudolocalize.py` filled them.

## Failure and cancellation cases

Covered by tests: release during a slow decode, loss of focus while the key is down, the end of the folder, another program's copy between cut and paste, Cancel at the question (the cut stays), a cut file that was replaced. Written but without a test: another program holds the clipboard while we write. Then nothing counts as cut or copied, and a notice says so.

## Decisions taken

- The keyboard's own repeat rate sets the pace. Only Next and Previous go on, also in a comparison. A timer of our own would go on after a lost release.
- A held Return or Space no longer presses a button again and again.
- A cut is old as soon as another folder was opened. So the question also comes in the usual order: cut, open the other folder, paste. This is the careful choice, not the only one: the row's own example, "navigate away and back", is two changes of folder. Choosing another folder in the tree without opening it doesn't ask.
- "Move here" has the focus in that question, as in the app's other questions that name what happens.
- Files copied in another program aren't pasted. A notice says so; before, nothing happened.
- A cut isn't offered to other programs. So cut here and paste in Explorer does nothing.
- Saved shortcuts aren't changed. Whoever set a key keeps it.
- A word marks cut items, not only a paler picture, and screen readers hear "cut".

## Open questions for the lead

1. Should an ordinary cut, open folder, paste ask each time? As built it does, and that costs one press of Return. Asking only after a second change of folder would fit the row too. It is one condition in `paste()` of `ui/TransferFlow.qml`, and one row of `anOldCutAsksFirst`.
2. Should files copied in another program be pasted as a copy? That would be a packet of its own.

## Unverified

- Everything until the runs are in. All of it on Windows, above all the real clipboard: the tests use the one inside the offscreen platform.
- A real keyboard, trackpad and screen reader.
- Holding a key through 100,000 photos wasn't measured. The claim about work per step comes from reading the code.
- On Windows, Alt together with a wheel that is really sideways can't be told from Alt with an ordinary wheel; it moves the photo up or down.

UI skills used: application-interface-design, iconography-ui, typography-ui. No red runs to add to the list yet.
