# E5-REQ handoff

Written for: the lead and the reviewer of batch 21. Implementer: a Claude Code (Opus) subagent. It did not review this packet.

**No test of this packet has run yet, on either system.** It is approved by reading (docs/verification/E5-REQ-REVIEW.md on `claude/review-e5-req`, at the code tip). The places for the results are marked "PENDING" below.

| | |
| --- | --- |
| Branch / PR | `claude/e5-req`, PR 147 |
| Base | cut from `d3abeefe07cc42a3851c252973946f5dd9123d32` (`origin/main` at the time), not stacked; `main` at `f4e12ffd4269d366a3b109b52006ebd97c2b7313` is merged in by `0d2fa3e8` |
| Code tip | `7c41b04fe52f64e127fddb044b133a81cf12eb19`. The commit after it has only this file and one correction in `docs/runbooks/keyboards.md` |
| In the batch | `lead/integrate-21`, merged by `bbb7e85f` |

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

Source: the joined run of batch 21, `b21-432590a8` (Linux). It had printed nothing yet when this was written.

<!-- PENDING: results of b21-432590a8 -->
**PENDING: results of `b21-432590a8`** for `input_layout_ui`, `input_ui`, `command_list_ui`, `command_routing`, `favorites`, `path_writes`, `viewport` and the other programs that the packet touches.
<!-- /PENDING -->

None of my own runs got as far as building. The ones at earlier heads were taken out of the line when the code changed, and the one at `7c41b04f` was replaced by the joined run.

## Fail-before evidence

<!-- PENDING: fault run e5-7c41b04f-faults -->
**PENDING.** The fault run at `7c41b04f` waits in the line. It puts these faults into the code at once. The right column is what should fail, not what has failed:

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

- **Everything that a run would show**, until the marked places are filled. That includes compiling with MSVC.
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
