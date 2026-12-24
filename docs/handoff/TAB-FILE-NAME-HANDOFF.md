# TAB-FILE-NAME handoff

- **Branch:** `claude/tab-file-name`, PR [#78](https://github.com/dvortsis/glancelot/pull/78). The tip is the head of the PR.
- **Base:** `origin/lead/integrate-10` at `0b3bdfe562ddb70904efe2b262b9fa841f5f04c6`, merged in. It holds `main`, PR [#59](https://github.com/dvortsis/glancelot/pull/59), which this change needs, and PR [#79](https://github.com/dvortsis/glancelot/pull/79). The conflicts were the Info button in `ui/Main.qml`, where both changes stay, the include line in `CMakeLists.txt` and this packet's queue row.
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022.

## What the change does

- The bars always name the file that Delete takes, once, elided in the middle and with its extension. The target comes from PR 59's `actionTarget()`, so there is no second rule.

  | Situation | The bar shows |
  | --- | --- |
  | Photo view | the open photo |
  | Grid view, and the Both view with the keys in the grid | the item under the grid's cursor, or the ticked one |
  | Several ticked | "3 photos selected", or "3 items selected" when not all are photos |
  | The keys are in the folder tree | that folder, with the folder icon; a screen reader says "Folder" and the name |
  | Delete would take nothing | the photo shown |
  | A slideshow in the Both view | the photo on the screen, because the grid's cursor follows it; with several ticked, their number |
  | A folder is loading in the Both view | nothing, in the same place, until it has loaded |

- With two or more tabs the name stands to the right of the tabs. Where the bar has no room for both, the active tab shows the name instead of its folder. Its tooltip and its description for a screen reader have the full name.
- With exactly one file ticked, Rename takes that file, as Delete and Cut do. Before, it took the one under the cursor.
- Scrolling the tabs by wheel never moves that tab out of view: it stays at the edge and the others pass behind it. With the keys on another tab, both show. Where even that has no room (540 px with 200 % text), the tab with the keys shows and the status bar has the name until the keys leave. If the layout hides the status bar too, the name stays in its tab.
- Before the name gets shorter than about 96 px (at the normal text size), Sort and "Show frame" go, then the labelled buttons become icons, then the view menu does, and the brand mark, New tab and the active tab's close button go. New tab and Close tab have no default shortcut; command search still runs them.
- A layout can hide the top bar (the Review preset does). The status bar then shows the name, and makes room for it first. The other parts stay as far as they fit, in this order: Open, Back to photo, Info, Previous and Next, the grid's count, zoom, the photo's count, Fit, Rotate, the grid's summary, the photo's size. A running slideshow and a waiting key chord always show.
- The name is plain text and starts next to the tabs for right-to-left names too. A cut name shows in full in a tooltip.

![The top bar with one, two and three tabs from 540 to 1250 px, a selection, a folder, keys on another tab, and the status bar with the top bar hidden at 100, 150 and 200 % text](../verification/TAB-FILE-NAME/top-bar.png)

The pictures come from the software renderer that the tests use. It doesn't clip icons, so the close icons of scrolled-away tabs appear over other items. Direct3D clips them in the same strip: see `docs/verification/STACK-CONFIRM-FIX/tabs-after-1180.png`, taken from an earlier version.

## Decisions taken

- **The name stays in the top bar.** The status bar has more room, but it hides with the pointer at rest while the top bar of a frameless window stays.
- **In a narrow bar the active tab carries the name.** A menu of tabs would have left more room, but it hides the tabs.
- **Icons before a shorter name.** On the base, one tab in a frameless window of 540 px left 34 px, which showed "I…g". With 200 % text nothing was left.
- **The name's room does not depend on the name**, so no tab moves while stepping through photos.
- **Sort and "Show frame" go before the second tab does.** The review preferred that, and without it a tab reached by keyboard was covered at 700 px.
- **"Items" and "photos".** Up to 500 ticked files are listed to see whether all are photos. A larger selection is only counted and always says "items", so that selecting a whole folder stays quick.
- **A folder has the tree's folder icon in front of its name.** The icon stands inside the label, so nothing else in the bar moves when the keys enter or leave the tree.
- **The tabs move for the keyboard, not for a press.** A strip that scrolls when a tab gets focus from a mouse press moves the tab under the pointer.
- **After a drag the tabs stay for three seconds**, unless a tab is chosen. The review asked to end this with the drag. In the test the strip already jumped back as the finger lifted, so the tab that the drag had brought into view could not be tapped.
- **What stays in a narrow status bar.** A part that doesn't fit is left out, and a smaller, less important one may still take the room that remains. So at 540 px and 200 % text the zoom shows while Previous and Next don't.
- **After a click in the tree** the bar follows the keys: the folder while the tree has them, the photo once the grid or the photo has them.

## Fail before

The five cases added after the review, with `ui/Main.qml` as reviewed plus PR 59 (`2a465710`):

```text
FAIL!  : TabFileNameUiTests::theBarsNameWhatDeleteTakes() 'wrong.isEmpty()' returned FALSE. (view-grid, 1 tabs: 0 labels show "g4.png"; the bars show: g2.png | 5 of 6 | ...)
FAIL!  : TabFileNameUiTests::theStatusBarKeepsRoomForTheName() 'failures.size() < 4' returned FALSE. (
view-preview, 1180 px, text 100 %: no statusPrevious
view-preview, 1180 px, text 100 %: no statusNext
view-preview, 540 px, text 150 %: only "…" is drawn, 28 px wide
view-preview, 760 px, text 150 %: 135 px wide)
FAIL!  : TabFileNameUiTests::theNameStaysWhileTheTabsScroll() 'wrong.isEmpty() && inside(tab)' returned FALSE. (700 px, tab 2 active, turn 1 of 120: the name is cut off: 510..638 in 378..562)
FAIL!  : TabFileNameUiTests::theFolderTreeNamesItsFolder() 'wrong.isEmpty()' returned FALSE. (1180 px, one tab, keys in the tree: 0 labels show "south"; the bars show: IMG_20260412_153000.png | 1 of 1 | ...)
```

The two `statusPrevious` and `statusNext` lines only say that the old file didn't name those buttons.

`theSlideshowNamesThePhotoOnScreen` passes there, because PR 59 fixes the cause. Without PR 59's line that makes an opened photo the preview's source it fails: `step 0: 0 labels show "s4.png"; the bars show: s3.png | 3 of 4 | ...`

Each of these with one part of the final `ui/Main.qml` taken out:

```text
tree rows not followed      theFolderTreeNamesItsFolder: the bar shows "apple", a folder that is gone; Delete takes nothing
a huge selection is listed  aHugeSelectionIsOnlyCounted: listed 23 times, expected 22
Rename as before            theBarsNameWhatDeleteTakes: Rename takes "g1.png", expected "g3.png"
no place kept while loading theBarKeepsStillWhileAFolderLoads: the bar shows "No photo open", expected ""
a press moves the tabs      aClickOnATabLands: -540 px, tab 2 active, wheel -120, click on tab 1: the tab moves under the press
status bar not looked at    aClickOnATabLands: no status bar, keys on tab 0: 0 labels show "IMG_20260412_153000.png"
drag never ends             aClickOnATabLands: the strip still counts as scrolled after 10 s
no accessible description   theNameStaysWhileTheTabsScroll: description "", expected "IMG_20260412_153000.png"
```

The first six cases, from before the review:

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
PASS   : TabFileNameUiTests::theBarsNameWhatDeleteTakes()
PASS   : TabFileNameUiTests::theSlideshowNamesThePhotoOnScreen()
PASS   : TabFileNameUiTests::aHugeSelectionIsOnlyCounted()
PASS   : TabFileNameUiTests::theBarKeepsStillWhileAFolderLoads()
PASS   : TabFileNameUiTests::theStatusBarKeepsRoomForTheName()
PASS   : TabFileNameUiTests::theNameStaysWhileTheTabsScroll()
PASS   : TabFileNameUiTests::aClickOnATabLands()
PASS   : TabFileNameUiTests::theFolderTreeNamesItsFolder()
PASS   : TabFileNameUiTests::cleanupTestCase()
Totals: 16 passed, 0 failed, 0 skipped, 0 blacklisted, 215617ms

200 %
Totals: 16 passed, 0 failed, 0 skipped, 0 blacklisted, 63523ms
```

The first run took so long because other sessions were building. The test's limit is 240 s.

Neighbours, once each, with the final `ui/Main.qml` on `c0970c74`:

```text
1/7 Test #49: translation_coverage_ui ..........   Passed   33.65 sec
2/7 Test #50: layout_presets_ui ................   Passed   56.74 sec
3/7 Test #51: command_routing ..................   Passed   17.38 sec
4/7 Test #52: command_handlers_ui ..............   Passed   86.46 sec
5/7 Test #60: b1_followup_targets_ui ...........   Passed   69.41 sec
6/7 Test #68: high_contrast_ui .................   Passed    5.76 sec
7/7 Test #86: info_pane_ui .....................   Passed   20.32 sec
100% tests passed out of 7
```

Before the last round of fixes these passed too: `literal_text_ui`, `stack_confirm_ui`, 10 named cases of `grid_ui_tests` and 4 named cases of `input_ui_tests`. They were not run again, because a full gate held the machine. `b1_followup_opened_ui` and `recovery_process` did not run here at all. The first covers the changed Rename rule. The hosted jobs run all of them.

After these runs only `0b3bdfe5` was merged in: one test of PR 59, tooling and documents, no product code.

## Grant check

Compared with `0b3bdfe5`:

```text
CMakeLists.txt
cmake/TabFileNameTests.cmake
docs/WORK-QUEUE.yaml
docs/handoff/TAB-FILE-NAME-HANDOFF.md
docs/verification/TAB-FILE-NAME/top-bar.png
tests/input_ui_tests.cpp
tests/tab_file_name_ui_tests.cpp
tests/translation_coverage_ui_tests.cpp
translations/glancelot_en_XA.ts
translations/pseudolocalize.py
ui/Main.qml
ui/UiIcon.qml
```

Outside the grant:

- `ui/Main.qml`: the buttons of the top bar and the parts of the status bar, as described above.
- `ui/UiIcon.qml`: the brand's settings glyph for the icon form of Settings.
- `tests/input_ui_tests.cpp`: one line said that the title hides with two tabs. It now says that it shows the file's name.
- `translations/glancelot_en_XA.ts`, `translations/pseudolocalize.py`, `tests/translation_coverage_ui_tests.cpp`: three new texts, two of them the first with plural forms, which the generator and the coverage test didn't know. `lupdate` isn't available here, so the entries were added by hand.
- `docs/verification/TAB-FILE-NAME/top-bar.png`: the picture above.

## Unverified

- A real display. All runs were offscreen, with generated pictures.
- Full screen at 200 % on the test screen, which is only 400 px wide then, less than the smallest window.

The ui-design-skills for application interfaces, spacing, typography, responsive layout and icons were read before the QML changes.

## Open questions for the lead

1. The window title still names the viewer's photo, which can differ from the bar in the Grid and Both views. I left it, because it is outside the row.
2. "Reveal in file manager" still takes the file under the grid's cursor when one other file is ticked. Rename, Delete and Cut take the ticked one. I left it, because only Rename was asked for.
