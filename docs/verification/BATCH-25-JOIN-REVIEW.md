# Review of the joining work of batch 25

**No run shows yet that this head compiles.** The logs for `070c72c8` were still empty when this was written. The last finished run of all tests is on the earlier head `118d903d`: it compiled, and 143 of 154 test programs were green. This review was done by reading only.

- **Verdict: APPROVED, on condition of the rows under "What the lead checks".** Nothing blocking was found.
- **Reviewed:** `lead/integrate-25` at `070c72c807096fe3ffb755d35f324178ce032317`.
- **Scope:** what was written or decided while the packets were joined. The packets have reviews of their own. In detail:
  - the commits made directly on the batch, from `lead/integrate-24` at `a702d31e` on
  - each merge on that line, and those of `lead/build-once`, with `git show --remerge-diff`
  - the small corrections `41504d5e`, `08e2df79` and `a702d31e` of batch 24, and `699a1211..d0cf374b` of F6
- **Reviewer:** a fresh session that wrote none of it.

## Findings

None of these blocks. The first should have a fix soon, because people can run into it.

### 1. Important: with large text, the filter's line has no room for its field in a narrow Both view

`ui/PhotoGrid.qml:852` and `:868-902`. The line is as wide as the pane allows, at most 360 px. Since C2B the name of the filter by marks stands in it at its full width, and the field for a name gets what is left, without a minimum.

At 540x360 the Both view stays side by side and the grid gets its minimum of 280 px (`ui/Main.qml`, `mins`). The line is then 256 px wide. Worked out from the widths of the font, the field gets about:

| Text | "3 stars or more" | "Unreviewed" |
|---|---|---|
| 100 % | 50 px | 68 px |
| 125 % | 28 px | 51 px |
| 150 % | none | 29 px |
| 200 % | none, 47 px are missing | none |

With the sign for photos whose marks are unclear it is 26 px less. Two things follow:

- From 150 % on, with a filter by stars, the button that leads into the filter puts the cursor into a field that nobody can see. That is how C2B and the new button work together.
- At 200 % the row is wider than the line. With "3 stars or more" the button that clears the filter lies outside the pane.

It doesn't block: Escape still clears the filter, the marks menu still opens and has "All photos and files", and the grid alone has the full 360 px, where at least about 30 px are left.

No test sees it. `theFilterIsInReach` (`tests/mark_filter_ui_tests.cpp:208-210`) says that the longest names have to fit, but it takes "Rejected", at 100 %, in the grid alone. There it always fits.

Possible fix: a minimum width for the field, and a name that gets shorter with "…". The label of a `UiButton` only does that when its `alignment` isn't centred. And a test in the Both view at 540x360 and 200 %, with "3 stars or more", that `gridFilterClearButton` lies inside the line and `gridFilterInput` keeps its minimum. Where the name lies doesn't tell: it is inside the line even now.

### 2. Minor: the command list no longer says why a drive can't be moved

`ui/FolderTree.qml:96-98`, from `25a038e7`. While the command list is open, the folder list doesn't have the keyboard, so `cursorIsRoot()` is now false. With the tree's cursor on a drive, "move to the Recycle Bin" looks as if it could run, without "Drives can't be moved…" in its row. Chosen, it still does nothing: the tree gets the keyboard back first, and the reason shows then. A drive can't become a target, because `currentSelectedFolder()` takes nothing at depth 0. The tree's own menu still shows the reason.

### 3. Minor: two test programs use `QTest::failOnWarning` directly

`tests/mark_filter_ui_tests.cpp:97` and `tests/restore_ui_tests.cpp:77`. Batch 24 moved all others to `failOnMainThreadWarning()`. Both are protected in a normal run, because the window that they open installs that handler once. With `-repeat` they aren't from the second round on.

### 4. Minor: the new button isn't among the controls that must not move

`tests/grid_header_ui_tests.cpp:26`. `kControls` has no `gridMarkFilterButton`, so `noControlMoves` and `theHeaderFitsItsPane` don't look at it. By reading, its place depends on neither the selection nor the filter.

## What was checked and is right

**The merges.** Five had conflicts: `80b3adaa`, `11570b9f`, `37e7a1bc`, `a4897034` and `c94445fc`. No line of either side is lost or doubled. Both commands that run at any time are in the comparison's list. `app/main.cpp` keeps the decoder in waiting and the word about reset settings. The catalog `glancelot_en_XA.ts` has no entry twice and none unfinished, and every text of `ui/*.qml` that is marked for translation is in it.

**The tiles stay with their rows (`07b25491`).**

| Case | What happens |
|---|---|
| Hidden and shown in one go | both stay, and the folder isn't listed again |
| Hidden for longer | the tiles go first, then the rows, in the same step. On return it lists anew |
| At the start | a grid that shows wakes at once, one that is hidden wakes when it shows |
| In a window of its own | the grid counts as visible, so nothing changes |
| Another folder meanwhile | the rows are let go and the new folder is listed when the grid wakes |

`virtualizedAndHidden` in `folder_grid` waits for the tiles to go, so it agrees with the later moment. `theGridKeepsItsRows` was red on `118d903d` at the check for the same tile, and it hasn't changed since. So that check can fail.

**The filter's button and the words.** A filter that isn't a name keeps the line open, the button leads into the field, and without one a second click closes the line and gives the keyboard to the tiles. The notice to restore tabs stays below the header, the filter's line and what the preview says. An empty folder is no longer said to be filtered.

**Favourites and export (`25a038e7`).** Export, Copy path and Show in folder go on to the next pane while the keyboard is in the favourites or the address. The commit has no test of its own, but the export rows of `dialog_frame_ui` were red without it.

**Settings and packages.** This batch adds no key to `settings.json`, and the fixture has every key of the list. `decoder-ahead.lock` lies beside the settings. The installer's check expects nothing there but the settings file, and that holds: the step for file types ends before the lock is named. A damaged program file is now named, for both damaged files in the test.

**The small corrections.** Those of batch 24 change only what tests wait for, and wait for the right thing. In F6, `{"none","pan"}` and the test that is left out without Git are right, and its handoff agrees. No commit in scope adds a fixed sleep or a deadline under 10 s.

## What the lead checks

**On `070c72c8`, all tests on Linux.** It compiles and everything is green. These rows carry the verdict:

| Program | Rows |
|---|---|
| `grid_keeps_list_ui` | `theGridKeepsItsRows` |
| `folder_grid` | `virtualizedAndHidden` |
| `grid_header_ui` | `aFilterThatHidesEverythingSaysSo` (4), `theFilterButtonLeadsIntoTheField` (3), `theFilterFieldHasAName`, `anEmptyFolderIsNotSaidToBeFiltered`, `noControlMoves`, `theHeaderFitsItsPane` |
| `restore_ui` | `itLiesOverNothing` (16), `itStaysOffTheHeaderAndTheFilter` (2), `itStaysOffWhatThePreviewSaysOfTheFilter`, `itWaitsUntilThereIsRoom`. It ran out of time on `118d903d`, so the rows after `itLiesOverNothing` didn't run there |
| `mark_filter_ui` | all |
| `culling_ui` | `theBarFits` (4), `theWindowIsSavedBeforeTheMarks` |
| `dialog_frame_ui` | the rows about export |
| `menu_target_ui` | all |
| `shortcuts_help`, `compare_follow`, `compare_panes`, `persisted_format`, `perf_enum_ui`, `docker_build_args` | all. They were red on `118d903d` |
| `packaging_checks` | `test_a_damaged_file_is_named` |

**With the faults, on `e9f1f54e`.** These runs only show that the checks can fail. They say nothing about `070c72c8`. Red must be exactly:

- With the batch's own fixes taken back:
  - `packaging_checks`: `test_a_damaged_file_is_named`
  - `grid_header_ui`: `theFilterButtonLeadsIntoTheField` in the rows "a filter by marks" and "a type, where the chips have no room", `theFilterFieldHasAName` and `anEmptyFolderIsNotSaidToBeFiltered`. The row "no filter" stays green
  - `restore_ui`: `itStaysOffWhatThePreviewSaysOfTheFilter`
- With the notice's distance taken back, in `restore_ui`: `itStaysOffTheHeaderAndTheFilter` in the row "there is none", and `itStaysOffWhatThePreviewSaysOfTheFilter`

**On Windows, before the full gate.** A targeted build of the joined head with `grid_keeps_list_ui`, `grid_header_ui`, `restore_ui`, `mark_filter_ui`, `dialog_frame_ui` and `packaging_checks`.

**Pictures.** Someone looks at them, above all those at 540x360 with text at 200 %. One of the Both view with the filter "3 stars or more" would show finding 1.

## Unverified

- That `070c72c8` compiles, on Linux and on Windows.
- Everything about how it looks. No picture was seen. The widths in finding 1 are worked out from the font, not measured on a screen.
- How the keyboard and a screen reader behave in the running program.
- The installer on Windows.
