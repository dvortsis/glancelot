# KEYBOARD-PAN review: move a zoomed photo with the keyboard

- Pull request 210, branch `claude/keyboard-pan`. Reviewed: `git diff a1ee5ab7..ac7b1249` (code tip `3b7bf0b0`, then only the handoff).
- Fresh reviewer, by reading only. Nothing was built or run, and there was no compile log or test result for this code when the review was written.
- **Verdict: CHANGES REQUIRED**, for one compile error in the new test program. No fault was found in the app's own code.

## Blocking

**B1. `tests/keyboard_pan_ui_tests.cpp:121` doesn't compile.** The line in `aPressShowsATenthMore` opens nine round brackets and closes ten:

    qPrintable(QString("%1: %2").arg(QString::fromLatin1(to.name), told(point(picture), expected)))));

One `)` too many stands before the semicolon. So `keyboard_pan_ui_tests` isn't built, and neither `keyboard_pan_ui` nor `keyboard_pan_scaled_ui` can run. Both queued runs, `plain` and `faults`, build this program on both systems. Fix: take one `)` away. With that change, the brackets of the rest of the file balance. The brackets of the other changed C++ and QML files were checked too, except `ui/Main.qml`, whose six changed places were read.

The fix is mechanical, so the same reviewer can confirm it. The runs need the new commit.

## Not blocking

- **N1. Reduced motion makes a held key faster.** With motion, a held key moves one step in 75 ms, about 1.3 views a second, however fast the keyboard repeats. With reduced motion every repeat is a whole step (`KeyboardPan.qml`, `move()` and `onRepeated`). At 30 repeats a second that is 3 views a second, in jumps. Better: take a repeat only when about 75 ms have passed since the last jump.
- **N2. The reference window.** The main window's keys work there, so Shift+arrow moves the photo in the main window and not the reference that the person looks at. `+` and `-` already do the same, so this is no step back. The reference still can't be moved with the keyboard. That could be a row of its own.
- **N3. Linked photos of different sizes.** The selected pane alone decides. If its photo fits and a linked one is larger than its pane, the key says "Zoom in to move the photo" and the larger one stays. Selecting the other pane helps.
- **N4. A photo that is larger than the view in one direction only.** Left and right say "Zoom in to move the photo" although up and down work. It is true, but "It fits from side to side" would say more.
- **N5. Tests.** Nothing covers the preview in a window of its own, a lost focus while the key is down, or a person's own shortcut on Shift+arrow from before the update. `failed_open_ui` checks `pan-left` only. The fault for `aTextFieldKeepsThem` is in the field, so the row doesn't show that the shortcut stays quiet; the handoff says so.

Seen on the way, and not from this packet: each frame of a playing animation is a new photo for the canvas (`PhotoImage::samePhoto` is false without an identity), and `setPhoto()` then goes back to "fit". So by reading, neither the mouse nor the keys can keep a playing animation zoomed or moved. Worth a look on a machine.

## The questions of the brief

| Question | Answer, by reading |
| --- | --- |
| Collisions | No other command has Shift and an arrow. The scope `canvas` is off in the grid and in the folder tree. Text fields turn the keys off and claim them. The divider, the grips of Arrange panes and now the animation slider claim them. The info panel and the filmstrip have no use for them. There is no crop or selection on the canvas |
| A person's own shortcut | Wins at the start: `resolveCommandBindings()` leaves a new command without a key when a saved one collides |
| Keyboard layouts, right to left | The arrows are the same on every layout. The direction is the picture's and isn't mirrored, which is right |
| A photo that fits | Doesn't move and keeps its fit mode. The command is dimmed with the reason, and the key says it once, not with each repeat |
| The edge, 200 % | The limit and the step are both in the window's units, and the limit takes the display's scale into account. A photo dragged past its edge comes back by steps |
| While a photo loads | The one on screen moves. When the next one shows, the rest of the step is dropped |
| Comparison | Linked panes follow through the same signal as for the mouse. Unlinked, only the selected one moves |
| A pane's own window | Same `pressKey()`, and the notice shows in that window. Not tested |
| Presentation | Its window handles its own commands and doesn't get these. A linked one follows, and its answer can't come back to cut a step short (`syncing`) |
| Held key | One step is paid out per frame, and a repeat sets the rest to one step, so there is no queue. It stops at release, at another key, when Shift goes up and when the window loses the keyboard |
| The next photo | The same as after the mouse: zoom lock keeps the magnification and centres the photo |
| Found | Command list, F1 sheet, capability table. A screen reader gets the names, the reason and the notice. It isn't told that the photo has moved, as with the mouse |

`HeldStep.qml` now listens only while it has a key itself. That is needed, or the repeats of Shift+arrow would leave a wish behind.

## Joins

- **PR 205, `ui/Main.qml`:** a conflict in `invoke()`. Keep both: its `sayHeldBack()` and this packet's `else keyboardPan.explain(id)`. This is a conflict in code, so it needs a reviewer.
- **PR 204, `CMakeLists.txt`:** both include lines stay.
- **PR 203, end of `translations/glancelot_en_XA.ts`:** both contexts stay. `image_canvas.*` merges by itself.

## What must be green before this can be approved

At the fixed commit, on Linux and on Windows:

- **plain:** `keyboard_pan_ui`, `keyboard_pan_scaled_ui`, `keys_ui`, `compare_panes_ui`, `command_routing`, `command_list_ui`, `input_ui`, `input_layout_ui`, `shortcuts_help`, `failed_open_ui`, `folder_grid`, `window_start_ui`, `translation_coverage_ui`.
- **faults:** every test of `keyboard_pan_ui` red in every row for the reason in the handoff's table, except `initTestCase` and `cleanupTestCase`; both tests of `keyboard_pan_scaled_ui` red in every row; `shortcuts_help` and `failed_open_ui` red. A build that fails is no red row.

## Unverified

- Everything that needs a build or a screen: how the movement looks and feels, the repeat rate of real keyboards, a screen reader.
- UI skills read: `application-interface-design`, `motion-ui`, `design-review`, without their reference files. The others were not needed: no layout, type or icon changes.
