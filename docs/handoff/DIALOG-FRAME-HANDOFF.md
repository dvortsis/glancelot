# DIALOG-FRAME handoff: one rule for every dialog (PR 103)

| | |
| --- | --- |
| Branch | `claude/dialog-frame` |
| Base | `b9f4ad790a9c740a523bc09aba842a03f01c8679`, the tip of `lead/integrate-12` on December 24, 2026. The PR's diff against `main` also counts that batch until it lands |
| Tip | The head of PR 103. The report to the lead names the SHA |

## What changed

`ui/UiDialog.qml` holds the rule, and each dialog fills in its parts:

| Rule | How |
| --- | --- |
| Centred, and never larger than the window | Placement, width and height are in `UiDialog`. Large text gets a wider dialog |
| First focus with its ring, on every opening | `initialFocus`, through `focusWithRing()`, which also redraws the ring on an item that still had the focus |
| Cancel, then the action | `actions`, in that order. A destructive action has the danger variant |
| Escape cancels from any control | `CloseOnEscape`, or `escapeAction` where Escape means something else (the Replace question, a running export) |
| The footer stays in the window (N-2) | The buttons are the frame's own footer. What is above them scrolls |
| A name for a screen reader (N-6) | The title is the accessible name, and `message` the description |

**For a new dialog** (B2-SLIM-B3's restart report): put the text or the form in `contentItem: UiDialog.Body { ... }`, or use a `ListView` as `contentItem`. Put the buttons in `actions: [ ... ]`, the safe one first, and name it in `initialFocus`. If a field comes first, select its text in `onInitialFocusGiven`. Set `message` to the sentence a screen reader should hear. The frame does placement, scrolling, focus and Escape.

These use it: delete confirmation and results, rename, new folder, export with its Replace question, paste confirmation, "Stop and close Glancelot?", transfer results, all resets, favourite alias, and the diagnostics message in Help.

Also:

- The five page resets in Settings open a question first. Their labels now end with "…".
- Rename refuses a name that is only an extension ("Enter a name in front of the extension."). Dot files and folders keep their freedom.
- After "Set alias…" the typed text goes to the alias field. The closing menu no longer takes the focus back.
- With a detached folder tree, the alias dialog opens in the tree's window.

For B2-SLIM-B3: `renamePath` and `createFolder` are each still called in one place in `ui/RenameFlow.qml` (`executeRename`, `executeCreateFolder`).

## Files against the grant

`git diff --name-only b9f4ad79..<tip>`:

| File | Grant |
| --- | --- |
| `ui/UiDialog.qml`, `ui/SettingsDialog.qml`, `ui/MonitorSettings.qml`, `ui/ExportDialog.qml`, `ui/RenameFlow.qml`, `ui/DeleteFlow.qml`, `ui/FolderTree.qml` | The row |
| `tests/dialog_frame_ui_tests.cpp`, `cmake/DialogFrameTests.cmake`, one line in `CMakeLists.txt` | The row |
| `ui/TransferFlow.qml` | The lead's extra grant: its three dialogs. No flow logic changed |
| `ui/ShortcutCheatSheet.qml` | The brief: its message at 540x360 with 200 % text (N-2) |
| `tests/export_ui_tests.cpp` | The lead's extra grant. "Keep the file" now comes first. The assertion that it sits where Export was is replaced by the new table |
| `translations/glancelot_en_XA.ts` | 16 new texts, five changed labels. By hand, because `lupdate` isn't on this PC |
| `docs/WORK-QUEUE.yaml` | This packet's row only |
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
Body without onFocusTopChanged        aControlThatGetsTheFocusIsScrolledIntoView: exportFormulas 115..355 in 71..284
Footer without its keys               theKeysScrollALongText: contentY > 0 returned FALSE
Result list without its reset         buttonsStayInTheSmallestWindow(delete results, large targets): it opens scrolled
Alias dialog without its own parent   aDetachedTree...: Actual "viewerWindow"  Expected "detached-tree"
```

The runs also found three faults in this packet, all fixed. `b1_followup_targets_ui` failed in 6 rows, because a pane that was still due to take the focus took it from the rename dialog. That is what `keepFocus` prevents. And the scroll check let a tall switch pass although only its end was in sight. And with large targets and 200 % text, the layout moved the export field after it had been scrolled into view, so `Body` now follows the position of the focused control (`focusTop`).

## Results

Local, Windows, Release, off screen, software renderer. The code is that of this commit, before `main` is merged in:

```
dialog_frame_ui   Totals: 117 passed, 0 failed, 0 skipped, 0 blacklisted, 30296ms

1/6 Test #22: ui_settings ......................   Passed    2.34 sec
2/6 Test #29: shortcuts_help ...................   Passed    5.92 sec
3/6 Test #66: export_ui ........................   Passed  131.76 sec
4/6 Test #68: high_contrast_ui .................   Passed   10.77 sec
5/6 Test #78: literal_text_ui ..................   Passed   16.18 sec
6/6 Test #79: diagnostics_folder_ui ............   Passed   37.27 sec
100% tests passed out of 6
1/3 Test #48: monitor_customization_ui .........   Passed   56.32 sec
2/3 Test #59: b1_followup_ui ...................   Passed   92.07 sec
3/3 Test #60: b1_followup_targets_ui ...........   Passed  162.82 sec
100% tests passed out of 3
1/3 Test #49: translation_coverage_ui ..........   Passed   44.51 sec
2/3 Test #50: layout_presets_ui ................   Passed   89.30 sec
3/3 Test #58: asset_group_ui ...................   Passed  274.89 sec
100% tests passed out of 3
```

On the commit before the last change to `UiDialog.Body`, these passed too: `b1_followup_opened_ui`, `b1_followup_grid_1` and `_2`, `b1_followup_preview_1` and `_2`. `grid_ui` and `input_ui` run only on the hosted job, which has not run yet.

Pictures of every dialog, in `docs/verification/dialog-frame/`: `1280x800.png`, `540x360.png`, `540x360-200.png` (200 % text) and `540x360-200-large-targets.png`. In the last two, the drop-down arrows of the export form show above the dialog once the form is scrolled. The probable cause is Qt's software renderer, which the tests use: it seems not to clip a `Shape` that is entirely outside its view. `UiIcon` already uses the renderer that clips on the GPU. Not checked on a GPU.

## Decisions taken

- **A press that belongs to the click on Export never answers "Replace".** The lead asked for a rule about the event, not a delay: the press must begin after the question is shown. That rule alone lets a double-click through when the check is quick, because its second press begins after the question appears. So `Replace` compares the time stamps of the two presses with the system's double-click interval, and it ignores a press that is part of the same double or triple click or tap. No timer runs, the button never looks disabled, and a slow computer changes nothing, because the stamps are those of the events. Qt's style hints have no separate interval for a double tap, only a distance, and Qt's own tap handling uses the mouse interval too. The lead accepted this rule. A held Enter is stopped, whatever the interval, by `ignoreKeyRepeat` on Export, Keep the file and Replace. A second press of Enter answers "Keep the file".
- **Forms focus their first field** (rename, new folder, alias, export). Typing is what the user came for, and nothing is lost by it.
- **Paste focuses its action** when it can run, as B1 settled: it replaces no file. "Stop and close Glancelot?" still focuses "Keep running", and Escape keeps the work going.
- **A press outside no longer closes a dialog with buttons.** It would throw away typed text or answer a question. Help still closes that way.
- **Escape during an export cancels it, and on the Replace question it goes back to the form.** This is how it was. A running delete still stops only with Stop.
- **One question component serves the six resets in Settings.** Each question says what goes back to its default, taken from what `settings_file.cpp` resets.
- **The extension check is in `RenameFlow.qml`**, because the file services aren't in the grant.
- Titles wrap to two lines, since a title is often the question itself. A file name in the Replace question is shortened in the middle after 80 characters.
- In the result dialogs, the sentences before and after the list scroll with it, so that the names keep the space in a short window.

UI skills used: application-interface-design, layout-spacing, component-geometry, typography-ui, responsive-layout, motion-ui and design-review. The review of the pictures found two faults, both fixed: the result lists opened a few pixels down with 200 % text, and they had no scroll bar until touched.

## Open questions for the lead

1. The command `layout-reset` in the command list resets the layout without asking. The handler isn't in this packet's files.
2. "Reset viewing" also resets what happens at the end of a folder, but that setting is shown on the Browsing page. The question says so.
3. `modalOpen` in `ui/Main.qml` doesn't count the alias dialog.

## Not verified

- V2-15 and V2-25 with a real keyboard. The tests send key events through Qt.
- A real screen reader. The test reads the name, role and description from Qt's accessibility tree.
- A real touch screen. The double tap uses touch events with their own time stamps.
- **For the runbook, on a real screen:** set 200 % text, make the window 540x360, open "Export selection" and scroll the form. No drop-down arrow may show outside the form. The software-rendered pictures do show them there (see Results).
- Linux on a real desktop. The hosted job covers offscreen.
