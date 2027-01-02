# TAB-FILE-NAME handoff

- **Branch:** `claude/tab-file-name`, PR [#78](https://github.com/dvortsis/glancelot/pull/78). The tip is the head of the PR.
- **Base:** `main` at `0b60bfa4` (batch 13), merged in without a conflict. `main` holds PR [#59](https://github.com/dvortsis/glancelot/pull/59), which this change needs.
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022.

## What the change does

- The bars always name the file that Delete takes, once, elided in the middle and with its extension. The target comes from PR 59's `actionTarget()`, so there is no second rule.

  | Situation | The bar shows |
  | --- | --- |
  | Photo view | the open photo |
  | Grid view, and the Both view with the keys in the grid | the item under the grid's cursor, or the ticked one |
  | Several ticked | "3 photos selected", or "3 items selected" when not all are photos |
  | The keys are in the folder tree | that folder, with the folder icon; a screen reader says "Folder" and the name |
  | Delete would take nothing | the photo shown (confirmed by the lead) |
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

- **The strip forgets a focused tab when that tab goes** (second review, finding 1). Every photo step rebuilds the tabs, and a tab that goes doesn't report that it lost the keys. One line in the tab repeater, as the reviewer tried it.
- **Beside the named tab the strip ends at its last tab** (second review, note 1). A hard flick ran on into empty room, with nothing to tap for three seconds. The wheel already left that room out; now the strip's margin does, for both.

- **Only another tab or number of tabs ends the scrolling at once.** `tabsChanged` comes with every change of the viewer's state, so a neighbour that finished decoding threw the tabs back under the finger, or before a tap. Another photo still ends it, except during a drag and the three seconds after it.
- **The strip keeps its place through a photo step** (fourth review, finding 2). A photo step builds the tabs anew. The strip's width now comes from the row's implicit width, which doesn't shrink meanwhile. The new tabs stand at 0 until the next frame, so the row is laid out before the strip scrolls to one of them. Without that a bar with eight tabs scrolled to the wrong place.
- **A wheel turn without a pointer over the strip ends after three seconds** (fourth review, note 3), because no pointer can leave. Another tab also stops that timer.

## After the fourth review

`aClickOnATabLands` read the strip's place while the window still held back finger moves. It now waits until the strip has received the finger's last position, so it counts no frames. It makes real photo steps, forward and back, under the finger and after the drag. The three-second timer is lengthened during these checks, since a slow machine could use it up; its real length is checked separately. `tabsKeepTheirPlaceWhileStepping` has a new part with eight tabs.

Repeats of `aClickOnATabLands` on the merged code (`33ffbc7c`):

| How | Passed |
| --- | --- |
| Alone | 16 of 16 |
| Six at a time | 24 of 24 |
| Inside the whole program | 6 of 6 |
| Build that can limit frames, no limit set | 1 of 1 |
| One frame every 20 ms, six at a time | 12 of 12 |
| One frame every 40 ms, six at a time | 12 of 12 |
| One frame every 150 ms, six at a time | 12 of 12 |
| **Together** | **83 of 83** |

Each rule undone on its own, three runs each, all failed:

| Undone in `ui/Main.qml` | Result |
| --- | --- |
| implicit width of the row | under the finger, previous: the strip goes from 60 to 0 |
| laying out before scrolling | `tabsKeepTheirPlaceWhileStepping`: the strip goes from 455 to 273 |
| guard for a drag and the time after it | under the finger, next: the strip goes from 60 to 0 |
| another photo ends the scrolling after a wheel turn | still scrolled after 10 s |
| another tab ends the scrolling | still scrolled after 10 s |
| timer for a wheel turn without a pointer | still scrolled after 10 s |
| a state change ends nothing | under the finger, the viewer's state changes: the strip goes from 60 to 0 |
| no margin beside the named tab | after the drag, the viewer's state changes: the strip goes from 190 to 105 |

Whole programs (offscreen, other sessions building):

```text
tab_file_name_ui_tests          100 %: 17 passed, 0 failed, 104642ms / 88391ms / 79019ms
                                200 %: 17 passed, 0 failed,  81651ms / 97727ms
input_ui_tests                  100 %: 35 passed, 0 failed, 1 skipped, 129052ms
                                200 %: 35 passed, 0 failed, 1 skipped, 176571ms
translation_coverage_ui_tests   100 %: 10 passed, 0 failed, 36422ms; 200 %: 10 passed, 0 failed, 33734ms
```

200 % is the display scale (`QT_SCALE_FACTOR=2`) here. The skipped one only takes pictures. `tab_file_name_ui_tests` also sets 200 % text itself.

`input_ui_tests` isn't written for 200 % text. A temporary build that sets it in every window has five functions that fail with the row's implicit width and with the former `childrenRect` alike: `compactMenusScrollToTheCurrentRow`, `favoritesSectionLeavesFolderListTheHeight`, `gridMenuTargetsTheItemUnderThePointerWhenScrolled`, `layoutPresetsFromCommandAndSettings` and `tabStripSwitchesLocationsAndHidesAtOneTab` (the name is in the tab then, so the title it looks for is hidden). `treeTrashRowRunsTheDeleteCommandOnTheCursorFolder` fails there at random, 3 of 12 with either width. I didn't look into the causes of the other failures, or run it with the program of `main`.

**Right to left.** With Qt's `-reverse` three functions of `tab_file_name_ui_tests` fail, the same three with the program of `065925c4`. All three expect left to right:

- `unusualNamesShowAsWritten` expects the label's alignment to be "left".
- `tabsKeepTheirPlaceWhileStepping` expects the strip to be scrolled away from 0 for the last tabs. Mirrored, those are at 0 and the first ones are not.
- `aClickOnATabLands` drags to the left. Mirrored, the first tab is at the right end, so the strip has nowhere to go that way.

The strip itself is right when mirrored. In a temporary copy of the tests I chose the first tabs instead of the last ones, and dragged to the right. With `-reverse`, `aClickOnATabLands` then passed 6 of 6, photo steps included, and `tabsKeepTheirPlaceWhileStepping` 3 of 3. With the former content width the mirrored drag failed 3 of 3 (under the finger, previous: the strip goes from 45 to 0). The mirrored eight-tab case also passes without the layout call, so it says nothing about that line.

**Not changed:** where the name stands beside the tabs (a wide bar), a state change under the finger still brings the strip back to the active tab (measured in the fourth review), and by reading a photo step does too. `main` does the same.

## After batch 12's gate

This describes `cc6cfe40`; the section above replaces its test.

`aClickOnATabLands` failed once in the Docker part: `strip->property("scrolled").toBool()` was false after the 12 moves of a flick. There were two faults.

- **The test, and the likely cause there.** The window joins the finger moves of one frame into one, and the strip follows from the second on. After slow frames 12 moves were not enough. In normal runs it followed at move 3 to 5, under CPU load as late as move 10. The finger now goes on until the strip follows, and only then drags the fixed distance.
- **The program.** A state change during a drag ended the scrolling, as described above. In about 150 recorded drags none came by itself, so it is not shown to be what the gate met.

```text
frames at most every 150 ms
  test as it was   6 of 6 failed: 'strip->property("scrolled").toBool()' returned FALSE
  test now         12 of 12 passed
test now, program as it was
  3 of 3 failed: (under the finger: tab 2 goes from 398 to 563)
test now, with the strip's old margin
  3 of 3 failed: (after the drag: tab 2 goes from 325 to 353)
six at a time, normal frames
  before 36 of 36 passed, now 36 of 36 passed
whole program now
  100 %: 17 passed, 0 failed, 87080ms; 200 %: 17 passed, 0 failed, 71126ms
```

The gate's failure itself was not reproduced on Linux: no Linux build was possible here without a download.

## Fail before

After the second review, on `a950730c`, with one part of `ui/Main.qml` undone:

```text
without onItemRemoved
FAIL!  : TabFileNameUiTests::theNameHasItsPlaceBackAfterTheKeysWereOnATab() 'failures.isEmpty()' returned FALSE. (
700 px, right: 120 px, named by: tab; before: 247 px, named by: tab
700 px, slideshow: 120 px, named by: tab; before: 247 px, named by: tab
700 px, enter: 120 px, named by: tab; before: 247 px, named by: tab
-540 px, right: 96 px, named by: statusBarTitle; before: 238 px, named by: tab
-540 px, slideshow: 96 px, named by: statusBarTitle; before: 238 px, named by: tab
-540 px, enter: 96 px, named by: statusBarTitle; before: 238 px, named by: tab)

with the strip's old margin
FAIL!  : TabFileNameUiTests::aClickOnATabLands() 'inScene(strip).contains(tabRect(2)) && !tabRect(2).intersects(inScene(named(h.window, "tab-0")->parentItem()))' returned FALSE. (tab 2 at 311, tab 0 to 319, strip to 456)
```

A width below 0 means a frameless window with 200 % text. There the status bar still holds the name, but it is hidden while the pointer rests.

`theFolderTreeNamesItsFolder` failed in its set-up with the temporary folder inside a worktree. The cause is in the test: it compared paths with case, and the tree has a folder's name as the disk writes it (`Glancelot`, `glancelot`). It now ignores case. With the temporary folder in the worktree the old comparison fails and the new one passes:

```text
FAIL!  : TabFileNameUiTests::theFolderTreeNamesItsFolder() 'tree->isVisible() && rowOf(south) > 0' returned FALSE. ()
Totals: 3 passed, 0 failed, 0 skipped, 0 blacklisted, 4309ms
```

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
PASS   : TabFileNameUiTests::theNameHasItsPlaceBackAfterTheKeysWereOnATab()
PASS   : TabFileNameUiTests::aClickOnATabLands()
PASS   : TabFileNameUiTests::theFolderTreeNamesItsFolder()
PASS   : TabFileNameUiTests::cleanupTestCase()
Totals: 17 passed, 0 failed, 0 skipped, 0 blacklisted, 80989ms

200 %
Totals: 17 passed, 0 failed, 0 skipped, 0 blacklisted, 78496ms
```

Other sessions were building during these runs. On a quieter machine the program took 48 s. The limit is 240 s. The 216 s measured before was under heavy load, so nothing was split.

Neighbours, on the same code:

```text
1/5 Test #49: translation_coverage_ui ..........   Passed   35.84 sec
2/5 Test #52: command_handlers_ui ..............   Passed   68.27 sec
3/5 Test #78: literal_text_ui ..................   Passed   13.37 sec
4/5 Test #85: tab_file_name_ui .................   Passed   71.44 sec
5/5 Test #86: info_pane_ui .....................   Passed   36.76 sec
100% tests passed out of 5
```

Three named cases of `input_ui_tests` passed too: `tabStripSwitchesLocationsAndHidesAtOneTab`, `rightToLeftMirrorsTheWorkspace` and `everyInteractiveControlIsNamedForAssistiveTechnology`.

Before this round `layout_presets_ui`, `command_routing`, `b1_followup_targets_ui`, `high_contrast_ui`, `stack_confirm_ui` and 10 named cases of `grid_ui_tests` passed; they were not run again. `b1_followup_opened_ui` and `recovery_process` did not run here at all. The first covers the changed Rename rule. The hosted jobs run all of them.

## Grant check

Compared with `main` at `0b60bfa4`:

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
