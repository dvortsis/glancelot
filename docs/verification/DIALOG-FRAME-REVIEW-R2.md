# DIALOG-FRAME review, round 2: PR 103

**Verdict at `ddb44194`: APPROVED.** Nothing blocking is left, and the hosted run on that commit is green. See [Confirmation of the fixes](#confirmation-of-the-fixes-ddb44194).

**Verdict at `c9e26812`: CHANGES REQUIRED.** Two new blocking findings, both shown by the hosted Linux job: the "Reset workspace layout" command does nothing until Settings has been open once, and a row of the new test fails there. All findings of round 1 are closed.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this packet and did not review round 1.
- **Reviewed:** the fixes on `claude/dialog-frame` from `047466b1` to `c9e26812`, without what the merges of `main` brought (`git diff $(git merge-tree --write-tree 047466b1 c24483a6 | head -1) c9e26812`), and the two merges.
- **Environment:** own worktree and build, Windows 11, MSVC 2022, Qt 6.8.3, Release, off screen, software renderer, in a build slot on the performance cores.
- **UI skills used:** design-review and component-geometry.

## Confirmation of the fixes (`ddb44194`)

**Reviewed:** `git diff c9e26812 ddb44194`: three QML files, two test files and the handoff. Same build setup as above, rebuilt from this commit.

| Finding | State |
| --- | --- |
| B-2, the layout command does nothing until Settings was open | **Closed.** Both questions declared inside a dialog (`resetConfirmation`, `monitorResetConfirmation`) now take that dialog's own window, which exists from the start |
| B-3, a row that depends on where the buttons lie | **Closed.** Without an overlap, the row presses at the place of the dangerous button |
| Note 2, an ignored press restarts the wait | **Changed by lead decision.** The time counts from the last press before the question opened |
| Notes 1, 3 and 4 | Open, as before |

**A fresh session** (first test in its own process, shortcut pressed before Settings was ever open):

- The question opens in the main window, centred, with the focus and its ring on Cancel. Escape closes it and the focus returns to the image.
- Opening Settings after that Escape shows neither of the two questions by itself.
- With Settings open, the command puts the question in front of it. Escape closes only the question, and the focus returns to the same button in Settings. After Settings is closed, the command works again.
- With the grid in its own window, the question opens in the main window, which becomes active.

**The waiting time.** I pressed at the dangerous button of "Reset everything" and "Move to Recycle Bin", with mouse and touch, at double-click times of 200, 500 and 900 ms (96 sequences, counted from the press before the question):

- Every press before the interval was over was ignored, up to 1 ms before its end. That includes double and triple clicks and touch double taps. Every press from the interval on answered. B-1 stays closed.
- The price is the one that the handoff names: in a slow triple click whose third press comes after the interval (for example 300 + 300 ms at 500 ms), the third press answers. Two presses of a double-click can't do this.
- A press without a time stamp still answers, as before, and so does an accessible press. Held Enter and Space don't depend on this rule; their rows pass.

**Tests I ran:** `dialog_frame_ui` 168 passed, 0 failed, 30.9 s. `monitor_customization_ui`, the function that this fix changed: passed.

**Mutations of the fix** (the new and the guard tests only):

| Mutation | Result |
| --- | --- |
| Settings question without its `parent` line | Caught by both new tests |
| Monitor question without its `parent` line | Caught by `everyDialogHasAWindowFromTheStart` |
| `askReset` also opens Settings | Caught by `theLayoutCommandAsksFirst` |
| Half the interval | Caught, 8 rows |
| The wait counts from the first dialog of the session only | Caught, 18 rows |
| An ignored press starts the wait again (the old rule) | Caught by `steadyClickingGetsThrough` |
| `since >= 0` instead of `since > 0` | Survives. It differs only for two presses with the same stamp, or none, and is the more careful side there |
| The wait counts from one change of the buttons earlier | Survives. Each button that appears reports a change, so with two buttons nothing differs |

**Mechanical or not.** The two `parent` lines and the test changes are mechanical. The waiting time is a small change of behaviour: one line removed, decided by the lead, and measured above. I see no need for another fresh reviewer.

**Hosted run 51839840195** at `ddb44194`: every job passed on the first attempt. `linux-viewer`: 100 of 100 tests. `viewer`: 101 of 101. Both include `folder_grid`, `dialog_frame_ui` and `monitor_customization_ui`, without a retry. The run at `c9e26812` has since ended: `viewer` failed there in `folder_grid` alone, twice, so B-2 was a fault on Windows too.

**Unverified:** a real mouse, touch screen, keyboard and screen reader; Linux beyond the hosted job; the full suite and `grid_ui` by me.

## Findings of round 1

| Finding | State |
| --- | --- |
| B-1, a double-click confirms a reset | **Closed.** The rule is in `UiDialog`, for every button in a footer |
| M-1, long labels leave the window | **Closed.** The footer stacks. Labels 60 % longer than today's fit everywhere I tried; see note 1 for more |
| M-2, held keys answer | **Closed** for footer buttons (Enter and Space) and the three name fields |
| Notes 1, 2, 4 and 5 | Done. Note 2 (scroll bar in a mirrored window) from reading only |
| Lead decisions | `layout-reset` asks first only after Settings has been open (**B-2**). The rest is done: `modalOpen` counts the reset question and the alias dialog; "Reset viewing" names the end-of-folder setting; the frame has an accessible name |

**Merges.** `7127b015` equals the automatic merge. `13ef081c` differs from it only in five conflict-marker lines of the queue. Against `main`, `ui/Main.qml` differs in four lines, all of this packet, so PR 78's top bar and tabs are intact.

## Blocking

### B-2. "Reset workspace layout" does nothing until Settings has been open once

**What.** In a fresh session, the command `layout-reset` neither asks nor resets. The question then appears by itself the first time the user opens Settings. The hosted Linux job shows the first half, in both of its attempts, with the assertion that this PR added to `grid_ui`:

```text
FAIL!  : GridUiTests::paneCommandsLockIndicatorAndDragCancellation() 'h.window->property("modalOpen").toBool()' returned FALSE. ()
   Loc: [tests/grid_ui_tests.cpp(705)]
```

**Why.** `resetConfirm` is declared inside `SettingsDialog`, whose content belongs to no window until that dialog opens. The question's `parent: Overlay.overlay` is therefore empty. In Qt 6.8.3 (`qquickpopup.cpp`), `setVisible(true)` on a popup without a window only remembers the request and prints no warning; `setWindow()` opens it later. None of this depends on the platform, so I expect Windows to behave the same. The second half (the question appearing later) is from Qt's source; I didn't run it.

**Who meets it.** Before this PR the command worked at once. Now it fails for anyone who has given it a shortcut and hasn't opened Settings in this session. From the command list it works, because that list is in Settings.

**Why the other tests miss it.**

- `theLayoutCommandAsksFirst` runs after rows that opened Settings. My own focus probe did too.
- `monitor_customization_ui` presses the hidden button with `invokeMethod(confirm, "clicked")`, which works although the question never opened.
- The handoff lists `grid_ui` as left to the hosted jobs.

**Fix.** Give the question a window of its own from the start: declare it in `Main.qml`'s scope next to `SettingsDialog` (or in a component there), or set its parent explicitly to the main window's overlay. Then test the command in a window in which Settings has never been open, and check in `monitor_customization_ui` that the question is open before its button is pressed.

### B-3. A row of the packet's own test fails on Linux

```text
FAIL!  : DialogFrameUiTests::aDoubleClickNeverConfirms(reset viewing, double-click) '!common.isEmpty()' returned FALSE. (the buttons don't meet, so this shows nothing)
   Loc: [tests/dialog_frame_ui_tests.cpp(726)]
```

It failed in both attempts. The guard isn't at fault: the row expects the two buttons to overlap at 540x360 and 200 % text, and there they don't. The other ten rows of this test pass on Linux. As it stands, the required `linux-viewer` job can't become green. Fix: let the row look for a size at which the buttons meet, or run it as the rows without an overlap do. The rows for "reset everything", "reset layout" and "reset monitors" keep the overlap covered.

## Notes, not needed before the merge

1. **Labels twice as long still leave the window.** At 540x360 and 200 % text, "Move to Recycle Bin", "Reset preferences" and "Reset appearance" with 100 % longer labels are wider than the dialog, and run out on the right (to x = 620 in a window 540 wide). With 40 % and 60 % all fit. No translation ships yet. A maximum width on the buttons would shorten the text instead.
2. **An ignored press shows nothing.** The button looks normal and does nothing. With the system's longest double-click time (0.9 s), eight presses 0.5 s apart were all ignored, because each one restarts the wait. A press after a pause of 0.95 s answered, and Escape and the keys work at once, so nothing is locked for good. "Cancel" is guarded too, although pressing it is harmless; leaving the safe button out would make the rule less noticeable.
3. **A press in a detached window isn't seen.** A press in the detached grid and then one on "Move to Recycle Bin" in the main window 150 ms later confirmed. A real double-click can't do this where the windows overlap, at least on Windows: the main window owns the detached one, which therefore stays in front and gets the second press too. The handoff names the gap. I didn't check window managers on Linux.
4. **Still open from round 1, accepted there:** one press meant for "Cancel export" can land on Replace if the question appears in that moment.

## The guard, dialog by dialog

"Tests" means that the packet's own rows cover it and I ran them. Held keys are Enter and Space, except in a form, where the first field has the focus and only Enter is tried.

| Where something is deleted, replaced, reset or given up | Second press | Held key |
| --- | --- | --- |
| Move to Recycle Bin | Ignored: tests (mouse, touch, from the context menu) | Ignored: tests |
| Replace an exported file | Ignored: tests (double, triple, touch) | Ignored: tests |
| Reset everything | Ignored: tests (double, triple, touch) | Ignored: tests |
| Reset appearance, viewing, browsing, layout, shortcuts, monitor preferences | Ignored: tests (mouse) | Ignored: tests |
| "Reset workspace layout" from the command list | The same question as in Settings, but see B-2 | Ignored: tests |
| Stop and close, Close anyway | The same footer: from reading | Ignored: tests ("Stop and close" only) |
| Cancel export, Stop during a delete | The same footer: from reading | Ignored: tests (export only) |
| Move or copy here (replaces nothing) | The same footer: from reading | Ignored: tests |
| Rename, new folder, alias (typed text) | The same footer: from reading | Ignored: tests, except rename, whose button is disabled in that row |

These act at once, without a question. They are not dialogs and are outside this packet: "Delete" for a layout preset, "Delete preset" and "Update snapshot" for monitor presets, importing settings, and removing a favourite. A double-click on "Delete" for a layout preset deleted one preset, not two.

There is no opening animation: no dialog has an `enter` or `exit` transition, so there is no time in which a click could fall into one.

**Time stamps.** The guard compares the stamps of the events. In Qt 6.8.3's source for Windows, mouse, touch and pen events all carry `msg.time`, the time at which the system recorded the message, so a slow window doesn't stretch the interval. That was open in round 1. It is still unverified with a real mouse.

```text
PROBE interval 400 press at +50 over it answers: true
PROBE 900: open after press at 800 true
PROBE 900: open after eight more every 500 ms true
PROBE 900: open after a pause of 950 false
PROBE 900: Cancel at 300 ms swallowed true
PROBE Escape at once closes true
PROBE ring after opening by mouse true
PROBE accessible "Reset viewing" QAccessible::Button QList("Press", "SetFocus")
PROBE accessible press answers at once true
PROBE press without a stamp answers true
PROBE hovered through the guard true
PROBE Tab, Space at once answers true
PROBE detached grid is owned by the main window true
PROBE press in the main window 150 ms after one in the detached window confirms true
```

## Focus

First focus with its ring on every opening, the Tab order and Escape from every control are covered by the packet's rows, which pass. After the `layout-reset` command, in a session in which Settings had been open (B-2), I found the focus back where it was:

```text
PROBE focus preview Cancel before ImageCanvas canvas after ImageCanvas canvas
PROBE focus preview Escape before ImageCanvas canvas after ImageCanvas canvas
PROBE focus preview Reset layout before ImageCanvas canvas after ImageCanvas canvas
PROBE focus grid Cancel before QQuickGridView photoGridView after QQuickGridView photoGridView
PROBE focus grid Escape before QQuickGridView photoGridView after QQuickGridView photoGridView
PROBE focus grid Reset layout before QQuickGridView photoGridView after ImageCanvas canvas
```

In the last line the reset itself returns to the photo view, so the canvas is right.

## Layout

840 openings: all 19 rows of the packet's table and two with a file name of 134 characters, at 540x360 and 1280x800, 100 % and 200 % text, normal and large targets, dark theme with labels as they are and 40, 60 and 100 % longer, light theme with labels as they are. Checked each time: the dialog is inside the window, the title is whole and inside, every button is inside with its whole text, and the body is at least 24 px high and ends above the buttons. The only faults are those of note 1.

I looked at pictures of all 21 dialogs in the light theme at 540x360 and 200 %, with normal and with large targets, and at the author's in the dark theme. Contrast, the ring and the red buttons read well. With large targets the export form opens scrolled by a few pixels, because the field wouldn't be in sight otherwise.

`translations/glancelot_en_XA.ts` has every `qsTr` text of the nine changed QML files that I compared.

## Tests

Unchanged, on the reviewed files. No fixed sleeps; one window; 40 s for the 166 rows, against a limit of about 200 s:

```text
Totals: 166 passed, 0 failed, 0 skipped, 0 blacklisted, 40348ms
```

My own changes to the QML, each against the whole program:

| Change | Rows that fail |
| --- | --- |
| Double-click interval 100 ms | 18: every double-click, triple click and double tap |
| The frame doesn't note new buttons | 18, the same |
| The press watch lies behind the popups | 18, the same |
| The guard covers only the left half of the footer | 13 |
| The press watch sees no touch | 7: the double taps |
| An ignored press locks the button for good | 7: the triple clicks and a double tap |
| No accessible name | 18: `aScreenReaderHearsTheTitle` |
| Buttons in the opposite order | 16: `placedAndFocused`, `longerButtonsStayInTheSmallestWindow` |
| The command asks another question | 1: `theLayoutCommandAsksFirst` |
| `keepFocus` left out | At least 10, then stopped by me: `placedAndFocused` and others |
| First focus on the reset button | At least 6, then stopped by me: `placedAndFocused` |
| Space release without `!down` | None. Qt's own button already needs its own press, so nothing changes |
| `fits` forgets the space between buttons | None. A pair that is up to 8 px too wide would go unnoticed |

In the export test, a row that fails leaves the replaced file behind, so the rows after it fail too: up to five of the rows counted above. One more change of mine, meant to move the first focus, had no effect because I wrote it wrongly; the row above is the corrected one. A change that lets a held Enter through in the footer was prepared, but the full gate took the machine. The handoff has that result (28 rows fail).

## Trial merges

`git merge-tree` with `claude/a2-background` (`cd4b6fc1`), `claude/b2-slim-b2` (`25ace073`) and `lead/integrate-15b` (`88ae0c87`): no text conflicts. In meaning, from reading: they add sort orders, error texts and rejection reasons, and touch no dialog frame, footer or `layout-reset` caller. No other test in the merged trees starts `layout-reset` without answering. I built none of the merged trees.

## Hosted run 51815451842

- `guard`, both `core` jobs and `fuzz-smoke`: passed.
- `linux-viewer`: **failed**, 2 of 100 tests, and the same two again on the retry: `folder_grid` (the program of `grid_ui_tests.cpp`, B-2) and `dialog_frame_ui` (B-3). `lead/integrate-15b`, without this packet, passed the same job today.
- `viewer` (Windows): still running when I wrote this. I expect B-2 there too.

## Unverified

- B-2 on Windows. A full gate held the machine when I found it, so I ran no test for it here.
- A real mouse, touch screen, keyboard and screen reader.
- Linux beyond the hosted job, and window managers there with detached panes.
- A mirrored window.
- The full suite, `grid_ui`, `input_ui` and the merged trees, by me.
