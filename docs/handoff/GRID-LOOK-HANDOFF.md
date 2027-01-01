# GRID-LOOK handoff: header, folder panel, menu and readable colours

- **Branch:** `claude/grid-look`, PR [dvortsis/glancelot#184](https://github.com/dvortsis/glancelot/pull/184) (draft), against `lead/integrate-24`
- **Exact base:** `b00fbeb8b96931e3ff33b4dda50512256800ddf2`, the tip of `lead/integrate-24`
- **Code tip:** the last commit before this document's
- **State:** neither compiled nor tested yet. One Linux test run and one fault run are queued, and the Windows runs are planned. See "Tests"

| Packet | Commit's scope | Can it be taken out alone? |
|---|---|---|
| GRID-HEADER-STATES | `feat(grid): say when a filter hides everything` | Yes, with its texts in the test translation |
| FOLDER-PANEL-OVERLAY | `feat(ui): give an open folder panel its own space` | Yes. The header's rows with the folder panel then need a pinned one, which they have |
| MENU-TARGET | `feat(grid): let the grid's menu act on the files it was opened for` | Yes, with its texts in the test translation |
| ACCENT-TEXT-CONTRAST | `fix(theme): use readable colours` | Yes |

## What a person sees

**Header of the grid**
- A filter that matches nothing says "Nothing matches “zzz”" (or "No photos match “zzz”" with a type chosen), and has a button "Clear filter". The preview beside it says that the filter hides everything. It used to say that the folder is empty.
- The controls stay where they are when files are selected, a type is chosen or the filter opens. The filter's field has a line of its own below the header.
- In a narrow pane the header drops what it needs least, in this order: the name of the trash button, the names of the types, the word "selected", the types themselves. The name of the folder keeps 120 px while there is room for it.
- "Invert selection" has an icon. An icon name that doesn't exist is reported in the log.

**Folder panel**
- From 720 px an open folder panel has its own space beside the grid, pinned or not. Over a photo an unpinned one floats as before, so the photo stays where it is.

**Menu of the grid**
- Open, Rename and Show in folder take the file under the pointer, and name it if several are selected. Copy path, Compare and Move to the trash take all that is selected and say how many.
- On empty space there is only Up and Select all.
- The menu is for the files that it was opened for. If one leaves the folder while the menu is open, the command says so and touches nothing else. If another file took the name, a deletion names it and leaves it in place.
- By key and by command, Copy path, Copy file, Show in folder and export take what the pane with the keys shows.
- A double-click works while a finger rests in the window.

**Colours**
- The answer after an import, an export or a reset in the settings, and "filtered" and the exposure in the details, are in the text colour. The pin of a place is in the muted one. The accent had as little as 1.37:1 there.
- In "Displays and workspaces" the chosen page's focus ring has a gap to the fill.

## Files changed, against the grant

`git diff --name-only b00fbeb8..<tip>`: `ui/PhotoGrid.qml`, `ui/Main.qml`, `ui/UiIcon.qml`, `ui/SettingsDialog.qml`, `ui/MetadataHud.qml`, `ui/MonitorSettings.qml`, `translations/glancelot_en_XA.ts`, the new tests `grid_header_ui`, `folder_panel_ui` and `menu_target_ui` with a cmake file each, `tests/contrast_ui_tests.cpp`, `tests/theme_tests.cpp`, three include lines in `CMakeLists.txt`, and this document. All are granted. In `ui/Main.qml` there is more than the grid's menu and the dock rule:
- `actionTarget()` and `actionSeen()` with their helpers, and `exportFlow`, because the row asks that the commands follow the focused pane
- one line of `previewState` and one text, for the filter that hides everything

`ui/DeleteFlow.qml` and `ui/Theme.qml` were granted and needed no edit.

## How the menu keeps its target

`openGridMenu` notes the file under the pointer, the selection, the folder and `gridSeen()`, which is the record of the files as they were shown (SHOWN-FILE-IDENTITY). When a row is chosen, `gridMenu.run` leaves out what the folder no longer has and puts the rest into `photoGrid.menuChoice`. `actionTarget()`, `actionSeen()` and the grid's own handlers use that while the command starts, and it is taken back right after. So the menu passes the same paths and the same record as the keys do, and there is no second way into a deletion. A deletion gets all the files that were meant, so its question can name those that are gone.

## Tests

**Queued on Linux:** see the pull request's last comment or the lead's log for the results. Expected green: every test that loads a changed file.

| Test | Covers |
|---|---|
| `grid_header_ui` | no match with a name, a marker, a type and in the Both view; no control moves; the header fits; icons |
| `folder_panel_ui` | beside a grid it has its space, elsewhere it floats |
| `menu_target_ui` | labels and counts, empty space, a changed selection, a file that leaves, one of several that leaves, another file with the name, the pane with the keys, the double-click |
| `contrast_ui` | the three texts and the icon in all 80 palettes, and the ring of the chosen page in three families, light and dark |
| `themes` | no QML file but `AnimationBar.qml` uses the accent |

**Fail-before:** one fault run, tag `faults`, takes the fixes back. These must be red, and nothing else has to be:

| Program | Red |
|---|---|
| `grid_header_ui` | `aFilterThatHidesEverythingSaysSo`, `noControlMoves`, `theHeaderFitsItsPane` (at least one row), `invertHasAnIcon`, `everyIconIsDefined`, `anUndefinedIconIsReported` |
| `folder_panel_ui` | `besideAGridItHasItsOwnSpace`, `elsewhereItFloats` |
| `menu_target_ui` | `theRowsSayWhatTheyTake`, `theSelectionChangesUnderTheMenu`, `thePhotoLeavesUnderTheMenu`, `oneOfSeveralLeavesUnderTheMenu`, `anotherPhotoTakesTheNameUnderTheMenu`, `aCommandTakesWhatItsPaneShows` (the preview and the tree; the grid's row stays green), `aDoubleClickWorksBesideARestingFinger` |
| `contrast_ui` | `theRingOfAChosenTabIsSeenOnBothSides`, `theRingsAndTheDotAreSeenInEveryPalette` (the four new places only) |
| `themes` | `theAccentColoursNoTextAndNoIcon` |

If one of them is green, its check can't fail and has to be looked at.

**Windows:** the new programs, `contrast_ui`, `folder_grid`, `input_ui` and the other programs for file commands. The paths and the clipboard's line ends differ there.

## Decisions taken

- **The filter has its own line.** In the header's line it pushed the other controls aside, and a pane of the Both view has no room for it. Alternative: a fixed place for it, which would take the folder's name away.
- **The header's width goes by fixed samples** (99,999 selected), not by what is selected now, so nothing jumps while the selection grows.
- **The trash button still shows only with a selection.** Its place is kept free.
- **Compare with the open photo** stays a command for the whole selection, with a count.
- **A file that left** is said to be "not in this folder any more". The menu doesn't know whether it was deleted or moved.
- **With nothing selected in the grid,** Copy path, Show in folder and export take the preview's photo in the Both view. They change no file. Delete, rename, cut and copy still take nothing then (B1-FOLLOWUP).
- **The tree's topmost folder** counts as nothing chosen for these commands, so the grid's or the preview's file is taken.
- **The exposure** was in the primary colour, with 3.73:1 in Olive light. The row doesn't name it, but it is the same fault.
- **Below 800 px** in the Both view an open folder panel can make the split turn vertical. A pinned one does so today.

## Open questions for the lead

- `ui/AnimationBar.qml` draws the played part of its slider, the pressed handle and the frame of the loop switch in the accent, which is below 3:1 on light surfaces. It wasn't granted, and `themes` leaves that one file out. Suggested: the primary colour, in another packet.

## Unverified

- Everything above, until the runs are in. In particular no picture of the header or the panel has been looked at.
- A real touch screen, a real second display, and screen readers.
- The UI skills `application-interface-design` and `iconography-ui` were read. The rest were used only as far as the project's components already carry them.

## Likely conflicts

- PR 166 (cloud files) also edits `ui/PhotoGrid.qml` and `ui/Main.qml`, in other places as far as read.
- PR 183 (BUILD-ONCE) changes how test programs get their sources. The three new cmake files need the same change.
