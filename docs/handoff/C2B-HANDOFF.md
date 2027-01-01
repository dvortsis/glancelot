# C2B handoff: session tags, a filter by marks, and its file commands

- **Branch:** `claude/c2b`, PR [dvortsis/glancelot#186](https://github.com/dvortsis/glancelot/pull/186) (draft), against `claude/grid-look`
- **Exact base:** `f4a8ead55ddfa98e3f20d7c139dca559396b4d21`, the tip of `claude/grid-look` (PR 184)
- **Code tip:** `57c59e4312056b0434607705947ec70f0e295000`. Only this document changed after it
- **State:** nothing has been compiled or tested yet. A Linux test run and a fault run are queued on the code tip, and the Windows runs are planned. See "Tests"

| Commit | What |
|---|---|
| `5eef2691` | the tag and the filter |
| `57c59e43` | the file commands for the filtered photos, and marks that go before a file command |

## What a person sees

**Tags**
- **Insert** tags the open photo or the grid's selection, and takes the tag away if all of them have it. The bar over the photo has a button for it, and the grid's menu a row. A tag shows on the tile and in the bar.
- A tag is in no file. It stays when the folder changes, goes along when Glancelot moves or renames the photo, and ends with the app. "Remove all tags of this session" takes them all away.

**Filter**
- **Ctrl+Shift+M**, or the button "Marks" in the grid's header, opens a menu: Picked, Rejected, Unreviewed, Tagged, 1 to 5 stars or more. It works together with the name filter and the type chips. The header names it, and "Clear filter", Escape and the command for it end it.
- Next and previous, and the buttons for them, pass by what the filter hides.
- A photo that its own mark takes out of the filter stays until the person goes on. Next goes on from its place.
- While the folder is read the header says so. Photos whose marks can't be read or contradict each other are counted behind a sign, and no filter shows them.

**Commands for all photos that the filter shows**
- "Move the rejected photos to the Recycle Bin" (**Ctrl+Backspace**), and without a key: move to the Recycle Bin, copy, cut, and copy the paths of all shown photos. They are in the filter's menu with their number, and in the command list. **Delete**, **Ctrl+C** and **Ctrl+X** mean what they meant.
- They need the grid in view, a filter and no selection. Otherwise they say what is missing and do nothing. From the photo alone, Ctrl+Backspace opens the grid with the rejected photos; pressed again, it asks.
- The confirmation is the existing one. It says how many photos stay and why, and has a switch for rejected photos that also have stars. It is off each time.
- If a mark changes while the question is open, nothing is moved. The question stays with a new list and says so.

**Marks and file commands at the same time**
- Delete, move, copy and rename wait until the marks of their photos are written. So their list has the new sidecar, as it has any other.
- A photo that is being moved, renamed or deleted takes no mark, and a notice says so.

## Decisions taken

| Decision | Why | Left aside |
|---|---|---|
| Insert is the tag's key | META-06 names it, it is free, and it types nothing into the grid's name search | Space, which plays an animation |
| Ctrl+Backspace for the rejected photos | Lightroom has the same. It asks first, and text fields keep their own use of it | no key |
| One filter by marks at a time | Its name then says exactly what shows, which matters before a deletion | several boxes to tick |
| "Unmarked" is called "Unreviewed" | the app already has "next unreviewed" | |
| A marked photo stays until the next step, as in Lightroom | nothing vanishes under the hand | at once |
| A tag belongs to a file, not to a RAW and JPEG pair | it is for copying and sorting files | |
| The filter by marks ends with the folder, unless the filter is pinned | as the name filter | |
| With a filter by marks the grid has photos only | a folder has no marks | |
| Not read yet is never a match. Next stops there and says so | it might be the next match | go on past it |
| A pair of which only one half is rejected stays whole if the person chooses the set | the other half was never rejected | take only the one file |
| Hidden stars, from a rating before the rejection, count as stars | the person gave them | |
| The marks are read again at the confirmation too, not only for the plan | the question can stay open for long | |

A format that isn't searched for a rating inside counts as having none, here as in the rest of the app. So a rejected photo of such a format goes even if a rating is hidden in it.

## Files changed, against the grant

`git diff --name-only f4a8ead5..<tip>`. Not in the grant:

- `ui/RenameFlow.qml`, 18 lines: a rename waits for the marks, which the row asks for
- `ui/CompareFlow.qml`, the lists of commands: `compare_panes_ui` fails for a command that isn't in one
- `ui/MarkChips.qml`, `ui/MarkGlyph.qml`, `ui/ShortcutCheatSheet.qml`: the tag's sign, and the rows for the new keys
- `src/app/file_grid_wiring.hpp`: gives the filter to the grid
- `tests/culling_ui_support.hpp`, two lines: a test can bring its own trash
- `tests/shortcuts_help_tests.cpp`: the numbers of rows
- `CMakeLists.txt`: one include line and the two new QML files

New: `src/app/mark_filter.hpp`, `ui/MarkFilterMenu.qml`, `ui/ShownPhotos.qml`, `cmake/MarkFilterTests.cmake` and two tests.

**Added to a shared header**, `include/glancelot/directory_entry_model.hpp`: `setPhotoPass(std::shared_ptr<const QSet<QString>>)` and `Q_INVOKABLE QStringList photoPaths() const`. Nothing was changed or removed.

## Tests

**Queued on Linux, on the code tip, expected green** (`ctest` names): `mark_filter`, `mark_filter_ui`, `culling_controller`, `culling_ui`, `culling_large_ui`, `culling_pairs_ui`, `compare_panes_ui`, `shortcuts_help`, `command_list_ui`, `command_handlers_ui`, `command_routing`, `grid_header_ui`, `menu_target_ui`, `folder_panel_ui`, `folder_grid`, `directory_model`, `filter`, `grid_search`, `asset_group_ui`, `shown_file_identity_ui`, `stack_confirm_ui`, `dialog_frame_ui`, `contrast_ui`, `b1_followup_ui`, `b1_followup_targets_ui`, `translation_coverage_ui`, `literal_text_ui`, `open_filter_ui`, `rating_badge_ui`, `meta_roles_ui`, `input_ui`, `input_layout_ui`, `step_without_listing`, `window_slots`, `viewer_acceptance`, `recovery_ux`, `recovery_moves`, `long_paths_ui`.

These are the programs whose behaviour the change can reach. `viewer_controller.cpp` is compiled into many more, which the full gate builds.

**Fail-before:** one fault run, tag `faults`, takes the code back piece by piece. These must be red:

| Program | Red |
|---|---|
| `mark_filter` | `eachFilterShowsItsPhotos(rejected)`, `nothingCountsAsUnmarkedBeforeItIsRead`, `aTagIsInNoFile`, `aTagGoesWithItsPhoto`, `aMarkedPhotoStaysUntilThePersonGoesOn` (both rows), `aRefreshKeepsWhatShows`, `theFilterEndsWithTheFolderUnlessItIsPinned`, `theGridFollowsInPlace`, `onlyCertainRejectionsAreTaken`, `aFileCommandWaitsForTheMark`, `aPhotoOnItsWayTakesNoMark`, `aHalfThatIsNotChosenKeepsItsPair` |
| `mark_filter_ui` | `aTagWritesNoFile`, `theGridShowsWhatTheFilterSays`, `nextGoesOnFromThePhotoThatWasMarked`, `theFilterIsInReach` (both rows), `rejectedPhotosGoThroughTheConfirmation`, `aPairIsNotTakenForOneHalf`, `theWordsSayWhatIsTaken`, `aMarkThatWaitsIsInTheList` (three rows) |

`oneKeyAfterTheOtherInTheGrid` may be red or green there: the fault in the rule for a marked photo may not reach it. If it's green, it has no fail-before evidence yet.

Failure and cancellation: a contradiction, an unreadable sidecar, a mark taken back while the question is open, a write that doesn't get on, a selection, no filter, a set of which one half isn't rejected. No test cancels a command while it waits for a mark; the dialog's Cancel then drops the answer.

## Unverified

- Everything above, until the runs are in. No build has seen this code.
- 20,000 photos: a test bounds the model's work for the filter at 2 s and logs the time. The time until a folder of that size has been read, and until a deletion of thousands has read its marks again, isn't measured.
- Windows, a real Recycle Bin, and the keys on a real keyboard (`docs/runbooks/keyboards.md`, check 6).

## Likely conflicts

`ui/PhotoGrid.qml` and `src/app/viewer_controller.cpp` with PR 185; `ui/DeleteFlow.qml` and `src/app/directory_entry_model.cpp` with PR 166; `ui/TransferFlow.qml` with PR 170; `ui/Main.qml` with PR 163. `translations/glancelot_en_XA.ts` with most: regenerate it.

## Open questions for the lead

None that holds anything up.

UI skills: `application-interface-design`, `layout-spacing`, `responsive-layout` and `iconography-ui` were read.
