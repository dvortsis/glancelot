# KEYS handoff: BUTTON-SPACE, BACK-STOPS-FOLDER-STEP, KEY-REPEAT-PAN, CLIPBOARD-FIX, OWN-PLUGINS-FIRST

- Branch `claude/keys`, PR 191. Code tip: `eb038f95`, after two fix rounds: on `docs/verification/KEYS-REVIEW.md` (`cc7d18ef` on `claude/review-keys`) and on `docs/verification/KEYS-REVIEW-R2.md` (`1b3e85c3` on `claude/review-keys-r2`). What comes after it changes only this file.
- Exact base: `61e072264f492ac4809a5ac9353ba8cdc65ab9ce` (`lead/integrate-25` when the branch was cut). `413abfc1` merges that branch in at `8a2e2973`, without a conflict. The diff of the second round is `git diff 413abfc1 eb038f95`.
- **Nothing had been compiled or run when this was written.** The three runs below wait in the line of the Linux machine. Don't review or batch the head before the first one is green.

| Commit | Packet | Can be taken out alone |
| --- | --- | --- |
| `e107127d`, `accde217`, `79fe368f`, `755a10ee`, `eb038f95` | OWN-PLUGINS-FIRST | Yes, all five together |
| `e6e0d81a` | BACK-STOPS-FOLDER-STEP | Yes, with the test `backGoesBackWithoutTheNextFolder` |
| `6239a48f`, `142b003a` | KEY-REPEAT-PAN | Not with a plain revert. `cmake/KeysTests.cmake` and its include line must stay for the tests of the others; only its line for `ui/HeldStep.qml` goes, and the tests of this packet in `tests/keys_ui_tests.cpp` |
| `bb471103`, `24d1ae1a`, `758b6567`, `c19cb4f2` | BUTTON-SPACE: the tests of the first three packets | No: `cmake/ClipboardUiTests.cmake` uses the function that `bb471103` adds to `cmake/KeysTests.cmake` |
| `7506ebf0`, `097d1a70`, `8596b704`, `769d0354`, `6fce5fa3` | CLIPBOARD-FIX | Yes |

## What a person notices

- **Space** presses the button that has the keys, at a photo too, and the animation doesn't start as well. The base already did this (`841c011d`); this bundle adds only tests, for the toolbar, the marking bar, a notice and the comparison.
- **Back** after Next folder and Next goes straight back. The next folder no longer shows for a moment.
- **Holding Next or Previous** goes on through the photos as fast as they can be shown, and stops on release. At the end of the folder that is said once.
- **In Pan mode**, a sideways swipe or Shift+wheel moves the photo sideways.
- **Ctrl+C** copies the file, **Ctrl+Shift+C** its path.
- **Cut items** are paler and carry the word "Cut" until they are pasted or anything else is copied.
- **An old cut asks.** If another folder was opened since, Paste names the files, where they come from and where they go, and moves nothing before the answer.

## The fix round

| Review | What changed |
| --- | --- |
| B-1 | `backGoesBackWithoutTheNextFolder` raises the range to the top folder first. A second row shows that the same step reaches `c` without Back |
| B-2, N-7 | `app/main.cpp`, `app/startup_intent.cpp` and the tests of OWN-PLUGINS-FIRST |
| N-1 | A paste of what another window cut or copied says "Paste in the window where you cut or copied the files." Each mark begins with a part that belongs to one window. `docs/SUPPORTED-CAPABILITIES.md` says the same |
| N-2 | A copy that fails while another program has the clipboard lets the older list go, with the marks of a cut. A copy that is refused earlier leaves the cut as it was |
| N-3 | A folder cut in the tree gives the notice "Cut. Open another folder and paste to move it there.", also with the grid open |
| N-4, N-5 | `anOldCutAsksFirst` looks for the file's name in the question. New tests: a dialog under a held key, another window's files, a clipboard that refuses |
| N-6 | Not changed: with "loop" or "continue", a held key goes on past the end of the folder, as the setting says |

## The second fix round

| Review (R2) | What changed |
| --- | --- |
| B-1 | Nothing, on the lead's word. Decision U-8 (`docs/decisions/2026-12-22-open-1.0-decisions.md`) has a cut ask when it is older than the current folder visit, and the code does that |
| N-1 | Accepted as it is: the question names the number and both folders |
| N-3 | New test `aCutWhoseFilesAreGoneMovesNothing` |
| N-4 | `keys_ui` and `clipboard_ui` use `failOnMainThreadWarning` |
| N-5 | This file |
| The start of the app | It uses only its own parts: `src/app/own_parts.hpp`, `app/main.cpp`, `app/startup_intent.*`, `src/worker/main.cpp` and the places that open another program |

## How it works

- `ui/HeldStep.qml` keeps one wish, never a queue. `KeyInput` follows the physical key by its scan code, so Shift, Ctrl, other layouts and a changed shortcut work the same. A repeat sets the wish; the next step starts when the view has arrived. Release, or a window that loses the focus, ends it. The work per step doesn't depend on the size of the folder.
- `src/app/file_clipboard.*` puts a random mark into the system's clipboard with each list. A paste counts only while that mark is there, so it can't use a list from before another program's copy.
- A cut puts nothing there but the mark. Another program can't move the files without our checks.
- The app starts with its own parts. What names other ones is left out, and `src/app/own_parts.hpp` gives it back to the programs that are opened from the app: after the application object exists, or, for what Qt reads later, only while such a program is opened. Variables that aren't set are never touched.
- Qt gets the options that are its own and nothing else, so files and the values of other options never count as options of Qt. `QCoreApplication::arguments()` holds only those in the viewer now; nothing in `app/` or `src/app` reads it. The option `-platformpluginpath` is refused like any unknown one. The window's QML engine gets its list of module folders from the app.
- `TransferFlow.qml` counts the folders that are opened. A cut from an earlier one is old. Files that were replaced since the cut are still refused by the checks that were there before.

## Tests and faults

| Test | What takes the fix back | Expected with the fault |
| --- | --- | --- |
| `own_plugins`: `platformPlugin` | Nothing is taken out | Red, both rows |
| `own_plugins`: `platformPlugin`, row "with QT_PLUGIN_PATH" | Nothing is put back after the start (second run) | Red |
| `own_plugins`: `platformPluginArgument` | The option is known again, and Qt gets all arguments | Red, all rows |
| `own_plugins`: `leftOutForTheRun` | Nothing is taken out | Red |
| `own_plugins`: `leftOutForTheRun`, on Windows | `ownLibrariesOnly()` does nothing (Windows run) | Red, "another library" |
| `own_plugins`: `onlyQtsOptionsReachQt` | Qt gets all arguments | Red, all rows but perhaps the last, where Qt may take the name for itself |
| `own_plugins`: `qtsOptionsStillWork` | `-plugin` isn't passed on (second run) | Red |
| `own_plugins`: `qmlModules` | The engine keeps its own list | Red, all rows |
| `platform_integration`: `openedProgramsGetWhatTheAppLeavesOut` | Nothing is taken out; nothing is given back (second run) | Red in both runs, both rows |
| `keys_ui`: `backGoesBackWithoutTheNextFolder` | The old condition in `press()` | Red in the row "with Back"; the other row is green |
| `keys_ui`: `spacePressesTheButtonThatHasTheKeys` | `pressesButton` always false | Red for `settingsButton`, `cullingPick`, `cullingStar2` |
| `keys_ui`: `repeatsMakeNoQueue`, `noPhotoIsPassedUnseen` | Each repeat steps at once | At least one red |
| `keys_ui`: `aHeldKeyGoesOnUntilItIsLetGo` | The release isn't noticed | Red |
| `keys_ui`: `anotherWindowEndsIt` | No release when the window loses focus | Red |
| `keys_ui`: `aDialogEndsIt` | It isn't asked whether a dialog is open (second run) | Red |
| `keys_ui`: `nothingElseRepeats` | Buttons repeat again | Red at its last part, the held button |
| `keys_ui`: `aSidewaysSwipeMovesThePhotoSideways` | The old wheel arithmetic | Red for the sideways rows |
| `clipboard_ui`: `theKeysAreTheDecidedOnes` | The old keys | Red |
| `clipboard_ui`: `cutTilesAreMarkedUntilSomethingElseIsCopied` | Another program's copy isn't noticed | Red |
| `clipboard_ui`: `aFreshCutMovesAtOnce` | A spent cut stays in the clipboard | Red |
| `clipboard_ui`: `anOldCutAsksFirst` | An old cut runs straight through | Red, all three rows |
| `clipboard_ui`: `filesOfAnotherProgramAreNotPasted`, `anotherWindowsFilesArePastedThere` | The notices are left out | Red |
| `clipboard_ui`: `aFolderCutInTheTreeIsSaid` | Only the grid being open counts | Red |
| `clipboard_ui`: `aCutWhoseFilesAreGoneMovesNothing` | The title doesn't look at the number (second run) | Red |
| `clipboard_ui`: `aCopyThatFailsLeavesNoMarks` | The older list stays (second run) | Red, row "after a cut"; the other may be too |

The second run has the faults that the others would hide. Within a run a test can be red for a neighbour's fault. These have no fault of their own, and would be green on the base's behaviour or are covered only together with others:

- `spacePressesTheButtonThatHasTheKeys` for the notice's close button and the comparison's button: they have their own protection.
- `spacePlaysAtThePhoto`, `theEndOfTheFolderIsSaidOnce`, `itGoesOnInAComparison`. On the base a held key moves one photo, so the last one fails there by reading the code; that wasn't run.
- `aNameWithADashOpens`: such a file opened before, too.
- `aCutFileThatWasReplacedStays`: it guards checks that were there before.
- `aCopyTakesThePlaceOfTheCut`: red in the fault run only because the keys are swapped there.

## Runs

| Run | Commit | Must be |
| --- | --- | --- |
| Linux, `keys-eb038f95-plain` | The code tip, which holds `lead/integrate-25` at `8a2e2973`; all targets, the tests that load the changed files, and `diagnostics` | Green, except what is red on that base for its own reasons |
| Linux, `keys-eb038f95-faults` | The same, plus the faults; `own_plugins`, `platform_integration`, `keys_ui`, `clipboard_ui` | Red as in the table |
| Linux, `keys-eb038f95-faults2` | The same, plus the faults marked "second run" | Red only in the tests marked "second run" |
| Windows | Planned only: `own_plugins`, `platform_integration`, `diagnostics`, `keys_ui`, `clipboard_ui` and the tests around them, and one fault for `own_plugins` | Not run |

In the last full list for `lead/integrate-25` (`118d903d`), these were red without this bundle: `shortcuts_help`, `perf_enum_ui`, `docker_build_args`, `dialog_frame_ui`, `culling_ui`, `compare_panes`, `compare_follow`, `grid_header_ui`, `grid_keeps_list_ui`, `persisted_format` and one more. Fixes for some of them have come to that branch since. The runs of `24d1ae1a`, `097d1a70`, `769d0354` and `329a1ab2` were taken out of the line before they started. The review's `grid_ui` is the test `folder_grid`, and its `recovery_ux_ui` is `recovery_ux`.

`scripts/ci/pr_guard.py --base origin/lead/integrate-25 --head-ref claude/keys`: `pr_guard: code=True, 0 error(s)`.

PR 166 and PR 185 conflict in the same files with and without this bundle; for 185 that is only `app/main.cpp`.

## Files outside the rows' grants

The task grants what the rows name and what BACK-STOPS-FOLDER-STEP needs, which is `src/app/viewer_controller.cpp`. Beyond that:

- `src/app/file_clipboard.{hpp,cpp}`, `src/app/viewer_context.hpp`: the mark in the system's clipboard. No existing class could hold it without a change to a shared header.
- `src/app/viewer_controller.cpp`, for CLIPBOARD-FIX as well: Copy file writes through the same class.
- `src/app/key_input.{hpp,cpp}`, `ui/HeldStep.qml`, `ui/CompareView.qml`, `ui/UiButton.qml`: holding a key, and the same wheel arithmetic in a comparison.
- `ui/Main.qml`, `ui/CompareFlow.qml`, `ui/ShownPhotos.qml`: thin calls.
- `app/main.cpp`, `app/startup_intent.{hpp,cpp}`, `src/app/own_parts.hpp`, `src/worker/main.cpp`, `src/app/platform_integration.cpp`, `src/app/about_links.cpp`, `src/app/file_associations.cpp`, `cmake/OwnPluginsTests.cmake`, `tests/own_plugins_tests.cpp`, `tests/platform_integration_tests.cpp`: item 5 of the task and of both fix rounds.
- `tests/grid_ui_tests.cpp`: two expected keys.
- `docs/runbooks/*`, `docs/SUPPORTED-CAPABILITIES.md`, `translations/glancelot_en_XA.ts`: the new keys, the question and 9 new strings. `lupdate` isn't installed here, so a script added the strings and `translations/pseudolocalize.py` filled them.

## Failure and cancellation cases

Covered by tests: release during a slow decode, loss of focus while the key is down, the end of the folder, another program's copy between cut and paste, Cancel at the question (the cut stays), a cut file that was replaced, a cut whose files are all gone. Also covered: another program holds the clipboard while a copy is written, through a switch for tests in `FileClipboard`. A cut that fails the same way has no test of its own.

## Decisions taken

- The keyboard's own repeat rate sets the pace. Only Next and Previous go on, also in a comparison. A timer of our own would go on after a lost release.
- A held Return or Space no longer presses a button again and again.
- A cut is old as soon as another folder was opened (decision U-8). So the question also comes in the usual order: cut, open the other folder, paste. Choosing another folder in the tree without opening it doesn't ask.
- "Move here" has the focus in that question, as in the app's other questions that name what happens.
- Files copied in another program aren't pasted. A notice says so; before, nothing happened.
- A cut isn't offered to other programs. So cut here and paste in Explorer does nothing.
- Saved shortcuts aren't changed. Whoever set a key keeps it.
- A word marks cut items, not only a paler picture, and screen readers hear "cut".

- A paste says something only about what another window or program has there. After a copy that failed here, it says nothing more.

- On Windows, a terminal that the app opens gets the usual search for libraries. What the shell opens keeps the app's, because the shell loads libraries into this process meanwhile.

## Open questions for the lead

1. Should files copied in another program be pasted as a copy? That would be a packet of its own.
2. If the window in which files were cut is closed, its mark can stay in the clipboard on Windows. Another window then still says to paste there. Cutting again helps. Clearing a cut when its window closes would be a small change of its own.

3. The Linux start script sets `LD_LIBRARY_PATH` to the package's Qt, and a file manager or terminal that the app opens takes that over. By reading, a program that needs a newer Qt 6 than the package's could then fail to start. Not seen, not tried, not changed here. `src/app/shell_associations.cpp` already removes the variable for its own tool; the same in `platform_integration.cpp` would do.

## Left as it is, on the lead's word

- `LD_LIBRARY_PATH`, which the Linux start script passes on (question 3), and the variables that safe mode sets: 1.1.
- Setups that find QML modules only through variables: the app doesn't use those variables.

## Unverified

- Everything until the runs are in. All of it on Windows, above all the real clipboard: the tests use the one inside the offscreen platform.
- On Windows, two lines have no test and no fault of their own: `SetDllDirectoryW` in `src/worker/main.cpp`, and `StartingDirectly`, which gives a terminal the usual setting back.
- A real keyboard, trackpad and screen reader.
- Holding a key through 100,000 photos wasn't measured. The claim about work per step comes from reading the code.
- On Windows, Alt together with a wheel that is really sideways can't be told from Alt with an ordinary wheel; it moves the photo up or down.

UI skills used: application-interface-design, iconography-ui, typography-ui. No red runs to add to the list yet.
