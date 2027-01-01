# E5-REQ review: PR 147

**Verdict: CHANGES REQUIRED** at `57397c0df77730cc0e8de7ef290854b75df0ac80`, for three findings: the AltGr rule also takes keys on which AltGr types nothing, `?` can now be recorded although the window uses it itself, and Enter doesn't accept a recording, so four of the new tests can't pass.

- **Reviewed:** `git diff d3abeefe07cc42a3851c252973946f5dd9123d32 57397c0df77730cc0e8de7ef290854b75df0ac80`, 18 files.
- **Reviewer:** fresh context, no part in the packet.
- **How:** by reading. Nothing was built or run, and no test run of this head exists yet. Claims about Qt come from the sources of Qt 6.8.3 (`qwindowskeymapper.cpp`, `qxkbcommon.cpp`, `qshortcutmap.cpp`, `qquickshortcut.cpp`, `qquickitem.cpp`). The question was compared with the skills application-interface-design and design-review, from the source only; nobody has seen it on a screen.

## Must be fixed

### R1-B1. Windows: AltGr (or Ctrl with the right Alt) on a key without a third character loses Ctrl+Alt

`src/app/key_rules.hpp`, `typedWithAltGr()`: `!press.text.isEmpty() && press.text.at(0).isPrint()` is taken as proof that AltGr typed a character. It isn't. When Windows sends no character for the press, Qt's plugin fills in the key's own one: `if (uch.isNull()) ... MapVirtualKey(msg.wParam, 2)`. So AltGr+C on a German keyboard arrives as key `C`, text `"C"`, Ctrl+Alt, with the right Alt in the native modifiers. The same holds on a US keyboard for left Ctrl with the right Alt.

What the person sees, with the default shortcuts:

| Press | Before | Now |
| --- | --- | --- |
| AltGr+C (German, French, US with Ctrl + right Alt) | copies the image (`Ctrl+Alt+C`) | nothing: no command has a plain `C`, so `KeyInput::eventFilter()` takes the press |
| AltGr+R, T, F there | `Ctrl+Alt+R`, `T`, `F` | the same, but only because `R`, `T` and `F` happen to be steps of other commands. It stops when one of them is rebound |
| Recording AltGr+K | `Ctrl+Alt+K` | records `K`. Pressing AltGr+K again doesn't run it, because the lookup tries only `Ctrl+Alt+K`. A plain K does |

This breaks the acceptance line "a binding recorded on a generated non-US layout fires on the same physical intent", and the promise at the top of `key_rules.hpp` that the name is always one that Qt tries.

- **Fix:** AltGr typed something only if the key that the press reports is in Qt's list without Ctrl+Alt and nowhere in it with them. Worked through with the plugin's tables: that is so for `@`, `ć`, Shift with `Ć`, and `[` on AltGr+8, and not for C, K, R, T and F. It isn't enough to drop the test of the text and keep `possible.first().key() != press.key`: with Shift the key differs anyway. US Ctrl + right Alt + Shift+1 reports `!`, and the list is `Ctrl+Alt+Shift+1`, `Ctrl+Alt+!`. It would be recorded as `!`, which isn't on the list.
- **Test:** `windowsStroke()` in `tests/input_layout_ui_tests.cpp` leaves the text empty for these keys, so no row can see it. Give it the text that Qt gives (the key's own character), and add rows: German AltGr+R is `Ctrl+Alt+R`, US Ctrl + right Alt + Shift+1 is `Ctrl+Alt+!`, and a command on `Ctrl+Alt+C` runs with AltGr+C on a German keyboard. They must fail on `57397c0d`.

### R1-B2. `?` can be recorded, and then neither the command nor the shortcut list opens

`ui/Main.qml:963` and `ui/DetachedPaneHost.qml:120` have a fixed `Shortcut` for `?`. It isn't a command, so `KeyInput::owners()` and `bindingProblem()` don't know it. Until now the recorder wrote `Shift+?` on a US keyboard, which never matched. Now it writes `?`.

- **Scenario:** Settings, Controls, record Shift+/ for "Cycle canvas background". No question appears, and "Shortcut is now ?" is shown. Back at the photo, Shift+/ finds two enabled shortcuts. Qt reports that as ambiguous, QML sends `activatedAmbiguously`, and nobody listens. Neither the background changes nor the shortcut list opens.
- The same happens with `?` as the first or second step of a chord, and, without any recording, to a saved `Shift+?`, which `resolveCommandBindings()` now reads as `?`. `anOldShortcutTakesNoOtherOnesKey` expects exactly that (`"?, K"`).
- **Fix:** either refuse `?` with a reason, as Escape is, and leave an old `Shift+?` as it is; or let the fixed shortcut step aside while a command has `?` in the step that is live (F1 still opens the list). Both windows need it.
- **Test:** record `?`, press it in the real window, and check that one thing happens.

### R1-B3. Enter cancels a recording instead of accepting it

`ui/ShortcutRecorder.qml` accepts on Enter in `Keys.onPressed`. The recorder is a `UiButton`, and `ui/UiButton.qml:44-45` has `Keys.onReturnPressed` and `Keys.onEnterPressed`. Qt calls the handler for the one key first and sets the event to accepted, and then it doesn't send `pressed` (`QQuickKeysAttached::keyPressed`). So Enter runs `activate()`, `clicked()` and `onClicked`, which calls `cancel()` while it records. `finish()` is never reached from there.

- **What the person sees:** press a key, then Enter: the recorder shows the old shortcut again, and nothing is saved or asked. Only the pause of 1.5 s or a second key accepts. The button's own description says "Enter accepts". `main` has the same fault, and no test there shows it, because the old one waits out the pause.
- **Why it blocks this packet:** the new tests accept with Enter. `whatIsRecordedIsShownAndRuns`, `aSystemCombinationSaysSoAndBindsNothing`, `aTakenShortcutAsksOnce` and `whatCountsAsTaken` can't pass.
- **Fix:** the button has to leave Enter to the recorder while it records, for example with a property of `UiButton` that makes both handlers set `event.accepted = false`. `ui/UiButton.qml` isn't in the grant, so the lead has to add it. Don't change the tests to wait out the pause: they are right.

## Not blocking, but worth doing in the same round

- **R1-N1. An old question can take a shortcut that it didn't name.** `ui/ShortcutRecorder.qml`, `answer()`, uses the `owners` from the moment of the question. Ask for `B`, which "Rotate" has; leave the question open; click the recorder of "Rotate" and give it F9; go back and choose "Take it over". `takeBinding()` then clears F9, which wasn't in the way. Close the question when the bindings change or another row records, or ask for the owners again before taking.
- **R1-N2. A held Enter after the answer.** `answer()` gives the focus to the recorder while the key is still down, and the recorder doesn't set `ignoreKeyRepeat`. The repeats of a held Enter then start and cancel a recording in turn, which also clears the message about what was done. The test covers only repeats before the answer.
- **R1-N3. Two buttons, a text and a layout more for each command.** The settings dialog isn't loaded lazily, and its command list has a row for each command, so about 135 rows each create a `ShortcutRecorder.Choice` when the app starts, for a question that one row shows now and then. A `Loader` that is active while `wanted` isn't empty avoids that. Not measured.
- **R1-N4. `keys::saved()` keeps hand-written digits but not other hand-written symbols.** `Shift+1` stays because it works on a US keyboard. `Shift+/` and `Ctrl+Shift+=` work there for the same reason, but become `/` and `Ctrl+=`, which is another press. Only a symbol that needs Shift on the keyboard (`!`, `?`, `+`) was broken before, and a saved file can't tell the two apart on every layout. Say so in the decision, or leave the symbols that a US keyboard types without Shift.
- **R1-N5. The filter lets AltGr through when any command has that character in any step**, also as the second step of a chord or in a place that isn't active. With `[` bound by default, AltGr+8 on a German keyboard in the grid still runs a user's `Ctrl+Alt+8`. Rare; the recorder asks about it first.
- **R1-N6. Dead keys on Windows.** Qt's Windows plugin never sends `Key_Dead_*`; it reports the accent itself (`^`, `´`). So on Windows the recorder accepts a dead key, and the row about dead keys in the decision file is right only for Linux. The key works as a shortcut; the next letter typed gets the accent.
- **R1-N7. Before the merge:** `docs/handoff/E5-REQ-HANDOFF.md` is missing, and with it the fail-before evidence that AGENTS.md asks for. The packet widened `granted_files` in its own row; the lead confirmed `image_canvas.{cpp,hpp}`, and should confirm the rest (`viewer_context.hpp`, `viewer_controller.cpp`, `command_registry.cpp`, `favorites_model.cpp`, `FolderTree.qml`). No runbook in `docs/runbooks/` has the check on real keyboards yet.

## Checked and found right

- **Layouts, apart from R1-B1.** Each name that `meaning()` gives for French, German, Polish, Russian, Greek and Dvorak keys is in the list that Qt's two key mappers build. French digits need Shift. A Cyrillic or Greek key runs the command of its Latin letter, on Linux only with a Latin layout set up, as the decision says. No default shortcut is reached by a second key of these layouts, and Delete, cut and paste are reached only by their own keys.
- **AltGr characters** (`@`, `ć`) no longer run a Ctrl+Alt command, and still arrive in a text field: accepting `ShortcutOverride` only skips the lookup. `0x40` is `AltRight` in Qt 6.8.3.
- **Type-to-search** keeps its ASCII letters. Other letters don't start it, as on `main`; row TYPE-SEARCH-LETTERS has that.
- **Composition.** The filter answers the override at the window, so no shortcut runs. Enter and Escape end the composition and go no further; other keys go to the field.
- **Holds.** The scan code is stored at the press that starts the hold, and both systems give the same one at the release. Without one, the key code decides as before. Another key, a repeat and Shift going up first don't end it. Losing the window (`WindowDeactivate`, `onActiveChanged`) and opening a dialog (`onModalOpenChanged`) still end it.
- **Conflicts.** The recorder compares every name of each press with every command whose place overlaps, chords included. An import goes through `resolveCommandBindings()` and is refused if two commands would share a key; a reset writes the defaults, which don't collide. A take-over that fails gives the other command its shortcut back. Escape, closing, a new search and another section change nothing; the safe answer has the focus, and the question is the description of both buttons.
- **Favorites of the other system** keep their text, aren't opened, and no drive is asked for them.
- **Tests.** No fixed sleeps, and every wait is 10 s, except the shared helper's 5 s for the window to become active. Names and signatures agree with the headers of Qt 6.8.3; I found no compile error. Four can't pass, see R1-B3.
- **Merge with `main`** (`f4e12ffd`). Only the include lines of `CMakeLists.txt` conflict, and both sides stay. What batch 18 changed in `viewer_controller.cpp` (the file manager) and `ui/Main.qml` (the animation's visibility) doesn't touch keys.
- PR 134 (C2A) changes `resolveCommandBindings()` and puts ratings on plain digits. Whichever lands second needs a look at that function.

## Unverified

Every test of this packet, fail-before evidence, real keyboards on Windows, X11 and Wayland, real input methods, screen readers, and the cost of R1-N3.
