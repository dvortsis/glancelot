# INFO-PANE-FIX handoff

- **Branch:** `claude/info-pane-fix`, PR [#79](https://github.com/dvortsis/glancelot/pull/79). The tip is the head of the PR.
- **Base:** `origin/main` `7a75bc0`, not stacked.
- **Merged in:** `origin/main` `ae63f05`, then `03906e6` (batch 9 is `f2a0a39`). The conflicts were the include line in `CMakeLists.txt`, where both lines stay, and this packet's own queue row.
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022.

## Cause

The inspector showed only when two settings agreed: the saved layout's visibility, which is off in a fresh profile, and `viewer.metadataVisible`. Info and the I key changed only the second. So on a fresh profile the button lit up and nothing opened.

## What the change does

- `viewer.metadataVisible` alone decides whether the docked inspector shows. The layout remembers it, so a restart brings back what was there.
- The Info button, the I key and the pane's close button all change that one value. The button also shows as on while the inspector has its own window, and Info then closes that window.
- Info uses the selected look that Folders uses. Its tooltip names the shortcut.
- The docked inspector keeps its place while the bars hide and show. A plain surface fills its column above and below.
- Long values wrap between words. A single word longer than the line still breaks.
- A blank IPTC keyword no longer hides the XMP keywords.

## Decisions taken

- **A locked layout still lets Info open and close the pane**, for the session only. The lock protects the saved layout, not the view.
- **A frozen inspector can be closed too**, for the session. Before, it ignored Info. A frozen layout comes back exactly as it was frozen, so the inspector is open again after a restart (confirmed by the lead).
- **A preset or a layout reset** sets the inspector to the value it saves when that changes the saved value. One case is left: open the inspector with I while the layout is locked, unlock, then reset. The saved value was closed all along, so the inspector stays open until the next I. The fix needs changes where layout presets and resets start, in `Main.qml` and `SettingsDialog.qml`, and a separate one for display presets, which apply later. That is more than this packet should carry.
- **A locked layout keeps a detached inspector's window**, as it did before.
- **No change to `viewer_controller.cpp`.** Its toggle was right; the workspace ignored it.

## Fail before

`ui/Main.qml` and `ui/MetadataHud.qml` of `7a75bc0` with the new test program: 2 passed (set-up and clean-up), 6 failed.

```text
FAIL!  : InfoPaneUiTests::everyWayShowsAndHidesTheInspector() 'settles(h, true)' returned FALSE. (1180 px, I opens: pane closed, button off)
tests\info_pane_ui_tests.cpp(85) : failure location
FAIL!  : InfoPaneUiTests::onIsTheSelectedState() 'open(h)' returned FALSE. ()
tests\info_pane_ui_tests.cpp(106) : failure location
FAIL!  : InfoPaneUiTests::aRestartKeepsTheSavedLayout() 'settles(h, true)' returned FALSE. (opened: pane closed, button off)
tests\info_pane_ui_tests.cpp(116) : failure location
FAIL!  : InfoPaneUiTests::theButtonKnowsTheDetachedInspector() 'isOn(infoButton(h))' returned FALSE. ()
tests\info_pane_ui_tests.cpp(141) : failure location
FAIL!  : InfoPaneUiTests::theInspectorStaysWhenTheBarsHide() Compared doubles are not the same (fuzzy compare)
   Actual   (y())  : 19
   Expected (awake): 67
tests\info_pane_ui_tests.cpp(162) : failure location
FAIL!  : InfoPaneUiTests::longValuesWrapBetweenWords() 'lines[i].endsWith(' ') || lines[i + 1].startsWith(' ')' returned FALSE. (300 px: "a boat at dawn by the old pier with t" / "wo men and a red dog on")
tests\info_pane_ui_tests.cpp(182) : failure location
Totals: 2 passed, 6 failed, 0 skipped, 0 blacklisted, 114001ms
```

`onIsTheSelectedState` stops early on the base, because the pane doesn't open. So it also ran against this branch with only the button's old look put back:

```text
FAIL!  : InfoPaneUiTests::onIsTheSelectedState() 'button->property("variant").toString() != "primary"' returned FALSE. (the button has the primary look)
tests\info_pane_ui_tests.cpp(107) : failure location
Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 3067ms
```

The review found that `longValuesWrapBetweenWords` usually passed on the base: it measured before the value had its new width. It now waits for that width. With the base's `ui/MetadataHud.qml` it failed five times out of five, without `GLANCELOT_INFO_PANE_EVIDENCE`, each time like this:

```text
FAIL!  : InfoPaneUiTests::longValuesWrapBetweenWords() 'lines[i].endsWith(' ') || lines[i + 1].startsWith(' ')' returned FALSE. (300 px: "a boat at dawn by the old pier with t" / "wo men and a red dog on")
tests\info_pane_ui_tests.cpp(183) : failure location
Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 2216ms
```

With the fix it passed three times out of three.

`metadata_tests` with the base's `metadata_parser.cpp`:

```text
FAIL!  : MetadataTests::xmpPrecedence() Compared lists differ at index 0.
   Actual   (blankFirst.iptcKeywords): ""
   Expected ((QStringList{QStringLiteral("x1"), QStringLiteral("x2")})): "x1"
tests\metadata_tests.cpp(742) : failure location
Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 8ms
```

## Tests

`info_pane_ui_tests` at a scale of 100 % and of 200 % (`QT_SCALE_FACTOR=2`):

```text
100 %
PASS   : InfoPaneUiTests::initTestCase()
PASS   : InfoPaneUiTests::everyWayShowsAndHidesTheInspector()
PASS   : InfoPaneUiTests::onIsTheSelectedState()
PASS   : InfoPaneUiTests::aRestartKeepsTheSavedLayout()
PASS   : InfoPaneUiTests::theButtonKnowsTheDetachedInspector()
PASS   : InfoPaneUiTests::theInspectorStaysWhenTheBarsHide()
PASS   : InfoPaneUiTests::longValuesWrapBetweenWords()
PASS   : InfoPaneUiTests::cleanupTestCase()
Totals: 8 passed, 0 failed, 0 skipped, 0 blacklisted, 34663ms

200 %
Totals: 8 passed, 0 failed, 0 skipped, 0 blacklisted, 34210ms
```

Neighbours, once each:

```text
1/6 Test #33: metadata ......................... Passed 0.65 sec
2/6 Test #48: monitor_customization_ui ......... Passed 26.46 sec
3/6 Test #50: layout_presets_ui ................ Passed 40.38 sec
4/6 Test #68: metadata_safety .................. Passed 0.38 sec
5/6 Test #70: literal_text_ui .................. Passed 9.88 sec
6/6 Test #74: info_pane_ui ..................... Passed 19.45 sec
100% tests passed out of 6
1/4 Test #49: translation_coverage_ui .......... Passed 28.51 sec
2/4 Test #51: command_routing .................. Passed 9.88 sec
3/4 Test #52: command_handlers_ui .............. Passed 53.88 sec
4/4 Test #54: perf_enum_ui ..................... Passed 234.77 sec
100% tests passed out of 4
```

After the review's fix and the merge of `03906e6`, the program's own tests passed again, at 200 % too:

```text
1/2 Test #33: metadata .........................   Passed    1.25 sec
2/2 Test #78: info_pane_ui .....................   Passed   69.35 sec
100% tests passed out of 2

200 %
Totals: 8 passed, 0 failed, 0 skipped, 0 blacklisted, 19697ms
```

The neighbours were not run again. The hosted full suite passed on Windows and Linux on `a76c220`, which has the final product code of this branch.

Failure and cancellation cases: a locked and a frozen layout, a detached inspector, a restart with the pane open and closed, a blank keyword ahead of the XMP ones.

## Grant check

```text
CMakeLists.txt
cmake/InfoPaneTests.cmake
docs/WORK-QUEUE.yaml
docs/handoff/INFO-PANE-FIX-HANDOFF.md
src/app/metadata_parser.cpp
tests/info_pane_ui_tests.cpp
tests/metadata_tests.cpp
ui/Main.qml
ui/MetadataHud.qml
```

- `src/app/metadata_parser.cpp` and `tests/metadata_tests.cpp` are the metadata reader that the lead's brief added.
- No interface text changed, so the translation file is unchanged.

## Unverified

- A real display. All runs were offscreen, with generated pictures.
- `input_ui` and `folder_grid` in full. They hold timing budgets, so the hosted `viewer` job runs them.

## Open questions for the lead

None.
