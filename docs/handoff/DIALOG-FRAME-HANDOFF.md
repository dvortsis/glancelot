# DIALOG-FRAME handoff: one rule for every dialog (PR 103)

| | |
| --- | --- |
| Branch | `claude/dialog-frame` |
| Base | `b9f4ad790a9c740a523bc09aba842a03f01c8679`, the tip of `lead/integrate-12` on December 24, 2026. `main` is merged in twice: `0b60bfa4` (batch 13, without conflicts) and `c24483a6` (batch 14; the only conflict was the queue file, which is main's) |
| Tip | The head of PR 103. The report to the lead names the SHA |

## What changed

`ui/UiDialog.qml` holds the rule, and each dialog fills in its parts:

| Rule | How |
| --- | --- |
| Centred, and never larger than the window | Placement, width and height are in `UiDialog`. Large text gets a wider dialog |
| First focus with its ring, on every opening | `initialFocus`, through `focusWithRing()`, which also redraws the ring on an item that still had the focus |
| Cancel, then the action | `actions`, in that order. A destructive action has the danger variant |
| Escape cancels from any control | `CloseOnEscape`, or `escapeAction` where Escape means something else (the Replace question, a running export) |
| The footer stays in the window (N-2) | The buttons are the frame's own footer. What is above them scrolls. Buttons that don't fit side by side stand one below the other, in the same order |
| A button answers only to a press of its own | It ignores the rest of a double-click or double tap that opened the dialog or brought the button up, and a held key |
| A name for a screen reader (N-6) | The title is the accessible name, and `message` the description |

**For a new dialog** (B2-SLIM-B3's restart report): put the text or the form in `contentItem: UiDialog.Body { ... }`, or use a `ListView` as `contentItem`. Put the buttons in `actions: [ ... ]`, the safe one first, and name it in `initialFocus`. If a field comes first, select its text in `onInitialFocusGiven`. Set `message` to the sentence a screen reader should hear. The frame does placement, scrolling, focus, Escape and the protection against double clicks and held keys. A name field needs its own check of `isAutoRepeat`, as in `RenameFlow.qml`.

These use it: delete confirmation and results, rename, new folder, export with its Replace question, paste confirmation, "Stop and close Glancelot?", transfer results, all resets, favourite alias, and the diagnostics message in Help.

Also:

- The five page resets in Settings open a question first. Their labels now end with "…".
- Rename refuses a name that is only an extension ("Enter a name in front of the extension."). Dot files and folders keep their freedom.
- After "Set alias…" the typed text goes to the alias field. The closing menu no longer takes the focus back.
- The command "Reset workspace layout" asks the same question as the button in Settings.
- The alias dialog counts as an open dialog (`modalOpen`), so no viewer key acts behind it.
- With a detached folder tree, the alias dialog opens in the tree's window.

For B2-SLIM-B3: `renamePath` and `createFolder` are each still called in one place in `ui/RenameFlow.qml` (`executeRename`, `executeCreateFolder`).

## Files against the grant

`git diff --name-only origin/main...<tip>`:

| File | Grant |
| --- | --- |
| `ui/UiDialog.qml`, `ui/SettingsDialog.qml`, `ui/MonitorSettings.qml`, `ui/ExportDialog.qml`, `ui/RenameFlow.qml`, `ui/DeleteFlow.qml`, `ui/FolderTree.qml` | The row |
| `tests/dialog_frame_ui_tests.cpp`, `cmake/DialogFrameTests.cmake`, one line in `CMakeLists.txt` | The row |
| `ui/TransferFlow.qml` | The lead's extra grant: its three dialogs. No flow logic changed |
| `ui/Main.qml` | The lead's extra grant: the `layout-reset` line and `modalOpen`. One more change was needed: a dialog that opens brings the main window to the front, and that would cover the alias dialog of a detached tree |
| `ui/UiButton.qml` | Not in the grant. The review asks for held keys to be ignored, and Space is handled only there (two lines) |
| `tests/grid_ui_tests.cpp`, `tests/monitor_customization_ui_tests.cpp` | Not in the grant. Each runs `layout-reset` and now has to answer the question |
| `ui/ShortcutCheatSheet.qml` | The brief: its message at 540x360 with 200 % text (N-2) |
| `tests/export_ui_tests.cpp` | The lead's extra grant. "Keep the file" now comes first. The assertion that it sits where Export was is replaced by the new table |
| `translations/glancelot_en_XA.ts` | 16 new texts, eight changed ones. By hand, because `lupdate` isn't on this PC |
| `docs/handoff/DIALOG-FRAME-HANDOFF.md`, `docs/verification/dialog-frame/*.png` | Handoff and pictures |

## Fail-before evidence

The final test program against the QML of the base (`git restore --source b9f4ad79 -- ui`), one function at a time:

```
placedAndFocused(delete)            opening 2: no ring                                        (V2-07)
placedAndFocused(replace an export) order of the buttons                                      (V2-16)
placedAndFocused(reset everything)  1280x800, opening 1: centre 504, 221                      (V2-04)
placedAndFocused(reset monitors)    1280x800, opening 1: centre 640, 418
placedAndFocused(favourite alias)   1280x800, opening 1: centre 140, 400
placedAndFocused(five page resets)  'isOpen(dialogOf(row))' returned FALSE: no question       (V2-23)
aPageResetAsksFirst(all five)       'isOpen(dialogOf(row))' returned FALSE
escapeCancelsFromEveryControl(replace an export)  Actual "replace", Expected "ready"          (V2-15)
renameRefusesAnExtensionAlone(only the extension, another extension, a space before it)
                                    Actual (confirm->isEnabled()): 1   Expected (allowed): 0  (V2-22)
typingAfterSetAliasNamesTheFavourite  Actual ""   Expected "Alps"                             (V2-25)
aScreenReaderHearsTheTitle(all)     Actual ""   Expected "Move this file to the Recycle Bin?", and so on (N-6)
buttonsStayInTheSmallestWindow(diagnostics message)  Done 395,340 99x32 in 30,0 480x360       (N-2)
buttonsStayInTheSmallestWindow(stop and close)  Stop and close 274,278.5 217x32 in 50,33.5 440x293 (N-2)
theKeysScrollALongText              'flick' returned FALSE: nothing scrolled
```

Rows that also pass on the base, because no finding names them: placement of rename, new folder and export, Escape in the other dialogs, and names that rename allows. The other rows of `buttonsStayInTheSmallestWindow` fail on the base only because the buttons were part of the content there, so they say nothing about an overflow.

Where the base can't show the fault, one line of the final code was taken out:

```
Replace without the time stamps       double-click, triple click, touch double tap: Actual (phase()): "running"  Expected "replace"
Keep the file without ignoreKeyRepeat held Enter (both rows): Actual (phase()): "ready"  Expected "replace"
focusWithRing without focusReason     placedAndFocused, 13 rows: no ring
UiDialog without keepFocus            placedAndFocused, 7 rows: focus is on ImageCanvas 'canvas'
UiDialog without the accessible title aScreenReaderHearsTheTitle, all 18 rows: Actual ""
UiDialog without escapeAction()       escapeCancelsFromEveryControl(replace an export): Actual "replace"  Expected "ready"
Body without revealFocus              aControlThatGetsTheFocusIsScrolledIntoView: exportFormulas 279..519 in 71..284
                                      buttonsStayInTheSmallestWindow(export, large targets): field 32,248 328x44 in 32,72 476x200
Body as it was without following      aControlThatGetsTheFocusIsScrolledIntoView: exportFormulas 115..355 in 71..284
Footer without its keys               theKeysScrollALongText: contentY > 0 returned FALSE
Result list without its reset         buttonsStayInTheSmallestWindow(delete results, large targets): it opens scrolled
Alias dialog without its own parent   aDetachedTree...: Actual "viewerWindow"  Expected "detached-tree"
```

The runs also found three faults in this packet, all fixed. `b1_followup_targets_ui` failed in 6 rows, because a pane that was still due to take the focus took it from the rename dialog. That is what `keepFocus` prevents. And the scroll check let a tall switch pass although only its end was in sight. And with large targets and 200 % text, the layout moved the export field after it had been scrolled into view, so `Body` now follows the place of the focused control (`focused`).

## The review's findings (`docs/verification/DIALOG-FRAME-REVIEW.md`, at `047466b1`)

| Finding | What was done |
| --- | --- |
| B-1, a double-click confirms a reset | The rule is in `UiDialog` for every button in a footer, Replace and Delete included. See the first decision |
| M-1, long labels | The footer wraps |
| M-2, held keys | Every footer button ignores repeats, for Enter and Space, and so do the three name fields. The check in the rename field has no test that fails without it; the other two have |
| Note 1, the export form opens scrolled | Fixed |
| Note 2, scroll bar in a mirrored window | Moved to the left side. No test |
| Note 3, "Cancel export" and Replace share a place | Not covered: a single press meant for one can still land on the other in the moment the question appears |
| Note 4, "Reset all settings" | Now a question, and its button ends with "…" |
| Note 5, tidiness | Done |
| Note 6, deleting presets | Not a dialog, outside this packet |
| Note 7 | See "Answered by the lead" |

Each fix taken out of the final code, and what fails then:

```
Footer lets every press through       aDoubleClickNeverConfirms, all 11 rows (six resets, monitors, delete from the context menu; mouse, triple, touch):
                                      "the second press confirmed the question"
                                      whatStartedTheExportNeverReplaces (double-click, triple click, touch double tap): Actual "running"  Expected "replace"
Third press starts afresh             both triple click rows
Footer buttons take repeats           aHeldKeyAnswersNothing, 28 rows; aHeldEnterLeavesTheResultOpen: Actual "ready"  Expected "done"
UiButton without its Space lines      aHeldKeyAnswersNothing, the 14 rows for Space
Name fields take repeats              aHeldKeyAnswersNothing(new folder, Enter), (favourite alias, Enter)
Footer always one row                 longerButtonsStayInTheSmallestWindow: "delete: 32..195 and 203..626" in a window 540 wide
layout-reset acts at once             theLayoutCommandAsksFirst: no question
modalOpen without the reset question  theLayoutCommandAsksFirst
modalOpen without the alias dialog    aViewerKeyDoesNothingBehindTheAliasDialog
Main window comes to the front        aDetachedTree...: focus window is "viewerWindow", expected "detached-tree"
Body without onContentHeightChanged   buttonsStayInTheSmallestWindow(export, large targets): field 32,248 328x44 in 32,72 476x200
```

`Body` follows the focused control when the layout moves it, and must not move anything under the pointer when only the focus changes:

```
Body without the return to the top    buttonsStayInTheSmallestWindow(export, large targets): field 32,248 328x44 in 32,72 476x200
Return to the top on every focus      aClickInAScrolledDialogHitsItsControl, both rows: contentY Actual 0  Expected 32
```

One part has no test that fails without it: following a control whose place changes while it keeps the focus. The other two hooks cover the cases the tests reach. It stays, because the order in which the layout settles isn't fixed, and an earlier version failed two full runs that way.

The tests also caught a fault of the first version of this fix: a `TapHandler` in front of the window kept the release of every mouse click from the button below. It is a `PointHandler` now, which only looks on.

## Results

Local, Windows, Release, off screen, software renderer, with `main` at `c24483a6` merged in:

```
dialog_frame_ui   Totals: 166 passed, 0 failed, 0 skipped, 0 blacklisted, 35576ms

ui_settings ......................   Passed    2.93 sec
shortcuts_help ...................   Passed    8.19 sec
translation_coverage_ui ..........   Passed   51.87 sec
export_ui ........................   Passed   89.63 sec
high_contrast_ui .................   Passed   11.60 sec
literal_text_ui ..................   Passed   17.62 sec
tab_file_name_ui .................   Passed   79.37 sec
dialog_frame_ui ..................   Passed   35.72 sec
monitor_customization_ui .........   Passed   63.96 sec
asset_group_ui ...................   Passed  200.65 sec
b1_followup_ui ...................   Passed   88.30 sec
b1_followup_targets_ui ...........   Passed  121.63 sec
b1_followup_opened_ui ............   Passed  210.66 sec
b1_followup_opened_grid_1_ui .....   Passed  148.05 sec
b1_followup_opened_grid_2_ui .....   Passed   81.84 sec
diagnostics_folder_ui ............   Passed   32.31 sec
layout_presets_ui ................   Passed   54.04 sec
command_routing ..................   Passed   13.46 sec
command_handlers_ui ..............   Passed   98.09 sec
b1_followup_opened_preview_1_ui ..   Passed  101.89 sec
b1_followup_opened_preview_2_ui ..   Passed   90.81 sec
command_list_ui ..................   Passed   76.96 sec
```

`whatStartedTheExportNeverReplaces` failed now and then on a busy PC (4 of 714 rows, with six copies of the program running). Something else held the file that the test had just written, probably the virus scanner, and Replace said "couldn't be replaced. It may be open in another app". The guard had worked each time. For that message only, the test now tries again, as the message asks. The same load then gave no failure.

`grid_ui` (one changed test), `input_ui` and Linux run on the hosted jobs, after this commit. The report to the lead has their result.

Pictures of every dialog, in `docs/verification/dialog-frame/`: `1280x800.png`, `540x360.png`, `540x360-200.png` (200 % text), `540x360-200-large-targets.png`, and `540x360-200-longer.png` with labels that are 40 % longer. In those with 200 % text, drop-down arrows of the scrolled export form can show above the dialog. Only Qt's software renderer, which the tests use, draws them: the reviewer saw none with Direct3D 11. Settled, nothing to do.

## Decisions taken

- **A footer button ignores a press that belongs to the click before it appeared.** The frame notes the time stamp of every press in the window, whatever takes it: a menu item, a row, a button. When the dialog opens, or other buttons appear in its footer, it keeps the last one. A press that comes within the system's double-click interval of that one is ignored, and so is the next one of the same row. No timer runs, no button looks disabled, and a slow computer changes nothing, because the stamps are those of the events. Qt has no separate interval for a double tap. This is the lead's rule, with two differences: it holds for all footer buttons and not only for danger ones, because a double-click on Export could also press "Done" and close the result unread; and it also starts again when buttons change inside an open dialog, which is how Replace is covered without a rule of its own.
- **What the rule doesn't see:** a press in another window (the context menu of a detached grid, with the main window's question opening under the same point), and the press that opens the export form for the first time, because that dialog is loaded only then. The form has no danger button; Replace is covered.
- **The key that opened a dialog** needs no time: a repeat never answers, and Space answers only if it was also pressed on that button. A second real press of Enter goes to the safe button.
- **Forms focus their first field** (rename, new folder, alias, export). Typing is what the user came for, and nothing is lost by it.
- **Paste focuses its action** when it can run, as B1 settled: it replaces no file. "Stop and close Glancelot?" still focuses "Keep running", and Escape keeps the work going.
- **A press outside no longer closes a dialog with buttons.** It would throw away typed text or answer a question. Help still closes that way.
- **Escape during an export cancels it, and on the Replace question it goes back to the form.** This is how it was. A running delete still stops only with Stop.
- **One question component serves the six resets in Settings** and the command. Each question says what goes back to its default, taken from what `settings_file.cpp` resets.
- **The extension check is in `RenameFlow.qml`**, because the file services aren't in the grant.
- Titles wrap to two lines, since a title is often the question itself. A file name in the Replace question is shortened in the middle after 80 characters.
- In the result dialogs, the sentences before and after the list scroll with it, so that the names keep the space in a short window.

UI skills used: application-interface-design, layout-spacing, component-geometry, typography-ui, responsive-layout, motion-ui and design-review. The review of the pictures found two faults, both fixed: the result lists opened a few pixels down with 200 % text, and they had no scroll bar until touched.

## Answered by the lead

1. The command `layout-reset` asks first. Done.
2. "Reset viewing" stays as it is, because its question names the end-of-folder setting.
3. `modalOpen` counts the alias dialog. Done.

No open questions.

## Not verified

- V2-15 and V2-25 with a real keyboard. The tests send key events through Qt.
- A real screen reader. The test reads the name, role and description from Qt's accessibility tree.
- A real touch screen. The double tap uses touch events with their own time stamps.
- The time stamps of a real mouse. The rule for double clicks relies on them being the times of the presses; the tests set their own.
- A mirrored (right-to-left) window.
- Linux on a real desktop. The hosted job covers offscreen.
