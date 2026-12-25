# DIALOG-FRAME review: PR 103

**Verdict: CHANGES REQUIRED.** One blocking finding: a double-click on "Reset all settings to defaults..." resets everything without the question being answered. The frame itself is sound, and the fix is small.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this packet.
- **Reviewed:** `git diff b9f4ad79 047466b1` on `claude/dialog-frame`. What is below `b9f4ad79` was not reviewed. The branch has since moved to `c45552ae`, which changes one line of the handoff.
- **Environment:** own worktree and build, Windows 11, MSVC 2022, Qt 6.8.3, Release, off screen with the software renderer, in a build slot on the performance cores. One probe drew into a texture through Direct3D 11, with no window.
- **UI skills used:** application-interface-design, design-review, layout-spacing, component-geometry, typography-ui, motion-ui.

## Blocking

### B-1. The second press of a double-click confirms a reset

**What.** The question opens in the centre of the window, so its danger button can land on the button that opened it. Only Replace in the export dialog has a guard. I sent two presses 150 ms apart to the reset buttons, at every scroll position in steps of 10 px:

| Reset | Window and text size where the two buttons overlap |
| --- | --- |
| Everything | 1280x800 at 150 %; 960x600 at 150 % and 200 %; 800x600 at 200 %; 540x360 at 150 % and 200 % |
| Workspace layout | 800x600 and 540x360 at 200 % |
| Viewing | 540x360 at 200 % |
| Monitor preferences | 540x360 at 150 % |

In each of these the second press ran the reset:

```text
DBL reset everything QSize(1280, 800) 1.5 overlap at 1 of 1 scroll positions; question 1, after 2nd press still open 0, feedback 'All settings have been reset to defaults.'
DBL reset everything QSize(960, 600) 1.5 overlap at 1 of 1 scroll positions; question 1, after 2nd press still open 0, feedback 'All settings have been reset to defaults.'
```

I tried 100 %, 150 % and 200 %, not 125 %. The other combinations had no overlap.

**Why it blocks.** It loses all settings, shortcuts and presets, with no undo, and there is nothing to scroll at 1280x800: the overlap is always there. On the base, the same probe for "everything" finds no overlap at 1280x800 or 960x600, because the old dialog was off centre. So this PR brings the fault to ordinary window sizes. At 540x360 the base has it too.

**Fix.** Move the rule that Replace has into the shared parts, so every dialog gets it: a press on a `danger` button doesn't count if it comes within the system's double-click interval of the press that opened the dialog. The guard must know that press whatever received it, menu items included, so noting presses in `UiButton` alone is not enough. The delete confirmation needs it too: it can be opened from a context menu that lies anywhere in the window. I know that case from reading only. How to do it is the author's choice; the code in `ExportDialog.qml` can then go. Add a test row per reset at a size where the buttons overlap, and assert the overlap first, as the Replace test does.

## Should be fixed in the same round

### M-1. A longer label pushes the action out of the window at 200 % text

The footer is limited to the width of the dialog, but its buttons keep their full width and run out on the right. With "Stop and close" set to "Beenden und Glancelot schließen" at 540x360 and 200 %, the button ends at x = 676 in a window 540 wide:

```text
LONG real QRectF(232,255 444x32) frame QRectF(16,57 508x246)
```

With labels 40 % longer, five dialogs need more than the 476 px there are: delete (561), stop and close (552), reset monitors (507), reset appearance (506), reset everything (485). At 100 %, 125 % and 150 % all fit. No translation ships yet, so this doesn't block, but it is the frame's own promise ("the buttons stay in the window"). Smallest fix: let the footer wrap to a second line when the buttons don't fit (a `Flow`, or a `GridLayout` with one column), with a test that uses a long label.

### M-2. A held Enter answers more than it should

Only the action buttons ignore key repeat. The safe and closing buttons take over the focus and don't:

| Enter held on | What the first repeat does |
| --- | --- |
| The path field or Export | Presses "Cancel export": "Export cancelled. Nothing was written." |
| Export, when it finishes first | Presses Done, so the result, with any items left out, is gone unread |
| Move to Recycle Bin, several files | Presses Stop |
| The same, when it ends with failures | Presses Close, so the list of what failed is gone unread |
| Whatever opened New folder | Creates "New Folder" at once, from the field |

```text
HELD new folder: before QList("other") after QList("New Folder", "other")
HELD export: phase "running" repeat stops it true end "ready" "Export cancelled. Nothing was written."
HELD export result: dialog open after one repeat false
HELD delete: phase "executing" repeat stops it true
HELD delete results: open after one repeat false
```

Nothing is destroyed. Whether the base does the same is open: my run on the base was inconclusive, because the base gives the focus a turn later than my probe sent its keys. The key handlers of the name fields and the missing `ignoreKeyRepeat` were there before.

A double-click with the mouse may do the same, because Stop, Cancel export and Done appear at the right end of the footer, where the action was. I did not run that.

Smallest fix: `ignoreKeyRepeat` on every footer button, and the check on `isAutoRepeat` that the export field has also in the name fields.

## Notes, not needed before the merge

1. **Export form at 540x360, 100 %.** It opens scrolled by a few pixels, so "1 file to export" is cut at the top, although the field would be in sight without scrolling. It shows in the author's picture and in mine.
2. **Right to left.** Footer order, title and Close button mirror correctly. The scroll bar stays on the right, because its `x` is fixed; it should be on the left.
3. **Cancel export and Replace share a place.** While a large selection is checked against the destination, "Cancel export" is shown, and then Replace appears there. A press meant for Cancel export that comes just as the question appears lands on Replace. It is rare. The guard of B-1 doesn't cover it; ignoring a press that comes very soon after the button appeared would.
4. **"Reset all settings"** is the only reset title that isn't a question, and its button ends with three dots instead of "…".
5. **Tidiness.** `text:` of the shortcuts reset in `SettingsDialog.qml` is indented wrongly, and three QML files and the test lost their last line break.
6. **Preset deletion** ("Delete preset" in the monitor dialog, "Delete" for layout presets) still acts at once. It is not a dialog, so it is outside this packet.
7. **The author's open questions** are real: the `layout-reset` command resets without asking, and `modalOpen` doesn't count the alias dialog. Both need one line in `ui/Main.qml`, which is the lead's.

## The stray arrows are not a fault of the app

The same dialog, scrolled by the same amounts, drawn twice at 200 % text:

- With the **software renderer**, arrows show in the title row and above the dialog.
- With **Direct3D 11** (hardware, into a texture), none show at any of the five scroll positions, and an arrow that is half out of view is cut correctly.

`UiIcon` already uses the renderer that respects clipping, not the CurveRenderer. The app's recovery mode uses a software Direct3D device, not Qt's software renderer, so it takes the same path as the correct one. No change is needed. The probe used the real `UiDialog`, `Body` and `UiComboBox`, not the whole export dialog.

## Every dialog

The footer is given in order; in a mirrored window it runs from right to left. The last column is from reading unless it is about a reset or Replace.

| Dialog | First focus | Enter there | Escape | Footer | Second press of a double-click |
| --- | --- | --- | --- | --- | --- |
| Delete confirmation | Cancel | Cancels | Cancels. Nothing while it runs: Stop is the way | Cancel, Move to Recycle Bin (danger) | No guard, not run (B-1) |
| Delete results | Close | Closes | Closes | Close | Nothing destructive |
| Rename | Name field | Renames, if the name is new and valid | Cancels | Cancel, Rename | Nothing destructive |
| New folder | Name field | Creates | Cancels | Cancel, Create | Nothing destructive |
| Export form | Path field | Exports; an existing file is asked about | Cancels | Cancel, Export | Guarded |
| Export running | Cancel export | Cancels the export | Cancels the export | Cancel export | Not run (M-2) |
| Replace question | Keep the file | Back to the form | Back to the form | Keep the file, Replace (danger) | Guarded; see note 3 |
| Export result | Done | Closes | Closes | Show in folder, Done | Not run (M-2) |
| Paste | The action if it can run, else Cancel | Copies or moves; replaces nothing | Cancels | Cancel, Copy or Move here | Nothing destructive |
| Transfer results | Close | Closes | Closes | Close | Nothing destructive |
| Stop and close Glancelot? | Keep running | Keeps running | Keeps running. Nothing while stopping | Keep running, Stop and close | Nothing destructive |
| Six resets in Settings | Cancel | Cancels | Cancels | Cancel, the reset (danger) | **Resets (B-1)** |
| Reset monitor preferences | Cancel | Cancels | Cancels | Cancel, Reset preferences (danger) | **Resets (B-1)** |
| Favourite alias | Name field | Saves | Cancels | Cancel, Save | Nothing destructive |
| Diagnostics message | Done | Closes | Closes | Done | Nothing destructive |
| Help | Search field | Nothing | Closes | Customize shortcuts, Done | Nothing destructive |
| Settings, Displays and workspaces | Own first control | The control's own | Closes | None | Nothing destructive |
| Open, save, import and export files | The system's dialogs | | | | |

No dialog in `ui/` is left out. Menus and the lists of drop-down fields are the only other popups.

## What holds

- **Late focus.** After switching to another window and back, the safe button has the focus in all eight destructive questions in the main window that I tried, and nothing changed.
- **A press outside** closes neither the delete, rename nor reset dialog, and Settings stays open behind the reset question.
- **Two dialogs opened in the same turn:** the upper one keeps the focus.
- **Focus goes back** to the button in Settings that opened a question, to the favourites list after the alias, to the path field after Replace, and to the canvas otherwise. I did not try opening from the grid.
- **Flow logic.** From reading, rename, new folder, delete, export and transfer do the same work as before. The page resets now report a failed save instead of always reporting success. A running delete or export can't be dismissed, and late answers are dropped by their id.
- **The reset questions** say what `resetSection` in `settings_file.cpp` really removes.
- **Layout.** The author's pictures and mine (light theme, mirrored, 200 %) show every button inside the window with the present texts. No animation was added, so reduced motion has nothing to change.

## For B2-SLIM part 3

- `actions` holds several buttons, but three long ones at 200 % need the wrapping of M-1.
- For a list with buttons in each row, use `UiDialog.Body` with a `Repeater`. Only `Body` scrolls a control that gets the focus into view. A plain `ListView` as `contentItem`, as in the result lists, doesn't, and doesn't create the rows out of view for Tab.
- "Discard" can ask in a second `UiDialog` on top; that works today for the resets. Give it the guard of B-1. If the row goes away after the answer, set the focus yourself, because the button that had it no longer exists.

## Tests

The packet's own test program, unchanged, against the reviewed files:

```text
Totals: 117 passed, 0 failed, 0 skipped, 0 blacklisted, 25979ms
```

That is 26 s here, far below the limit of about 200 s. It uses one window, has no fixed sleep, and waits with deadlines of 10 s.

My own mutations of the QML, each run against the rows that should notice:

| Change | Result |
| --- | --- |
| None | 5 passed |
| Dialogs not centred | Fails: "centre 240, 138.5" |
| Escape doesn't close dialogs with buttons | Fails: `escapeCancelsFromEveryControl(rename)` |
| Reset question focuses the reset button | Fails: `placedAndFocused(reset viewing)` |
| Replace compares with 100 ms | Fails: double-click and touch double tap |
| A third press isn't part of the row | Fails: triple click |
| "Stop and close" has the first focus | Fails: `placedAndFocused(stop and close)` |

Gaps, from reading the tests:

- No reset, and no delete, is opened with a double-click (B-1).
- Held Enter is tested only for the start of an export (M-2).
- No label is longer than today's (M-1).
- No test presses outside a dialog.

Five more mutations, `export_ui`, and a second probe of M-2 were prepared, but a full gate took the machine before they could run.

## Unverified

- A real keyboard, mouse, touch screen and screen reader.
- The time stamps that Qt gives real Windows mouse events. The guard relies on them being the times of the presses, not of their processing; the tests set their own.
- Linux. The hosted runs of this branch were all cancelled, so neither hosted job has finished on it.
- `export_ui` on this commit by me (the handoff has a passing run), the full suite, `grid_ui` and `input_ui`.
- Overlaps at 125 % text, focus after opening a dialog from the grid, and the base's behaviour with a held Enter.
