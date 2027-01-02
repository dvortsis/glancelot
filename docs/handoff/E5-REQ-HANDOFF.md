# E5-REQ handoff

Written for: the lead and the reviewer of batch 21. Implementer: a Claude Code (Opus) subagent. It did not review this packet.

**It has run on Linux, as part of batch 21, and never on Windows.** In the joined run two of the 18 functions in `input_layout_ui` were red, both through the test itself. With the fix from `claude/e5-batch21-fix` all 18 are green. The packet is approved by reading (docs/verification/E5-REQ-REVIEW.md on `claude/review-e5-req`, at the code tip). What is still open is marked "PENDING" below.

| | |
| --- | --- |
| Branch / PR | `claude/e5-req`, PR 147 |
| Base | cut from `d3abeefe07cc42a3851c252973946f5dd9123d32` (`origin/main` at the time), not stacked; `main` at `f4e12ffd4269d366a3b109b52006ebd97c2b7313` is merged in by `0d2fa3e8` |
| Code tip | `7c41b04fe52f64e127fddb044b133a81cf12eb19`. The commit after it has only this file and one correction in `docs/runbooks/keyboards.md` |
| In the batch | `lead/integrate-21`, merged by `bbb7e85f`; the fix by `e0dbce14` |
| Fix after the joined run | `claude/e5-batch21-fix`, PR 175, cut from the batch at `432590a8`. Only `tests/input_layout_ui_tests.cpp` and this file change: `59b5337d62350188b476ddeb8337edf8d2896945` |

`0d2fa3e8` holds the merge with `main` and the fixes for the first review in one commit. `git show --remerge-diff 0d2fa3e8` shows the fixes alone.

Skills: application-interface-design was read before the QML edits; layout-spacing, typography-ui and component-geometry after them, before the code was complete. Nobody has seen the result on a screen.

## What the person sees

- A shortcut has the name of the character that the key types, on any layout, and it runs. Shift+1 on a US keyboard used to be saved as `Shift+!`, which never ran.
- Typing a character with AltGr runs no Ctrl+Alt command on Windows. Where AltGr types nothing, the press stays Ctrl+Alt, as before.
- While an input method composes text, no shortcut runs. Enter and Escape end the composition and nothing else.
- While recording, a combination that the system keeps gives its reason, and so does `?`, which opens the list of shortcuts. Nothing is bound, and recording goes on.
- A shortcut that another command has asks one question beside the recorder: "Keep it as it is" or "Take it over". It names both commands, and nothing changes before the answer.
- Enter accepts a recording. On `main` it cancels it.
- "Actual size while held" ends when its key goes up, on any layout, and the key runs nothing else meanwhile.
- A settings file from the other system loads. Its favorites stay word for word, say "Not available here", and no drive is asked for them.

The rule, what falls back and why: docs/decisions/2026-12-31-keyboard-layouts.md.

## Changed by the lead in the batch

`dbcf6d63` renames the private `Item::rename()` in `src/app/favorites_model.cpp` to `setAlias()`. The behaviour is the same. According to its message, the test `path_writes` takes a call named `rename` for the rename of a file without a stated reason, and fails. The commit is reviewed in BATCH-21-REVIEW.md (`claude/review-batch-21`) and isn't on this branch, so expect `path_writes` to fail on `7c41b04f` alone.

- **Cause:** my name for a function that changes a name in memory only.
- **Lesson:** don't name a method `rename`, `remove` or `copy` unless it changes a file. `path_writes` looks for the word.

## Decisions taken

1. The question is beside the recorder, so `ui/ShortcutConflictView.qml` doesn't exist. Alternative: a window of its own, which says the same.
2. `?` is refused, and isn't turned into a command. Alternative: a command with a default, which needs changes in the QML of both windows.
3. Qt's private `QKeyMapper::possibleKeys()` tells which names the lookup tries for a press. No public function does, and the app links that module already.
4. An old `Shift+!` is read as `!`, unless another command has that one. The file isn't rewritten for it. `Shift+1` is left alone, because it works on a US keyboard.
5. A hold compares the scan code, and the key code where the system gives none.
6. Enter with no key recorded yet cancels, as on `main`, so plain Enter can't be recorded.
7. A combination that the system keeps is refused only while recording. A saved one is left alone.
8. Undo after a settings reset or import (UX-17) is left out: docs/decisions/2026-12-22-open-1.0-decisions.md moves it to 1.1.

## Failure and cancellation cases in the tests

All in `tests/input_layout_ui_tests.cpp` (test `input_layout_ui`), with the real `ui/Main.qml` and Qt's real shortcut lookup. The keyboards are generated.

- **Recording:** a refusal after the first step of a chord; focus lost while Alt is down; Enter with no key yet; repeats of a held key before and after the answer.
- **The question:** Escape, the button, a new search, and a change of the shortcut that it names all leave everything as it was. If taking over fails, the other command gets its shortcut back.
- **Old settings:** `Shift+!` where another command has `!`; `?` and `Shift+?`, alone or in a chord; the file's text stays.
- **Compositions:** Enter, Escape and a function key, in a dialog and in the address field.
- **Holds:** Shift up first, a repeat that isn't marked as one, another key's tap, and a release that never comes.
- **Settings files:** a fixed file of each system, loaded and imported on either one, and then changed there.

## Test results

### Joined run of batch 21

`b21-432590a8` (Linux, offscreen, the batch at `432590a8`): 66 programs, 63 passed. Red: `input_layout_ui`, `hidden_items_ui` and `fs_watch`. The last two aren't tests of this packet and aren't looked into here.

```text
50/58 Test #111: command_list_ui ..................   Passed   43.56 sec
52/58 Test #116: dialog_frame_ui ..................   Passed   44.29 sec
57/58 Test #120: input_layout_ui ..................***Failed   52.70 sec
3/8 Test  #13: input_ui .........................   Passed   73.47 sec
FAIL!  : InputLayoutUiTests::aCompositionKeepsItsKeys() 'compose(typed)' returned FALSE. ()
   Loc: [/src/tests/input_layout_ui_tests.cpp(548)]
FAIL!  : InputLayoutUiTests::aFavoriteOfTheOtherSystemIsNotOpened() 'row->parentItem()->parentItem()->hasActiveFocus()' returned FALSE. ()
   Loc: [/src/tests/input_layout_ui_tests.cpp(728)]
Totals: 16 passed, 2 failed, 0 skipped, 0 blacklisted, 52664ms
```

Also passed, among the programs that the packet touches: `viewer_acceptance`, `viewport`, `ui_settings`, `favorites`, `shortcuts_help`, `recovery`, `recovery_startup`, `recovery_controller`, `contract_headers`, `command_routing`, `command_handlers_ui`, `translation_coverage_ui`, `literal_text_ui`, `high_contrast_ui`, `path_writes` and `window_slots`.

### The two red functions

Both are faults of the test. The app doesn't change.

1. `aCompositionKeepsItsKeys`
   - **Cause:** the folder panel takes the keyboard one turn of the event loop after it appears. The test had given it to the address field before that. Its first key press let the event loop run, the panel took the keyboard, and the next composition went to the folder list. A person can't reach the field within that one turn.
   - **Lesson:** the one of `panel-takes-the-keyboard-late` in `docs/RED-RUNS.yaml`: after showing a panel that takes the keyboard, wait until it has it.
   - **Fix:** the test waits for the folder list's focus, and then types into the field with a key instead of setting its text.
2. `aFavoriteOfTheOtherSystemIsNotOpened`
   - **Cause, inferred from the code:** the test clicked as soon as the row had a size, before the panel's nested layouts had put it in its place, so the click missed it. Nothing in the window lies above the panel that could take the click.
   - **Lesson:** before a click into a panel that has just appeared, run the pending layout and click only once the target stays in its place. Let the failed wait print the places and the focus.
   - **Fix:** the test does so.

### Run with the fix

`b21-e0dbce14-fixes` (Linux, offscreen, the batch with the fix at `e0dbce14`): all 16 programs passed, and the run ended with `TT EXIT 0`. The ones of this packet:

```text
 3/14 Test  #27: favorites ........................   Passed    0.28 sec
 6/14 Test  #86: path_writes ......................   Passed    0.08 sec
13/14 Test #120: input_layout_ui ..................   Passed   25.26 sec
1/2 Test #13: input_ui .........................   Passed   72.50 sec
```

The fix of the second function waits for the panel's focus and for its layout. The run shows that both together are enough, not which of them was missing.

None of my own runs without faults got as far as building. They were taken out of the line when the code changed or when a joined run took their place.

## Fail-before evidence

The joined run above shows both fixed waits failing without the fix. For the other checks:

<!-- PENDING: fault run e5-59b5337d-faults -->
**PENDING.** The fault run waits in the line, on the fix commit, so that the two functions can only fail through a fault. It replaces the one at `7c41b04f`, which never started. It puts these faults into the code at once. The right column is what should fail, not what has failed:

| Fault | Test that should fail |
| --- | --- |
| The old AltGr rule, which trusts the text | `eachLayoutNamesItsKeys` |
| Print Screen missing from the system's combinations | `theSystemsOwnCombinations` |
| Recording and `keyStep()` name keys as on `main` | `whatIsRecordedIsShownAndRuns` |
| No check for the system's combinations while recording | `aSystemCombinationSaysSoAndBindsNothing` |
| No check for `?` | `aRecordedQuestionMarkIsRefused`, `aSavedQuestionMarkLeavesTheWindowItsKey` |
| No guard for compositions | `aCompositionKeepsItsKeys` |
| The question survives a change of shortcuts | `aTakenShortcutAsksOnce` |
| A hold ends by key code | `aHoldEndsWithItsPhysicalKey` |
| The held key isn't taken | `aHeldKeyRunsNothingElse` |
| `setBinding()` takes the other shortcuts from the file as they are | `anOldShiftedSymbolWorksAgain` |
| An old shortcut is renamed even if the new name is taken | `anOldShortcutTakesNoOtherOnesKey` |
| Paths of the other system are treated as this system's | `aSettingsFileOfEachSystem`, `aFavoriteOfTheOtherSystemIsNotOpened` |
<!-- /PENDING -->

- **Limit:** a test function stops at its first failure, so the run proves that one check in each function, not the later ones.
- **Not in the Linux run:** `altGrTypesAndRunsNothing`, which has a fault only for Windows, and `whatCountsAsTaken`. Three more fault patches for Windows cover them, and also Enter that cancels a recording, repeats after the answer, and old shortcuts that aren't read under their new name. They haven't run either.
- **No fault:** `theGeneratedKeysAreTheSystemsOwn` (Windows only) compares the made-up keyboards with the real layouts. It checks the test's own data.

## Grant check

`git diff --name-only f4e12ffd..7c41b04f` gives 21 files.

- **Granted in the queue row or the brief:** `CMakeLists.txt` (one line), `cmake/InputLayoutTests.cmake`, `docs/WORK-QUEUE.yaml` (own row), `tests/input_layout_ui_tests.cpp`, `translations/glancelot_en_XA.ts`, `ui/SettingsDialog.qml`, `ui/ShortcutRecorder.qml` (the recorder's own file).
- **Granted by the lead while the work went on:** `src/app/key_rules.hpp`, `src/app/key_input.{cpp,hpp}`, `src/app/viewer_context.hpp`, `src/app/viewer_controller.cpp`, `src/app/command_registry.cpp`, `src/app/favorites_model.cpp`, `src/render/image_canvas.cpp`, `ui/FolderTree.qml`, `ui/UiButton.qml` (key handlers).
- **Beyond the words of a grant:** in `src/render/image_canvas.cpp` also one line each in `beginHold()` and `unwatchHold()` and an include, and one member in `src/render/image_canvas.hpp`. The filter is installed only once the hold has begun, so it can't see the first press itself.
- **Documents:** the decision that the brief asks for, and `docs/runbooks/keyboards.md` with its row in the README, which the lead asked for after the first review.

## Unverified

- **Everything on Windows**, compiling with MSVC included, and the fault run, until its marked place is filled.
- **Windows:** the AltGr guard in the real app, a Linux favorite kept word for word, the texts with "Win+", and the made-up keyboards against the real layouts need the Windows run.
- **Real keyboards.** The tests run offscreen, where Qt's Windows keyboard code isn't loaded, so no run proves what Windows sends for AltGr. An earlier version had the wrong value for it, and only reading Qt's source showed that.
- **Real input methods, Alt+Tab and the Windows key while recording**, and holds on a real key. docs/runbooks/keyboards.md has the steps for these and for the layouts.
- **Linux desktops:** X11, Wayland, and which combinations each desktop keeps.
- **Screen readers.** The tests check the role, the name and the description, not what is said.
- **The cost of the command list** with a recorder in each row. The question itself is loaded only while it is asked.

## Known limits

- The AltGr guard lets a press through if any command has the typed character in any step. With `[` bound by default, AltGr+8 on a German keyboard in the grid still runs a user's own `Ctrl+Alt+8`. Rare, and the recorder asks about it first (R1-N5).
- Symbols written by hand with Shift, such as `Shift+/`, are now read as another press than before. The file doesn't say on which keyboard it was written (R1-N4).
- A dead key can't be a shortcut. On Windows Qt drops the press, so the recorder goes on waiting without a reason.
- A direct `setBinding("?")` is corrected only at the next load. Nothing in the app calls it that way.
- If something else ends a hold first, such as the next photo, and Shift goes up before the key, Windows sends a new press of the plain key, and its command runs (R3-N2). That holds for every shortcut with Shift or Ctrl whose key stays down.

## Open questions for the lead

1. R3-N2 matters more with PR 134, where `1` gives a star. The review suggests solving it there, for all shortcuts at once.
2. PR 134 also changes `resolveCommandBindings()`. Whichever lands second needs a look at that function.
