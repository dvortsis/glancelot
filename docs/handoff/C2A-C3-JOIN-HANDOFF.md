# C2A-C3-JOIN handoff

- Branch `lead/integrate-24`, draft PR #182, on `lead/integrate-23` at `fa266d4ae24ca005d54405d4ccb0834b80e02284`. It has the merges of `claude/c3` (`2a9a9d82`) and `claude/c3-view` (`0a0ca5b5`), then the join: `c2aeaa69`, `b0ca3052`, `6ebd6f6b`, `6860f4c9` and `fb2c4ec5`, and after the review `f56fe504` and `da722727`. **Code tip: `da722727fad6d2fe52ddcd09572f6b2e24e5708f`**; what comes after it is documents only.
- Files: `git diff --name-only 0a0ca5b5..da722727`. The lead's grant for this batch covers all files of the joined packets. Outside C2A and C3 these were needed for the join: `src/app/fs_monitor.hpp`, `src/app/fs_revision.hpp` (the looks as they were), `src/app/capability_service.cpp` and `ui/MetadataHud.qml` (they spoke of the wrong photo). No file in `include/glancelot` has changed.
- **No test of the joined head has run yet.** See "Runs".
- The review of `45ff7e49` (`docs/verification/C2A-C3-JOIN-REVIEW.md` on `claude/review-batch-24`) asked for changes. See "Answers to the review". The fix is `git diff 45ff7e49..da722727`.
- The ui-design-skills were read before the view was changed: application-interface-design, layout, geometry, iconography, typography, responsive layout.

## What a person sees

- While photos are compared, 1 to 5, 0, P, X, U and the colour keys mark the selected photo and no other. With "go on after a mark" switched on, the comparison stays as it is.
- Each pane shows its photo's stars, pick and label beside the name, selected or not, and also when the photo is from another folder. A screen reader hears them with the name of the photo. The bar above the photos says for a moment what a key did.
- In a narrow pane the zoom and "Scaled" go before the marks do. The marks go when they would leave the name less than 32 pixels (times the text size) beside the remove button. Then the name and the button stay, and a screen reader still hears the marks.
- A RAW file's pane says "RAW preview", because it shows the preview inside the file.
- Delete, rename, cut, copy and export refuse another file that has got the name of the photo since the pane read it, as they do for a photo that is open alone.
- The messages about the open photo stay away while others are compared, and come back afterwards.
- The newest wish counts, as everywhere else:
  - A folder that was asked for **before** the comparison began no longer arrives. The comparison stays, and no pane changes. The same goes for a step (Next, Next folder), whether it runs or still waits, and for a folder from another instance. For that one the window says that it wasn't opened.
  - A folder that is asked for **during** the comparison ends it when it arrives. Until then no pane changes, the window says what it waits for, and Esc cancels the folder first. If it can't be reached, a notice says so and the comparison stays.
  - While a tab is on its way, a comparison can't begin. A notice says so. A Next that waits for the tab still counts.
- The information panel in its own window still shows the photo that was open before. It now says so and names it. Following the selected photo is COMPARE-INFO-WINDOW (1.1).

## How it works

- `CullingController::Viewer` has one more hook, `together`: the photos on screen while photos are compared. Their sidecars and the ratings inside them are read when they come on screen, and again each time for photos in a folder that nobody watches. They are kept when the folder behind them changes. `shown` is the selected pane's photo.
- `CompareController::seen()` tells which file each pane was read from. `ViewerController::seenFiles()` asks it first.
- `compare_follow` gets the folder's looks as they were (`fs_watch::asItWas()`), not as the viewer was told of them, and uses the rules in `fs_watch::follow`. Its own copies are gone. `Snapshot::numbersLast` answers for the worker whether a drive's file numbers last.

## Answers to the review

1. **Older wishes that still ended a comparison** (blocking): right, and fixed in `staysHere()`. It now always counts as the newest move, stops a step that runs and drops those that wait. One thing differs from the proposal. The newest move doesn't always hold the number of the job that runs: after Next folder and then Next, the newest move is the second press, which has no job yet. So the viewer keeps the number of the last step that began to run (`stepJob`). A comparison that is refused changes nothing.
2. **Narrow panes:** fixed. The limit comes from the real widths of the marks and the button.
3. **The end of the program:** `~Private` takes the marks off the comparison before it ends it. This has no test, as nothing that a test can see depends on it.

Points 4 and 5 need nothing now.

## Decisions taken

1. **Comparing overtakes an older folder or step; a newer folder ends the comparison** (the lead's decision, as in E4). `staysHere()` in `viewer_controller.cpp` is called when a comparison begins. It also works in the grid with no photo open, where `goOnFromHere()` does nothing. A tab on its way isn't overtaken, as Next doesn't overtake it either: nothing of that tab is on screen yet. Only beginning a comparison counts as such a wish. Another photo in a pane (Page Down) doesn't overtake a folder that was asked for meanwhile.
2. A RAW preview is named. Before, only a scaled picture was, and a preview can have all the pixels of its own and still be less than the photo.
3. The information panel names its photo instead of following the comparison. Following needs the details of a photo that isn't open, which is a row of its own.
4. "Colours of this photo" goes from the page of what is supported while photos are compared. It would be one of several, or none of them.
5. On a drive that makes up its file numbers, a photo that was both edited and renamed between two looks counts as gone. Before, the comparison followed it by its number alone. It is the rule that the viewer has for the open photo.
6. The monitor's worker asks at each look whether the folder's numbers last. It is one question to the system for the whole folder, on the worker. Before, it was asked only when numbers had changed.
7. In a tab whose folder can't be reached, a comparison takes a number but leaves the tab as it is, so its Retry stays.

## Tests

| Test | What it checks | Fault that it must find (`b24_fault_*`) |
|---|---|---|
| `culling_ui`: `aKeyInAComparisonMarksTheSelectedPhoto` | The keys mark the selected photo only, also with going on after a mark | `shown`, `follow`, `advance` |
| `culling_ui`: `everyPaneShowsItsMarks` | Marks from a sidecar and from inside a photo, from another folder | `others` |
| `culling_ui`: `theMarksFitThePanes` | Two sizes and five narrow widths (200 to 120 pixels), text at 100 and 200 %, left to right and right to left | `room`, `narrow` |
| `culling_controller`: `photosSideBySideHaveTheirMarks` | Read when they come on screen, read again when they come back, kept when the folder changes | `again`, `left` |
| `culling_controller`: `comparingEndsTheSearch` | A search for the next unreviewed photo finds nothing more | `search` |
| `compare_panes_ui`: `fileCommandsKnowWhichFileIsShown`, `fileCommandsLeaveAnotherFileAlone` | The record of each pane; delete, rename, paste after a cut, and export with another file under the name | `seen`, `another` |
| `compare_panes`: `theNumbersAsTheyWereTellOfAnExchange` | Two photos change places on a drive that makes up its numbers | `told` |
| `compare_follow`: two rows "renamed and saved" | Such a number proves nothing once the contents differ | `proof` |
| `shown_file_identity`: `theLookAsItWasComesAlong` | The monitor hands over both looks | `really` |
| `capability_ui`: `comparedPhotosSayWhatTheyShow` | "RAW preview", and no "colours of this photo" | `raw`, `colour` |
| `compare_panes_ui`: `keysInTheInfoPanelsWindowMeanTheComparison` | The panel names its photo | `about` |
| `recovery_ux`: `aFolderAndAComparison` | A folder asked for before the comparison; one asked for meanwhile that arrives, fails, or is cancelled | `older` (before), `reach` (fails) |
| `recovery_ux`: `aStepAndAComparison` | A step before the comparison that waits for the list, runs, or waits behind one that runs | `waits`, `runs`, `behind` |
| `file_opening_ui`: `aFolderHandedBeforeAComparisonDoesNotEndIt` | A folder from another instance, before anyone knows that it is one; the window says that it wasn't opened | `handed` |
| `recovery_ux`: `aTabOnItsWayIsNotHeldUpByAComparison` | No comparison while a tab is on its way; the tab arrives, and so does a Next that waits for it | `tab`, `dropped` |
| `recovery_ux`: `nothingIsSaidOfTheOpenPhotoBesideOthers` | The open photo's messages stay away and come back | `failed`, `changed` |

These check what already worked when the packets were joined, so they have no fault: `hiddenFilesComeAndGoBehindIt` (the switch for hidden files), `aHeldKeyShowsActualSize` (Z in a pane), `aHandedPhotoEndsAComparison` (a photo from the file manager), and `aFolderAndAComparison` for a folder that is asked for meanwhile and arrives or is cancelled.

`theMarksMeanTheSelectedPhoto` takes the place of `starsWaitUntilTheyMeanTheSelectedPhoto`, which guarded the time before the join.

## Runs

Both are in line at the last commit of this branch. Nobody has read them yet.

**Joined Linux run** (`b24-<sha8>.log`). All of these must be green. `folder_grid` and `fs_watch_budget` are budget tests, so one rerun is allowed.

`animation_visibility_ui`, `asset_group_ui`, `b1_followup_opened_grid_1_ui`, `b1_followup_opened_grid_2_ui`, `b1_followup_opened_preview_1_ui`, `b1_followup_opened_preview_2_ui`, `b1_followup_opened_ui`, `b1_followup_targets_ui`, `cache`, `capability`, `capability_ui`, `command_handlers_ui`, `command_list_ui`, `command_routing`, `compare_follow`, `compare_panes`, `compare_panes_ui`, `contract_headers`, `culling_controller`, `culling_large_ui`, `culling_pairs_ui`, `culling_ui`, `decode_client`, `decode_tier`, `diagnostics`, `dialog_frame_ui`, `export_ui`, `failed_open_ui`, `file_opening_ui`, `file_safety_02`, `file_safety_02b`, `folder_grid`, `folder_tree`, `fs_watch`, `fs_watch_budget`, `fs_watch_ui`, `hidden_items_ui`, `high_contrast_ui`, `info_pane_ui`, `input_layout_ui`, `input_ui`, `lasting_notice_ui`, `late_baseline`, `literal_text_ui`, `meta_roles`, `meta_roles_ui`, `metadata_inspector_ui`, `pane_layout`, `perf_enum`, `perf_enum_ui`, `photo_canvas`, `rating_badge_ui`, `recovery_controller`, `recovery_moves`, `recovery_ux`, `reference_pin`, `resource_ledger`, `shortcuts_help`, `shown_file_identity`, `shown_file_identity_ui`, `single_instance`, `stack_confirm_ui`, `step_without_listing`, `tabs_recovery`, `translation_coverage_ui`, `window_slots`

**Fault run** (`b24-<sha8>-faults.log`). It puts one fault at a time into the code.

- Red: all 27 `b24_fault_*`: `shown`, `follow`, `others`, `advance`, `room`, `search`, `again`, `left`, `told`, `proof`, `seen`, `another`, `about`, `really`, `raw`, `colour`, `reach`, `older`, `tab`, `failed`, `changed`, `waits`, `runs`, `behind`, `handed`, `dropped`, `narrow`. Each has to fail in the function that the table above names. A green one means that its test checks nothing.
- Green: all 9 `b24_control_*`: `marks`, `side`, `numbers`, `follow`, `panes`, `look`, `raw`, `wait`, `handed`.
- `failed` is the least certain: the panel that it looks for may be out of sight for another reason while photos are compared. If it is green, the condition in `ui/Main.qml` is only a second safeguard.

The run of C3's own faults and pictures is at `ce57cba4` (`c3v-ce57cba4-faults.log`).

Windows: nothing has been compiled or run. `compare_follow` has rows that depend on the system, and `hiddenFilesComeAndGoBehindIt` uses a dot file there too.

## Unverified

- Everything above, until the runs are there.
- How the marks look in a pane on a real screen.
- The pane of a photo on a real drive that makes up its file numbers. The tests use a scripted one.

## Open questions for the lead

None. One thing to know: `press()` (Back and Forward) has the gap of answer 1 too, already without this batch. After Next folder and then Next, Back doesn't stop the folder step that runs, so that folder may show for a moment before Back arrives. Nothing is lost. `counts(stepJob)` would close it there as well. I left it as it is, because it isn't part of this fix. This is read from the code, not measured.
