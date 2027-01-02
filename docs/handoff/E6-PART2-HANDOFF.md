# E6-PART2 handoff: text at 200 %, menu ring, words and formats

One bundle on `claude/text`, PR 193: E6-PART2, MENU-ROW-CONTRAST, CONTRAST-AFTER-E6 (what was left), ACCENT-TEXT-CONTRAST (`ui/AnimationBar.qml`), LOCALE, LOST-FOLDER-STATUS and MKPATH-RACE. PRESETS-UNREADABLE is left out, see "Decisions taken".

- **Base:** `e9f1f54ecde3fdb5275de6d8a13637b448419794`, the tip of `lead/integrate-25` when the branch was cut.
- **Tip:** the head of the PR. The code is complete at `62dbeb97aa9f42897e9806fa8430d69c7b2f63d7`, unless a later commit on the PR says otherwise.
- **ui-design-skills:** read before the work: application-interface-design, layout-spacing, typography-ui, component-geometry, responsive-layout. design-review at the end, over the code alone, because there were no pictures yet.
- **Nothing has been compiled or run yet.** The runs are queued on the Linux gate machine, see "Runs".

## What a person sees

**E6-PART2**
- Settings has a text size of 200 %. Buttons, fields and rows grow with the text. Buttons with only an icon get higher, not wider, and their icon grows half as much as the text.
- In the smallest window the settings put a control under its words when there is no room beside them, and rows of buttons wrap. The status bar leaves out what doesn't fit, the least important first.
- The empty screen keeps its name, its reason, its button and its hint at 125, 150 and 200 %. The picture goes first, and the rest is no longer made smaller when it fits.
- Tab goes to the filmstrip once and then on. Left and Right open the next photo there (Up and Down in a strip at the side), and the focus goes along. Photo / Grid / Both, the contrast choice and the text size are one Tab stop each: the arrow keys move, Space or Enter chooses.
- The badges on the tiles are as high as their text. Where they would touch, the less important one gives way: the file type first, then the word "Link" beside its icon. The rating is then also in the tile's tooltip.

**MENU-ROW-CONTRAST.** The row of a menu or of a list of choices that the keys have chosen has the focus ring around it, at least 3:1 against what is around it in every palette. The pointer gives no ring.

**CONTRAST-AFTER-E6.** The pin of the filter has the same bar as every other button that is on.

**ACCENT-TEXT-CONTRAST.** The slider of the animation bar uses the primary colour, and so does its loop switch, which also has a bar when it is on. Before, its state was only a colour.

**LOCALE.** Dates, times, numbers and sizes of files in the grid, the details of a photo and the transfers are in the system's format. One size reads the same everywhere ("1.5 MB"); before, it was "1.5 MB" in the grid and "1.53 MiB" in the details. All texts of the delete question, the folder panel, the grid, the filmstrip, the list of shortcuts and the arrangement of panes go through `qsTr()`, in whole sentences.

**LOST-FOLDER-STATUS.** While the photo of a lost folder is shown, the status bar says nothing about its place instead of "No photo", and the details keep the switch between Overview and All details.

**MKPATH-RACE.** When two windows make the settings folder at the same moment on Windows, both have it. Before, `QDir::mkpath()` could fail in one of them, and that window had no settings.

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

New: `ui/ChoiceButton.qml`, `src/app/locale_format.hpp`, `src/app/make_folder.hpp`.

## Tests, and what each fault must turn red

| Test | Checks | Fault, in the run `faults` unless named |
| --- | --- | --- |
| `a11y_layout_ui` `nothingIsCutOrCovered` | 540x360 at 200 %, with and without large targets: 13 screens, no control is cut, covered or has shortened text | Buttons that don't grow |
| `theEmptyScreenKeepsItsHint` | 100, 125, 150 and 200 %: everything between the bars, at full size | The name always shows |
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
| `recovery_ux` `aPhotoStaysWhenItsFolderIsLost` | No counter beside the photo, both views of the details | The counter shows |
| `make_folder` | 16 threads make the same 300 folders | On Windows only: `QDir::mkpath()` again |

`tabGoesFromBarToBar` starts at the last button of the top bar. The press count is therefore that of the row: strip, then status bar.

## Runs

Queued on the Linux gate machine for `62dbeb97`, none seen yet:
- the test run: every test named above, and the tests that load the shipped window or compile a changed file, must be green;
- `faults`: all tests in the table except `make_folder` must be red, each in the function named there;
- `faults2`: `arrowsGoAlongTheFilmstrip` in `a11y_layout_ui` and `theSameFileInTwoFormats` in `locale_format` must be red, and nothing else. These two faults have a run of their own, because in `faults` other ones turn the same functions red before they are reached;
- `shots`: pictures at 200 % and 540x360, light and dark, for the reviewer. They aren't part of the branch.

Windows, in the plan for the lead: the build, the same tests, and the fault `mkpath`, which must turn `make_folder` red. A race may need more than one run to show.

## Decisions taken

- **PRESETS-UNREADABLE is left out.** PR 170 changes the same files (`pane_layout.cpp`, `settings_file.cpp`, `layout_preset_names.hpp`). Its work is in this base, so the row can be started next.
- **The arrows in the filmstrip open the next photo**, as before. In the small choices they only move, because a choice there changes the whole window.
- **Icon buttons grow in height only.** In width they would push the words out of the bars.
- **The counter is left out while a folder is lost**, rather than a word for it: nobody knows the photo's place, and the notice on the photo says what happened.
- **Sizes count 1024 and say kB, MB, GB**, as the file managers of Windows do. `KiB` is correct and hardly known.
- **Years have four digits** also where the system's short format has two: 1926 and 2026 are both possible for a photo. Dates of photos keep their seconds.
- **Camera values stay as on a camera:** f/2.8, 1/250 s, 35 mm, and a position that can be pasted into a map.
- **English only for 1.0** stays. No `%n`: every count has its own sentence for one, as elsewhere in the code.
- **The ring of a menu** shows only for a choice by key. In a list of choices it is always on the row that Enter takes.

## Open questions for the lead

1. `make()` in `src/app/instance_router_line.cpp` (`lead/one-window`, not in this base) does what `glancelot::makeFolder()` in `src/app/make_folder.hpp` does. At the join it should use that one.
2. `src/app/operation_journal.cpp`, `src/app/shell_associations.cpp` and `src/app/copy_move_service.cpp` also call `QDir::mkpath()`. They weren't named, so they are unchanged.
3. Some English words still come from C++ without a translation: "Open a photo to begin.", "No supported images in this folder.", and the labels of the overview's tags ("Date Captured"). The words that the search in Settings looks for are English too. That is fine for 1.0.

## Unverified

- Everything that needs a run, see "Runs". No picture has been looked at.
- Screen readers, a real high-contrast desktop and the F5A runbooks: by the user.
- The comparison view, the About page and the transfer notice at 200 %: only the About page is in the layout test.
- Shift+Tab onto a small choice whose focus was moved by the arrows can stop once more on the chosen one.

## Likely conflicts

- `claude/keys` (PR 191): `ui/PhotoGrid.qml`, a text conflict. `ui/UiButton.qml`, `ui/Main.qml` and `ui/TransferFlow.qml` merge by themselves. Both change the catalog.
- `lead/one-window`: none in text, but see question 1.
