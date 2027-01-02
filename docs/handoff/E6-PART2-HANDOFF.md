# E6-PART2 handoff: text at 200 %, menu ring, words and formats

One bundle on `claude/text`, PR 193: E6-PART2, MENU-ROW-CONTRAST, CONTRAST-AFTER-E6 (what was left), ACCENT-TEXT-CONTRAST (`ui/AnimationBar.qml`), LOCALE, LOST-FOLDER-STATUS and MKPATH-RACE. PRESETS-UNREADABLE was left out, and batch 27 has brought it since.

- **Base:** `64738daf`, the tip of `lead/integrate-27`, merged in with `b0f8f9f1`. The branch was cut from `e9f1f54e` (`lead/integrate-25`).
- **Tip:** the head of the PR. The last change to the program and the tests is `fa2f7fdf`.
- **ui-design-skills:** read before the work: application-interface-design, layout-spacing, typography-ui, component-geometry, responsive-layout. Read again for the second part. design-review was used after the first part only, over the code alone, because there were no pictures yet.
- **State:** `7d39c98d` compiles on Linux, and 82 of 94 programs and the three budget programs were green there. The twelve red ones are corrected in `fa2f7fdf`, which **nothing has compiled or run yet**: all testing was paused before it. See "The first run".

## What a person sees

**E6-PART2**
- Settings has a text size of 200 %. Buttons, fields and rows grow with the text. Buttons with only an icon get higher, not wider, and their icon grows half as much as the text.
- In the smallest window the settings put a control under its words when there is no room beside them, and rows of buttons wrap. The status bar leaves out what doesn't fit, the least important first.
- The empty screen keeps its name, its reason, its button and its hint at 125, 150 and 200 %. The picture goes first, and the rest is no longer made smaller when it fits. In a low window the gaps between them are smaller too.
- Tab goes to the filmstrip once and then on. Left and Right open the next photo there (Up and Down in a strip at the side), and the focus goes along. Photo / Grid / Both, the contrast choice and the text size are one Tab stop each: the arrow keys move, Space or Enter chooses.
- The badges on the tiles are as high as their text. Where they would touch, the less important one gives way: the file type first, then the word "Link" beside its icon. The rating is then also in the tile's tooltip.

**MENU-ROW-CONTRAST.** The row of a menu or of a list of choices that the keys have chosen has the focus ring around it, at least 3:1 against what is around it in every palette. The pointer gives no ring.

**CONTRAST-AFTER-E6.** The pin of the filter has the same bar as every other button that is on.

**ACCENT-TEXT-CONTRAST.** The slider of the animation bar uses the primary colour, and so does its loop switch, which also has a bar when it is on. Before, its state was only a colour.

**LOCALE.** Dates, times, numbers and sizes of files in the grid, the details of a photo and the transfers are in the system's format. One size reads the same everywhere ("1.5 MB"); before, it was "1.5 MB" in the grid and "1.53 MiB" in the details. All texts of the delete question, the folder panel, the grid, the filmstrip, the list of shortcuts and the arrangement of panes go through `qsTr()`, in whole sentences.

**LOST-FOLDER-STATUS.** While the photo of a lost folder is shown, the status bar says nothing about its place instead of "No photo", and the details keep the switch between Overview and All details.

**MKPATH-RACE.** When two windows make the settings folder at the same moment on Windows, both have it. Before, `QDir::mkpath()` could fail in one of them, and that window had no settings.

**Second part, after batch 27**
- **Filter in Both, 540x360, from 150 %:** the field keeps room for at least a few letters. The words of the chosen marks give way first, to a star with the words in its tooltip.
- **Command list:** for a drive, it says why the drive can't go to the trash. It didn't while the list had the keyboard.
- **Status bar:** "Info" is the third to get room, so it stays whole beside open panels.
- **"Layout adapted…"** is shown only where there is room for it. Between open panels that leave less, it waits until there is more. Other notices lie over the panels there, instead of being one word wide.
- **A pane in its own window** has the app's font and colours.
- **The answer to a mark:** where a low window has no room above the bar, the answer is for that moment in the bar's last row, over the count or beside the buttons, and never over a button. Where the photo's name has no room there, it says only what the key did.
- **Label buttons:** with large text beside an open panel, the four stay inside the bar.
- **Message for a left-out photo:** in a small pane its edges get smaller before its text does. **"Online only"** may take two lines in its tile, and the picture sign gives way to it.

## The merge of `lead/integrate-27`

| File | What was kept, and why |
| --- | --- |
| `src/app/metadata_inspector_model.cpp` | Theirs for the name (`displayName`, and the real name for copying), ours for the size (`sizeText`), so that a size reads the same everywhere. |
| `ui/Filmstrip.qml` | Our focus rule and whole sentences, with their `isMarked()` and `shownName()`. |
| `ui/FolderTree.qml` (6 places) | Our sentences through `qsTr()`, with their names made safe to show. |
| `ui/Main.qml`, the tab button | Their title, our button width. |
| `ui/DeleteFlow.qml` (6) | **Worth a second look.** Our texts through `qsTr()`, and all their new reasons, the list of what goes along, and their wording that other files with the same names stay. |
| `ui/PhotoGrid.qml` (6) | **Worth a second look.** The spoken name of a tile is built from a list: our sentences, and their "online only" and "cut". An online-only photo never says "loading". |
| `translations/glancelot_en_XA.ts` | Both sides' messages, then made anew with the script. |

Merged without a conflict, and wrong afterwards, so changed: the line for the files that go along with a deletion says one or many in its own sentence; two counts in `ui/DeleteFlow.qml` and the grid menu's "Move %1 items" use the system's number format; the row of the target folder is spoken in a whole sentence. `make()` in `src/app/instance_router_line.cpp` gave way to `glancelot::makeFolder()`.

## Findings of earlier reviews

| Finding | What was done |
| --- | --- |
| RATING-BADGE-REVIEW R2-1 | The comment in `src/app/theme_contrast.hpp` says now that the placeholder and the hover fill can be the same colour, as in the light olive family. |
| R2-2 | "3:1" always means against the background and the surface; the comments in the code say so already. |
| RATING-BADGE-REVIEW-R2 R2B-2 to -4 | The heights and widths of the badges are measured once in the grid, every pair of badges is checked in `theBadgeFitsEveryTile`, and the rating is in the tooltip. |
| E6-REVIEW-R2 | Rows, fields and buttons at 200 %, and the focus that could be on a tile outside the window. |

## Files, against the grant

Granted by the rows and the brief: `ui/*.qml`, `src/app/theme_contrast.hpp`, the three settings files, the new tests with their cmake files, `CMakeLists.txt` (three include lines and the new QML file), the catalog.

Outside the rows, and why:
- `src/app/metadata_model.cpp`, `src/app/metadata_inspector_model.cpp`: the details of a photo are written there, and LOCALE's acceptance names them.
- `src/app/directory_entry_model.cpp`: the size of a selection, and "1 item" / "%1 items" without a translation.
- `tests/contrast_ui_tests.cpp`, `tests/theme_tests.cpp`, `tests/rating_badge_ui_tests.cpp`, `tests/recovery_ux_ui_tests.cpp`, `tests/metadata_inspector_tests.cpp`: new rows, or the new format of a date and a size.

Second part: `ui/CullingBar.qml`, `ui/DetachedPaneHost.qml` and `ui/LeftOutPhoto.qml` for the points above, `src/app/instance_router_line.cpp` for the shared function, and tests in `command_list_ui`, `grid_header_ui`, `culling_ui`, `cloud_files_ui`, `mark_filter_ui` and `restore_ui`.

New: `ui/ChoiceButton.qml`, `src/app/locale_format.hpp`, `src/app/make_folder.hpp`.

## Tests, and what each fault must turn red

| Test | Checks | Fault, in the run `faults` unless named |
| --- | --- | --- |
| `a11y_layout_ui` `nothingIsCutOrCovered` | 540x360 at 200 %, with and without large targets: 13 screens, no control is cut, covered or has shortened text | Buttons that don't grow |
| `theEmptyScreenKeepsItsHint` (also `open_filter_ui`) | 100, 125, 150 and 200 %: everything between the bars, at full size | The name always shows |
| `textGoesTo200InTheSettings` | 200 % can be chosen, and the buttons grow | Buttons that don't grow |
| `theViewSwitchIsOneTabStop` | One Tab stop, arrows move only | Every choice is a Tab stop |
| `tabGoesFromBarToBar` | 36 photos: from the top bar to the status bar in at most four presses, the focus seen after each | The tiles are Tab stops again |
| `arrowsGoAlongTheFilmstrip` | The next tile, in view, also after scrolling away | `faults2`: the list isn't scrolled first |
| `theQuestionCountsInWords` | One file and two | The plural for one |
| `contrast_ui` `theMenuRowChosenByKeyStandsOut` | Four menus and a list of choices; one menu in every palette, and high contrast | No ring |
| `everySelectedItemHasAPrimaryMark` (in the filter's line) | The pin that is on has a mark, the button beside it has none | The pin isn't marked |
| `rating_badge_ui` `theBadgeFitsEveryTile` | No pair of badges touches | The low row always counts as clear |
| `themes` `theAccentColoursNoTextAndNoIcon` | No exception for `AnimationBar.qml` any more | The accent colour is back |
| `locale_format` `theSameFileInTwoFormats` | German and US format in the overview, all details and the grid's list | The date as the camera writes it; `faults2`: the old date in the grid's list |
| `locale_format` `whatCamerasWrite` | Dates with and without a time, and texts that are no date | The date as the camera writes it |
| `metadata_inspector` | Dates and sizes in US format | The same fault |
| `translation_coverage_ui` `thePanelsAndTheDeleteQuestion` | Folder panel, filmstrip, grid, delete question, shortcuts | "Nothing can be moved" without `qsTr()` |
| `recovery_ux` `aPhotoWithoutItsListKeepsItsDetails` | No counter beside the photo, both views of the details | The counter shows |
| `make_folder` | 16 threads make the same 300 folders | On Windows only: `QDir::mkpath()` again |

| `a11y_layout_ui` `openPanelsLeaveRoomForTheRest` | 540x360 at 200 % with three sets of panels: Info is whole, and no notice is a column of words | `faults`: other notices stay between the panels (row "folders and details"); `faults2`: "Layout adapted" always shows (the same row); `faults3`: the status bar leaves nothing out |
| `aPaneInItsOwnWindowHasTheAppsFont` | The words on every button of the folder panel's own window | The window's font is taken out |
| `theWordsForALeftOutPhotoStayLarge` | A pane of 270x240 at 200 % | The edges don't get smaller |
| `command_list_ui` `aDriveSaysWhyItStays` | The reason, with the folders pinned and over the photo | The list forgets the drive while it has the keyboard |
| `command_list_ui` `aLongNameAndItsReasonAreNotCutOff` | The marked row is in view, after Tab its shortcut is, and after Shift+Tab the row again | `faults2`: the shortcut doesn't come into view |
| `grid_header_ui` `theFilterKeepsItsField` | 100, 150 and 200 %, two kinds of filter | The words always show |
| `culling_ui` `theAnswerToAMarkHasItsPlace` | Nine heights from 360 to 520, with and without the details: the answer lies over no bar, panel or button, and every button is inside the bar | `faults`: always above the bar; `faults2`: the labels take what they want |
| `cloud_files_ui` `aTileSaysThatItsPhotoIsOnline` (Windows only) | The whole words in the tile, at 100 and 200 % | None: it needs Windows, and has no fault run |

`tabGoesFromBarToBar` starts at the last button of the top bar. The press count is therefore that of the row: strip, then status bar.

## The first run

`7d39c98d` on the Linux gate machine: it compiles. 82 of 94 programs passed, and so did the three budget programs. Twelve were red. Six were faults of the app, all from this branch, and six of a test; for one of those, `dialog_frame_ui`, that isn't proven.

| Program | Cause | Fix | Lesson |
| --- | --- | --- | --- |
| `culling_ui` | App: a binding loop. The text of the answer to a mark depended on whether it is in the bar, that on its height, and the height on the text. | The height comes from the font, and the room for the text from the bar. | What decides where a text goes must not be measured on that text. |
| `lasting_notice_ui` | App: Tab on a tile of the filmstrip started again at the front of the window. Qt passes Tab on only from an item that Tab can reach. | The tile that has the focus is such an item. | Taking an item out of the Tab order also takes away the way on from it. |
| `a11y_layout_ui` | App, three causes: the same Tab; the empty screen at 100 and 150 %, see `open_filter_ui`; lists of choices in the settings cut their longest choice, because `ComboBox.WidestText` left them at their least width. | As named, and `UiComboBox` measures its choices itself. | Check what a Qt property does with our own `contentItem`. |
| `open_filter_ui` | App: the empty screen counted the whole height between the bars, but is placed with a gap to each. It reached 3 px under a bar. | Sums and placement use the same height, and a low window has smaller gaps. | One number for how much room there is, used by both. |
| `command_list_ui` | App: at 200 % in 540 px the wider box of the shortcut left the name so little room that its row was higher than the page. | The shortcut goes under the name there, and comes into view with Tab. With large text in a low window, the gaps above the page are 16 px smaller in all, so a name of two lines with its reason fits too. | A wider neighbour makes a text that wraps higher. |
| `about_page_ui` | App: the address of a link broke inside a word. The page had been wider than its view, which hid that; the settings' buttons that wrap now made it right, and the fault showed. | Under the icon the address starts at the edge, where it fits. The test also checks that the page isn't wider than its view. | A page that is too wide hides what is cut off in it. |
| `contrast_ui` | Test: the row before had left the grid, so every row of the grid's menu was off; and the settings take the focus a moment after they open, which took it from the list. | The test shows the grid first, and waits for that focus. | Each row of a table makes its own start. |
| `dialog_frame_ui` | Probably the test: a pane's window already counts as active when the main one is, so the key went out before it had the focus. Read from the code, **not proven**. | It waits until that window has the focus and the list in it too. | For keys, wait for `focusWindow()`, not for `isActive()`. |
| `path_writes` | Test: the list of places that write. Folders are made in `make_folder.hpp` now. | New numbers, from the run's own output. | Moving a call that writes changes this list. |
| `rating_badge_ui` | Test: it wanted tiles whose rating has room only without the file type, or none at all. By the new rule the type goes first on a low tile, so there were 630 beside, 66 under and none of those. | It counts the low tiles whose type gave way. | When a rule changes, look at the counters that prove the old one. |
| `recovery_ux` | Test: in `aPhotoStaysWhenItsFolderIsLost` only the watcher is told that the folder is away, so the list keeps its three photos. | That test is as on the base again. A new one renames the folder and steps, which empties the list. | Check that a test can reach the state that it asks about. |
| `translation_coverage_ui` | Test: it never filled the filmstrip, which also hides with the bars after 2.4 seconds. | It fills the strip, and keeps it awake. | A test window needs the connections of `app/main.cpp`. |

Not reached by `rating_badge_ui` any more: a rating that only fits without the file type while a mark is on the tile, and a tile with room for no rating.

## Runs

**All testing is paused**, so nothing is queued for the new head. Each of the twelve corrections is from the log and the code. An earlier run for the merge alone (`b0f8f9f1`) ended before it compiled anything: my list named `long_paths_ui_tests`, which only Windows has. It is in the Windows plan now. Lesson: compare a list of targets with the cmake files of that system before queueing it.

When testing goes on:
- The twelve programs first, then the plain run: every test named above, every `*_ui` program whose QML changed, `window_start_ui`, and the joins of batches 26 and 27. All must be green.
- `faults`, never run so far: all tests in the table must be red, each in the function named there, except `make_folder`, `cloud_files_ui` and those marked `faults2` or `faults3`.
- `faults2`: `arrowsGoAlongTheFilmstrip` and `openPanelsLeaveRoomForTheRest` in `a11y_layout_ui`, `theSameFileInTwoFormats` in `locale_format`, `theAnswerToAMarkHasItsPlace` in `culling_ui`, and `aLongNameAndItsReasonAreNotCutOff` in `command_list_ui` must be red. The last may stay green where the box is in view by itself: then its fault shows nothing and needs another look. These faults have a run of their own, because in `faults` other ones turn the same functions red before they are reached. `nothingIsCutOrCovered` may be red too, in its rows with open folders.
- `faults3`: `openPanelsLeaveRoomForTheRest` and `nothingIsCutOrCovered` must be red, and nothing else.
- `shots`: pictures at 200 % and 540x360, light and dark, for the reviewer. They aren't part of the branch. New ones: `folders-filmstrip`, `folders-details`, `folders-details-notice`, `mark-answer`, `both-filter`.

Windows, in the plan for the lead: the build, the same tests with `cloud_files_ui` and `long_paths_ui`, and the fault `mkpath`, which must turn `make_folder` red. A race may need more than one run to show.

## Decisions taken

- **The arrows in the filmstrip open the next photo**, as before. In the small choices they only move, because a choice there changes the whole window.
- **Icon buttons grow in height only.** In width they would push the words out of the bars.
- **The counter is left out while a folder is lost**, rather than a word for it: nobody knows the photo's place, and the notice on the photo says what happened.
- **Sizes count 1024 and say kB, MB, GB**, as the file managers of Windows do. `KiB` is correct and hardly known.
- **Years have four digits** also where the system's short format has two: 1926 and 2026 are both possible for a photo. Dates of photos keep their seconds.
- **Camera values stay as on a camera:** f/2.8, 1/250 s, 35 mm, and a position that can be pasted into a map.
- **English only for 1.0** stays. No `%n`: every count has its own sentence for one, as elsewhere in the code.
- **The ring of a menu** shows only for a choice by key. In a list of choices it is always on the row that Enter takes.

- **The answer to a mark is in the bar, not over the photo's panels**, where there is no room above. Over the count it hides a number for 1.2 seconds; over a button it would take the sign that the next key needs.
- **The sign for a label from another program is left out** where large text beside an open panel leaves no room for it next to the four labels. The photo's tile in the grid still shows it.
- **"Layout adapted" can stay unseen** while panels leave too little room. It isn't sent as an ordinary notice as well, because it would then come back each time a panel opens. Settings says how to reset the layout either way.
- **The window of a pane is an `ApplicationWindow`**, so that what Qt draws by itself gets the font and colours too. The message about the graphics card takes its look from the first such window, so the window sets the colours as `Main.qml` does.
- **The shortcut under the name** in the list of commands, only where the name would have less than about 150 px at 100 %, in proportion to the text. The other way was a narrower box, which cuts "Press a shortcut…".
- **The shortcut comes into view only for the keyboard.** For a press, the page would move under the pointer before it is let go.
- **A list of choices is at least 176 and at most 440 px wide**, as before; only how its choices are measured has changed.
- **Left as they are:** the messages for an empty or failed preview are still drawn smaller as a last resort (`recovery_ux` checks it), and the controls inside the details of a photo belong to `claude/f3-gps-handoff`.

## Open questions for the lead

1. Copying or deleting a folder of the tree from the command list: the list may have lost its focus flag when the dialog closes, and the command might then not find the folder. This was so before, is only read from the code, and nothing tests it. Is it a row of its own?
2. `src/app/operation_journal.cpp`, `src/app/shell_associations.cpp` and `src/app/copy_move_service.cpp` also call `QDir::mkpath()`. They weren't named, so they are unchanged.
3. `tests/kept_marks_tests.cpp` and `tests/kept_marks_ui_tests.cpp` still use `QTest::failOnWarning` directly. They weren't named, so they are unchanged.
4. Some English words still come from C++ without a translation: "Open a photo to begin.", "No supported images in this folder.", and the labels of the overview's tags ("Date Captured"). The words that the search in Settings looks for are English too. That is fine for 1.0.

## Unverified

- The twelve corrections, the faults and the pictures, see "Runs". No picture has been looked at. Sizes are worked out from the code and the font files.
- Whether `dialog_frame_ui` was only the test. If it stays red, the menu in the pane's own window is at fault, and so is the app.
- Nothing of this packet has been compiled or run on Windows.
- `a11y_layout_ui` took 15 seconds on Linux, with failures that ended some rows early. Its limit is 240 seconds.
- Screen readers, a real high-contrast desktop and the F5A runbooks: by the user.
- The comparison view, the About page and the transfer notice at 200 %: only the About page is in the layout test.
- Shift+Tab onto a small choice whose focus was moved by the arrows can stop once more on the chosen one.

## Likely conflicts

- `claude/f3-gps-handoff`: `ui/MetadataHud.qml`.
- `claude/marks-portions`: `tests/mark_filter_ui_tests.cpp`.
- `claude/small-jan2`: `ui/CullingBar.qml` (`mark()`), the last label of `ui/DetachedPaneHost.qml`, `ui/Main.qml`, `ui/PhotoGrid.qml`, `ui/Filmstrip.qml`.
- `claude/keyboard-pan`: `ui/Main.qml`, `ui/AnimationBar.qml`, `ui/ShortcutCheatSheet.qml`.

Those with new texts also change the catalog.
