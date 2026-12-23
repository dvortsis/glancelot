# TAB-FILE-NAME handoff

- **Branch:** `claude/tab-file-name`, PR [#78](https://github.com/dvortsis/glancelot/pull/78). The tip is the head of the PR.
- **Base:** `origin/main` `7a75bc0`, not stacked.
- **Merged in:** `origin/main` `ae63f05`. The only conflict was the include line in `CMakeLists.txt`, where both lines stay.
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022.

## What the change does

- With two or more tabs the open file's name stands to the right of the tabs. Where the bar has no room for both, the active tab shows the name instead of its folder. Its tooltip has the full name and the folder.
- There is always exactly one name in the bars. It is elided in the middle and keeps its extension.
- Before the name gets shorter than about 96 px (at the normal text size), the labelled buttons Open, Folders, Settings and Exit full screen become icons. If that isn't enough, the view menu becomes an icon too, and the brand mark, New tab and the active tab's close button go. Names, tooltips, commands and shortcuts stay.
- In the Both view the name is that of the item the preview shows, also while that photo still loads.
- A layout can hide the top bar (the Review preset does). The status bar then shows the name in its empty middle.
- The name is plain text and starts next to the tabs for right-to-left names too. A cut name shows in full in a tooltip.

![The top bar from 540 to 1180 px, with one and three tabs, framed, frameless, full screen and with 200 % text](../verification/TAB-FILE-NAME/top-bar.png)

The pictures come from the software renderer that the tests use. It doesn't clip icons, so the close icons of scrolled-away tabs appear over other items. Direct3D clips them in the same strip: see `docs/verification/STACK-CONFIRM-FIX/tabs-after-1180.png`, taken from an earlier version.

## Decisions taken

- **The name stays in the top bar.** The status bar has more room, but it hides with the pointer at rest while the top bar of a frameless window stays.
- **In a narrow bar the active tab carries the name.** A menu of tabs would have left more room, but it hides the tabs.
- **Icons before a shorter name.** On the base, one tab in a frameless window of 540 px left 34 px, which showed "I…g". With 200 % text nothing was left.
- **The name's room does not depend on the name**, so no tab moves while stepping through photos.
- **The name costs a second tab its place in some windows.** Where the active tab carries the name, it leaves room for one more tab only if the name keeps about 96 px. The other tabs are then reached by scrolling, by the tab commands or from the keyboard. Measured with two tabs, the second one active, at 1400, 1250, 1180, 1000, 900, 760, 640 and 540 px:

  | Folder names | Both tabs in view on the base, one now | One on the base, both now |
  | --- | --- | --- |
  | Short ("Harbour", "Family") | 640 framed; 1180 and 760 frameless | none |
  | Long (36 characters) | none | 1000 framed; 1250 frameless |

  At 540 px frameless the base showed no tab at all; now the active one shows.
- **On a folder or another file in the Both view** the bar names that item, as the preview does.

### When PR 59 is in

It adds `previewItem`, which is the same expression. In `ui/Main.qml`, `topPanel.shownFile` then becomes `!app.combinedMode ? viewer.fileName : app.leafName(app.previewItem)`. The tests move the cursor with keys only, so they need no change.

## Fail before

`ui/Main.qml` of `7a75bc0` with the new test program: 2 passed (set-up and clean-up), 6 failed. The first case stops after four windows, so an earlier run of it, which reported the first failure only, showed the three-tab one: `0 labels show "IMG_20260412_153002.png"`.

```text
FAIL!  : TabFileNameUiTests::theBarsNameThePhotoInEveryWindow() 'failures.isEmpty()' returned FALSE. (
one tab, frameless, 540 px: only "I…g" is drawn, 34 px wide
one tab, framed, 760 px, large: only "IM…ng" is drawn, 83 px wide
one tab, framed, 540 px, large: 0 labels show "IMG_20260412_153001.png"; the bars show: 2 of 3 | Open | Folders | Photo | Settings | Previous | Next | 84% | Fit | Info
one tab, frameless, 1180 px, large: only "IM…ng" is drawn, 97 px wide)
tests\tab_file_name_ui_tests.cpp(147) : failure location
FAIL!  : TabFileNameUiTests::unusualNamesShowAsWritten() Compared values are not the same
   Actual   (label->property("effectiveHorizontalAlignment").toInt()): 2
   Expected (int(Qt::AlignLeft))                                     : 1
tests\tab_file_name_ui_tests.cpp(175) : failure location
FAIL!  : TabFileNameUiTests::theBothViewNamesWhatThePreviewShows() 'QTest::qWaitFor([&] { if (h.fileGrid.cursorRow() != 3) QTest::keyClick(h.window, Qt::Key_End); return h.fileGrid.cursorRow() == 3 && naming(h, rows.last()).size() == 1; }, kWait)' returned FALSE. ()
tests\tab_file_name_ui_tests.cpp(197) : failure location
FAIL!  : TabFileNameUiTests::theNameStaysWhereverTheBarsAre() 'wrong.isEmpty()' returned FALSE. (1 tabs, top bar at the left: 0 labels show "p1.png"; the bars show: 1 of 2 | 640 × 400 | Open | Folders | Photo | Name | Settings | Previous | Next | 100% | Fit | Rotate | Info | one | one)
tests\tab_file_name_ui_tests.cpp(219) : failure location
FAIL!  : TabFileNameUiTests::tabsKeepTheirPlaceWhileStepping() 'wrong.isEmpty()' returned FALSE. (first: 0 labels show "a.png"; the bars show: 1 of 2 | 640 × 400 | Open | Folders | Name | Settings | Previous | Next | 100% | Fit | Rotate | Info | Photo | Grid | Both | steps | steps | steps)
tests\tab_file_name_ui_tests.cpp(246) : failure location
FAIL!  : TabFileNameUiTests::twoTabsStayInViewBesideTheName() 'wrong.isEmpty()' returned FALSE. (1180 px: 0 labels show "IMG_20260412_153001.png"; the bars show: 1 of 1 | 640 × 400 | Open | Folders | Name | Settings | Previous | Next | 100% | Fit | Rotate | Info | Photo | Grid | Both | A walk in the mountains of the north | Stud
tests\tab_file_name_ui_tests.cpp(263) : failure location
Totals: 2 passed, 6 failed, 0 skipped, 0 blacklisted, 102174ms
```

## Tests

`tab_file_name_ui_tests` at a scale of 100 % and of 200 % (`QT_SCALE_FACTOR=2`):

```text
100 %
PASS   : TabFileNameUiTests::initTestCase()
PASS   : TabFileNameUiTests::theBarsNameThePhotoInEveryWindow()
PASS   : TabFileNameUiTests::unusualNamesShowAsWritten()
PASS   : TabFileNameUiTests::theBothViewNamesWhatThePreviewShows()
PASS   : TabFileNameUiTests::theNameStaysWhereverTheBarsAre()
PASS   : TabFileNameUiTests::tabsKeepTheirPlaceWhileStepping()
PASS   : TabFileNameUiTests::twoTabsStayInViewBesideTheName()
PASS   : TabFileNameUiTests::cleanupTestCase()
Totals: 8 passed, 0 failed, 0 skipped, 0 blacklisted, 23116ms

200 %
Totals: 8 passed, 0 failed, 0 skipped, 0 blacklisted, 24941ms
```

Neighbours, once each. `grid_ui_tests` and `input_ui_tests` hold timing budgets and use the clipboard, so only their cases about the bars, tabs, the Both view and names ran here. The hosted `viewer` job runs them in full.

```text
1/4 Test #50: layout_presets_ui ................ Passed 42.01 sec
2/4 Test #61: high_contrast_ui ................. Passed 6.27 sec
3/4 Test #62: stack_confirm_ui ................. Passed 172.92 sec
4/4 Test #70: literal_text_ui .................. Passed 13.92 sec
100% tests passed out of 4

grid_ui_tests, 10 named cases
PASS   : GridUiTests::initTestCase()
PASS   : GridUiTests::combinedModesSwitchByCommandAndPointer()
PASS   : GridUiTests::framelessWindowControlsDriveTheWindow()
PASS   : GridUiTests::inactiveWindowMutesTitleBar()
PASS   : GridUiTests::keyboardFocusedToolbarStaysVisible()
PASS   : GridUiTests::foldersButtonWorksWithoutPhoto()
PASS   : GridUiTests::paneCommandsLockIndicatorAndDragCancellation()
PASS   : GridUiTests::reviewFramelessBarFitsAtEveryWidth()
PASS   : GridUiTests::topBarFollowsEveryThemeVariantLive()
PASS   : GridUiTests::topBarStatesFollowLiveThemeChanges()
PASS   : GridUiTests::settingsMergesThemesAndCommands()
PASS   : GridUiTests::cleanupTestCase()
Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 67815ms

input_ui_tests, 4 named cases
PASS   : InputUiTests::initTestCase()
PASS   : InputUiTests::tabStripSwitchesLocationsAndHidesAtOneTab()
PASS   : InputUiTests::rightToLeftMirrorsTheWorkspace()
PASS   : InputUiTests::everyInteractiveControlIsNamedForAssistiveTechnology()
PASS   : InputUiTests::focusModeHidesChromeAndEscapeRestoresIt()
PASS   : InputUiTests::cleanupTestCase()
Totals: 6 passed, 0 failed, 0 skipped, 0 blacklisted, 20980ms
```

After `main` was merged in, the program's own tests passed again: `tab_file_name_ui` 1 of 1.

The hosted Linux job ran the full suite on `dcbcd82`, which has the final QML. `folder_grid` and `input_ui` passed in full. Three things failed:

- `unusualNamesShowAsWritten`: my Linux-only file name held a `/`. Corrected in `125b079`.
- `twoTabsStayInViewBesideTheName` at 1180 px frameless: the test expected two tabs where the bar shows one (see the table above). `125b079` tests 1400 and 1250 px instead, so no test covers the hidden second tab.
- `failed_open_ui`, `largePhotosOpenReloadAndFollowEachOther`: `main` failed there in the same way at `32cd4c5`, before this branch, and this change doesn't touch it.

## Grant check

```text
CMakeLists.txt
cmake/TabFileNameTests.cmake
docs/WORK-QUEUE.yaml
docs/handoff/TAB-FILE-NAME-HANDOFF.md
docs/verification/TAB-FILE-NAME/top-bar.png
tests/input_ui_tests.cpp
tests/tab_file_name_ui_tests.cpp
ui/Main.qml
ui/UiIcon.qml
```

Outside the grant:

- `ui/Main.qml`: the buttons of the top bar (icons in a narrow bar) and the status bar's spacer, as described above.
- `ui/UiIcon.qml`: the brand's settings glyph for the icon form of Settings.
- `tests/input_ui_tests.cpp`: one line said that the title hides with two tabs. It now says that it shows the file's name.
- `docs/verification/TAB-FILE-NAME/top-bar.png`: the picture above.

No interface text changed, so the translation file is unchanged.

## Unverified

- A real display. All runs were offscreen, with generated pictures.
- Full screen at 200 % on the test screen, which is only 400 px wide then, less than the smallest window.

The ui-design-skills for application interfaces, spacing, typography, responsive layout and icons were read before the QML changes.

## Open questions for the lead

1. The window title still names the viewer's photo. In the Both view it can differ from the bar while the cursor is on a folder or a photo that is still loading. I left it, because it is outside the row.
2. In the Grid view the bar names the open photo, as before, while Delete acts on the selection.
3. With short folder names the second tab is hidden at 1180 px frameless, while Sort and "Show frame" still show. Should those two give way before the second tab does? That would change the order in which the bar drops things, so I left it.
