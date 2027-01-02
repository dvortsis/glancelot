# GRID-LOOK review: grid header, folder panel, menu and accent colours

**Verdict: APPROVED, on condition that the rows under "What must be green" are.** Nothing blocks from reading. Until those rows have run, this verdict doesn't count. It holds only together with `118d903d`: `c013e72e` alone doesn't link `grid_header_ui_tests`, so pull request 184 can't land by itself.

**State of the build.** `09424bdf` (`lead/integrate-25`) compiled and linked on Linux except for `grid_header_ui_tests`, and `118d903d` is meant to fix that. No test of this bundle has run on Linux, and nothing of it was built or run on Windows.

- Pull request 184, branch `claude/grid-look`
- Reviewed: `git diff b00fbeb8b96931e3ff33b4dda50512256800ddf2 c013e72ec146af53119605a0a5874cfdd886927f`, without `bfbc8038`, which came in from `lead/integrate-24`
- Also reviewed on `lead/integrate-25`: `118d903d`, `f947503e`, and the conflicts solved in `11570b9f`. The files of this bundle were read at `61e07226` too, as joined with the others
- Reviewer: fresh context, no part in the packets. The method is reading the source, except where a small script is named

| Packet | Verdict |
|---|---|
| GRID-HEADER-STATES | APPROVED on condition; notes 1 to 4, 6 and 10 |
| FOLDER-PANEL-OVERLAY | APPROVED on condition; note 5 |
| MENU-TARGET | APPROVED on condition; notes 7, 8 and 9 |
| ACCENT-TEXT-CONTRAST | APPROVED on condition |

## What must be green

On the joined head, without the faults:

`grid_header_ui`, `folder_panel_ui`, `menu_target_ui`, `contrast_ui`, `themes`, `command_routing`, `command_handlers_ui`, `command_list_ui`, `folder_grid`, `grid_density`, `input_ui`, `input_layout_ui`, `perf_enum_ui`, `meta_roles_ui` (the header at 540 to 1200 px, with text at 100 and 200 %), `hidden_items_ui`, `high_contrast_ui`, `b1_followup_ui`, `b1_followup_targets_ui`, `b1_followup_opened_ui` and its four split tests, `compare_panes_ui`, `shown_file_identity_ui`, `export_ui`, `export_question_ui`, `dialog_frame_ui`, `culling_ui`, `culling_large_ui`, `culling_pairs_ui`, `rating_badge_ui`, `recovery_ux`, `recovery_moves`, `layout_presets_ui`, `monitor_customization_ui`, `translation_coverage_ui`, `literal_text_ui`, `failed_open_ui`, `tab_file_name_ui`, `stack_confirm_ui`, `open_filter_ui`, `metadata_inspector`, `metadata_inspector_ui`, `info_pane_ui`, `restart_report_ui`, `operation_journal_ui`, `kept_files_clear_ui`, `lasting_notice_ui`, `pathbar_ui`, `fs_watch_ui`, `about_page_ui`, `animation_visibility_ui`, `asset_group_ui`, `backdrop_keep_ui`, `capability`, `capability_ui`, `diagnostics_folder_ui`, `file_opening_ui`. That is the handoff's list. On the joined head also `mark_filter_ui` and `restore_ui`, which use the same header.

On Windows, in the full gate: the same, and `long_paths_ui`.

**The fault run has to be queued again.** On `73a0f4db` it can't link `grid_header_ui_tests`, for the reason that `118d903d` fixes. Run it on `c013e72e` with the change of `118d903d` added: the files in `ui/` are the same there, so the patch applies. It doesn't apply to the joined head, where C2B changed the line of `stateName` in `ui/PhotoGrid.qml`. These must be red:

| Program | Red |
|---|---|
| `grid_header_ui` | `aFilterThatHidesEverythingSaysSo`, `noControlMoves`, `theHeaderFitsItsPane`, `theFilterStartsWhereTheHeaderDoes(right to left)`, `invertHasAnIcon`, `everyIconIsDefined`, `anUndefinedIconIsReported` |
| `folder_panel_ui` | `besideAGridItHasItsOwnSpace` (the rows that aren't pinned), `elsewhereItFloats(a photo)` |
| `menu_target_ui` | `theRowsSayWhatTheyTake`, `theSelectionChangesUnderTheMenu`, `thePhotoLeavesUnderTheMenu`, `oneOfSeveralLeavesUnderTheMenu`, `anotherPhotoTakesTheNameUnderTheMenu`, `aCommandTakesWhatItsPaneShows` (the preview, the tree), `aDoubleClickWorksBesideARestingFinger` |
| `contrast_ui` | `theRingOfAChosenTabIsSeenOnBothSides`, `theRingsAndTheDotAreSeenInEveryPalette` |
| `themes` | `theAccentColoursNoTextAndNoIcon` |

I followed each fault to its test by reading, and each one reaches it. The two rows of `elsewhereItFloats` for a small window stay green with the faults: below 720 px the panel floats either way. They hold what `main` already does.

## Blocking

None.

## Not blocking

1. **Some words in the header give way earlier than before.** That is the price for a header that fits and holds still, and I think it's right, but the lead should know it. Worked out from the widths of the app's font, at 100 % text:

   | | Before | This bundle | Joined with C2B |
   |---|---|---|---|
   | Type chips with words, from a pane of | 600 px | about 725 px | about 760 px |
   | Type chips as icons, from | never, they were hidden | about 495 px | the same |
   | Trash button with its name, from | 760 px | about 880 px | about 915 px |
   | "Read-only drive", from | always | about 495 px | the same |

   So in the Both view at 1280 px the chips are icons now. The tip and the spoken name say what they are. For "Read-only drive" it is a small loss: below that width (about 620 px with text at 200 %) the trash button is only greyed out, and a disabled button shows no tip. A screen reader still gets the reason.
2. **The filter button can do nothing while it looks switched on** (`ui/PhotoGrid.qml:810` and `:817`, at `61e07226` `:838` and `:845`). A click closes the filter's line if it is visible and no name is typed. But the line also shows for a type when the chips have no room, and since C2B for a filter by marks. Then it stays, and the click only gives the focus to the tiles. Scenario on the joined head: choose "Picked" under Marks, then click the magnifier to narrow by name: nothing happens. Ctrl+F and a click into the field work. Ask for what this button opens: close only if the pattern is empty and `panel.filterExpanded || filterInput.activeFocus`, otherwise open. One line and one test row, best before the release.
3. **A filter that came along into an empty folder.** A pinned name and a chosen type stay on when the folder changes. In a folder that really is empty, `stateName` is then "nomatch" (`ui/PhotoGrid.qml:107-109`), and the preview says "The filter hides everything in this folder.", which isn't true. "Clear filter" leads to the right message, so nobody is stuck. Before, the mistake was the other way round and much more frequent. A full fix needs the model to say whether the folder has anything without the filter. Until then the preview could say "Nothing here matches the filter.", which is always true.
4. **Little height for the message without a match.** At 540x360 with text at 200 % the filter's line takes 36 px more. By my estimate about 190 px are left for an icon, one to three lines of title, two lines of text and the button, which need about 210 to 280 px. So the message can reach over the filter's line and the status bar. The message for an empty folder already has this on `main`. The ✕ in the filter's line and Esc still clear the filter. Picture 4 shows how bad it is. Leaving out the icon and the second text in a compact pane would be enough.
5. **The folder panel together with the information pane, from 720 to about 880 px.** The two take 600 px at their usual widths.
   - In the Both view less than 280 px are left then, and neither split fits. So opening a folder panel that isn't pinned now leaves only one of the two panes, and a notice says so. Before, the panel floated and the split became vertical. The handoff mentions only the vertical split.
   - In the grid at 720 px, 120 px are left. That much was visible beside the floating panel too, but the header's buttons on the far side were within it. Now the header needs about 230 px with a selection and is cut.

   The row asks for the space from 720 px, and a pinned panel does the same on `main`, so this is no fault of the packet. Better would be to let it float when the grid would get less than its 280 px. Picture 7.
6. **`noControlMoves` doesn't notice a control that disappears.** It skips what isn't visible (`tests/grid_header_ui_tests.cpp`, `look`). Chips that vanish with a selection would pass. Let it also require that Up, the chips and the filter button keep their visibility within a row. It and `theHeaderFitsItsPane` run from left to right only.
7. **The chosen row of a menu is hard to see with the keyboard.** It differs only by the hover colour (`ui/CommandMenuItem.qml:93`), which as it is drawn has between 1.23:1 and 1.50:1 on the surface in the 80 palettes, and at most 1.7:1 in high contrast. This is the same on `main`, and the file isn't part of this bundle. It matters more now that the grid's menu has more rows. C2B's menu copies it. Suggested: a row of its own in the queue, for a bar or ring in the primary or the focus colour.
8. **Favourites of the folder panel.** `namingPane()` asks `treePanel.cursorIsRoot()`, which looks at the tree's current row even when the keys are in the favourites or the address. So there Copy path takes the photo of the preview, unless the tree's row happens to be a drive: then it says "Select a file first." No wrong file is taken. Ask for the drive only while the list has the focus.
9. **Opening the menu now asks for the record of the shown files.** For a listing that is complete that is a shared pointer. While a folder is still arriving, `seenFiles()` builds the record of all rows so far on the UI thread (`src/app/directory_entry_model.cpp`). Unmeasured with 100,000 photos; it happens once for each menu, never while scrolling. The menu also keeps its copy until it is opened again, which could end in `onClosed` once the command has run.
10. **The filter's field has no name for a screen reader** and no hint such as "Filter by name" when it is empty. The same on `main`, but the field now stands alone in a line of its own.
11. **The pinned filter** still differs by the selection colour alone. The row CONTRAST-AFTER-E6 waits for this bundle to settle it, and can now.

**The handoff's open question,** nothing selected in the grid of the Both view: I would keep what was built. Copy path, Copy file, Show in folder and export change no file, and the photo beside the grid is the only one on screen that they can mean.

## What I checked

| Question | Result |
|---|---|
| Is anything harder to find? | The words on the type chips and the trash button, and the reason on a read-only drive, in middle and narrow panes (note 1). Easier: the chips show in narrow panes where they were hidden, no control jumps, and the message without a match names the filter and clears it |
| The header's width | Worked out for the Both view at 1000 px: a pane of 500 px leaves the name about 128 px. At 540 px with text at 200 % every button and the three chips fit. Room comes from the texts' own widths, so longer languages drop words earlier and nothing is cut |
| Words | One voice, each message says what to do. "The filter hides everything in this folder." stands beside the message in the grid and agrees with it, but for note 3 |
| Fixed colours | None added. All sizes and colours are the theme's |
| Contrast | The new texts use the text colour, at least 12.99:1 on the surface in the catalog's 80 palettes, and the pin the muted one, at least 6.42:1. In high contrast they follow its own tokens |
| Focus ring | The chosen tab in "Displays and workspaces" now has the gap that a filled button has |
| Right to left | The header is a mirrored row, and the filter's line is anchored to the same side |
| The menu by key | Shift+F10 and the menu key pass the cursor's row (`contextAtCursor`), or none if nothing is chosen yet, and go the same way as a right click |
| Right click on a tile that isn't selected | Selects it first. On a selected one the selection stays. On empty space nothing acts on the selection |
| Focus after a menu | Closing gives the keys back to the pane; a dialog that a command opened keeps them |
| The menu's target | `run` puts back `menuChoice` in `finally`, and the commands read it at once, before they return. So no later command can see an old choice. A deletion passes the record from when the menu was opened, and another file with the name is refused by the check that SHOWN-FILE-IDENTITY brought |
| Names with `%1` | Filled in one pass, and there is a test row for it |
| Work for each tile | Next to nothing: each `UiIcon`, a few for each tile, has one more binding and one handler. No effects, layers or images, so no graphics memory |
| Folder panel | Beside a grid it takes its space from 720 px. Over a photo and below that it floats as before. With the information pane, see note 5 |
| What was removed | `treeInset`, `canvasCover` and `menuName` are used nowhere at `61e07226`, in `ui/`, `src/` or `tests/` |
| Icons | A script with the test's patterns over `ui/`, at `c013e72e` and `61e07226`: 37 icons, 165 and 172 uses, none undefined. `play`, `pause` and `map-pin` were used on the base without existing, so the pause button of a file transfer was empty. It has its picture now, which the handoff doesn't mention |
| Translations at `61e07226` | Well-formed, no context and no text twice |
| Tests | No fixed sleeps, and every wait has 20 s. `menu_target_ui` holds the clipboard lock |

**The commits on `lead/integrate-25`:**

- `118d903d`: the three patterns are the same as ordinary strings. Each backslash and quotation mark is escaped once. Whether moc then finds the class shows when it links.
- `f947503e`: right. `mark_filter_ui` uses the clipboard.
- `11570b9f`: each conflict keeps both sides. Git's own merge, made again and compared, differs only in the four files that the message names. In `ui/CompareFlow.qml` both new commands stand in the list, and both are registered.

## Pictures to look at before the merge

There are none of this bundle, and its tests save none. They can be made on the Linux machine from `grid_header_ui_tests`, `menu_target_ui_tests` and `contrast_ui_tests` with a temporary patch of the kind that made C2A's pictures: a `shot()` that writes the window's picture to the log, called after the steps below, with `theme.setMode`, `viewer.setHighContrast`, `viewer.setTextScale` and `window.resize`. In a run with a tag, never committed.

| | Screen | Size | Theme | Text |
|---|---|---|---|---|
| 1 | Grid, 2 of 40 selected, "Photos" chosen, filter open | 1180x780 | light | 100 % |
| 2 | Grid, filter "zzz", no match | 1180x780 | dark | 100 % |
| 3 | Both view, 12 selected, filter "zzz" | 1000x800 | light | 100 % |
| 4 | Grid, a filter of 60 characters, no match | 540x360 | light | 200 % |
| 5 | Grid, 2 selected, filter open | 540x360 | high contrast, dark | 200 % |
| 6 | Grid from right to left, 2 selected, filter open | 1180x780 | dark | 100 % |
| 7 | Both view, folder panel (not pinned) and information pane open, 2 selected | 800x800 | light | 100 % |
| 8 | Menu on one of 4 selected, long file name, third row chosen by key | 1180x780 | light | 100 % |
| 9 | The same menu | 540x360 | dark | 200 % |
| 10 | "Displays and workspaces", focus on the chosen page | 1180x780 | Slate Ice, light | 100 % |

For 1 to 7: `grid_header_ui_tests`, after `laidOut()`. For 8 and 9: `menu_target_ui_tests`, after `menuOn()` and three presses of Down. For 10: `contrast_ui_tests`, at its `grabWindow()` in `theRingOfAChosenTabIsSeenOnBothSides`.

## Unverified

- Every test, and any picture: balance, hierarchy and the look of the two new icons are judged from the source only.
- Windows, a screen reader, a touch screen, a second display.
- Time with 100,000 photos.
