# C2A handoff: rate, pick and label photos

Marks by key and pointer on the canvas and in the grid, keyboard advance, next unreviewed, and progress for the folder. C2B adds the session tag, the filters and the file actions on the filtered set; nothing here is built for them.

| | |
| --- | --- |
| Branch | `claude/c2a`, draft PR 134, stacked on `claude/c1b` (PR 131) |
| Exact base | `claude/c1b` at `fb6ebf7e3b3aa32637d22f8617987eb93c18dbb9`, merged as `1f99bb32`; it has `main` at `5bcb9bdf` in it. Before that `9c1f896e`, and `claude/rating-badge` at `f1e1e656` and `be484383`, which `main` has now too |
| To see only this part | `git diff fb6ebf7e HEAD` |
| State | Built and tested on Linux, see "Runs". Never built on Windows. Not reviewed yet |

## The merge of C1B and main

Two places were resolved by hand, both by keeping both sides:

- `src/app/command_registry.cpp`: the C2A block stays before the About command.
- `src/app/viewer_controller.cpp`, `reconcileObservation()`: `main` now notes here that the folder's order is in doubt. A change that is only about sidecars returns before that, because photos neither come nor go with it. The other order would list the folder for every mark that the watcher reports.

`app/main.cpp` has nothing of this branch. Its one line for the sidecars, `QObject::connect(viewer.sidecarService(), &glancelot::SidecarService::finished, &restartReport, [&]{restartReport.refresh();});` with the include of `sidecar_service.hpp`, comes from C1B. Whoever merges B2's branches keeps it.

## What changed

- **`src/app/culling_controller.{hpp,cpp}`** (new), as `viewer.culling` in QML: which photo a mark goes to, what shows before the write is through, keyboard advance, the search for the next unreviewed photo, and progress. No file access on the GUI thread: sidecars are read by the service's reader, ratings inside photos by the readers of A2, both on worker threads.
- **`src/app/command_registry.cpp`**: the C2A block, and actual size on Ctrl+1.
- **`src/app/viewer_controller.{hpp,cpp}`**: the member, the forwarder, the connections, and one branch in the folder watcher (see "Outside the grant").
- **`ui/CullingBar.qml`** (new): the bar on the canvas and what the keys do there. **`ui/PhotoGrid.qml`**: the keys in the grid, the pick and label on the tile, stars and marks in the details view, progress in the header. **`ui/MarkGlyph.qml`, `ui/LabelMark.qml`, `ui/MarkChips.qml`** (new): the drawn marks.
- **`ui/SavingMarks.qml`** (new): closing the window waits while marks are being written (`viewer.culling.saving`). It closes by itself when they are saved, says for how many photos in a dialog after half a second, and stays open when one couldn't be saved, with the notice about it.
- Settings, Browsing: "Next photo after a mark". The shortcut sheet has a category "Rating & Sorting".
- Runbooks and `docs/F040-PLAN.md` name Ctrl+1. The pseudo-locale has the new strings; they were added by hand and run through `pseudolocalize.py`, because `lupdate` isn't available on the PC.

## For the lead: root `CMakeLists.txt`

In `qt_add_qml_module(glancelot …)`, the last line becomes:

```cmake
    ui/RestartReport.qml # B2-SLIM-B
    ui/CullingBar.qml ui/MarkGlyph.qml ui/MarkChips.qml ui/LabelMark.qml ui/SavingMarks.qml) # C2A
```

After `include(cmake/AboutPageTests.cmake)`:

```cmake
  include(cmake/CullingTests.cmake) # C2A; also adds src/app/culling_controller.cpp to glancelot_platform
```

Without them **nothing on this branch builds**: `viewer_controller.cpp` needs the controller.

## Decisions taken

- **Keyboard advance is off by default.** Stars and a label are two keys for one photo, and 1 used to be actual size: a first press shouldn't also take the photo away. The bar and Settings turn it on.
- With advance on, a mark that adds something goes on; 0, U and taking a label away stay. A second key before the next picture shows corrects the mark of the photo that is still on the canvas, and doesn't skip one.
- A mark goes to the photo whose picture is on the canvas, or to one that couldn't be opened, so that a damaged photo can be rejected. While there is none, the key marks nothing and says so.
- The keys set a mark, and only labels toggle. In the bar, a click on what is set takes it away.
- In the grid, a rating key marks while the cursor is on a photo and no name is being typed. After any other first character, and on a folder or another file, digits and letters are typed as before and belong to the search until it ends (the lead's decision, and it was built that way). A name that begins with a rating key is found from a photo with Ctrl+F, the filter field; the shortcut sheet says so beside those keys.
- Several selected photos are marked together and the selection stays; advance moves the cursor only for a single photo.
- Reviewed means stars, a pick or a rejection, in the sidecar or inside the photo. Zero stars and a label alone don't count.
- Next unreviewed (N) follows the folder's order and the name filter and doesn't wrap. At the end it says how many are left before this photo.
- The headers of all photos are read for progress only once culling has begun in the folder: with the first mark or search here, or when a photo counts as reviewed from its sidecar or, for the one that is shown, from its own header. Until then the grid's header shows no progress.
- On the canvas, advance after the last photo follows "At the end of a folder", so it can go to the next folder. In the grid it stops.
- The details list shows the stars and marks too, or a key would seem to do nothing there. RATING-BADGE had left the badge out.
- A rating that is only inside the photo never overrules one that the grid has read. Marks and sidecars do.
- Beside the grid (combined view) the window's controls never hide, so there the bar comes with the pointer over the photo or a key.
- Where a tile is too small for the rating and the marks, the rating stays; the tile's accessible name still says all of them.
- With advance off, nothing on the canvas announces the keys: each button's tooltip names its key, and the shortcut sheet has its own category. No extra banner.
- A notice and the word of a key take the place of the status note above the bar, which comes back afterwards. A renderer error always stays.
- The bar's glyphs grow half as much as the text, so that 200 % still fits a window of 540 x 360.
- The list's rows are as high as their text needs, and its columns grow with the text. Both were cut at 200 %, and the badges stuck out.
- The reference window takes no marks: it has no place to show them, and the photo in the main window is another one.
- The wait at closing offers "Keep Glancelot open", with the focus on it, and "Close anyway", and says how many photos' marks aren't saved yet. It says "may be lost", because the app still writes for up to five seconds after the window has gone.
- Every way out goes through the window's own closing: its button, Alt+F4, and Quit with Ctrl+Q, which used to end the app from `ViewerController::trigger`. Closing the last tab leaves the window open, as before, so it is no way out.
- When the system ends the session (`QGuiApplication::commitDataRequest`), nothing is asked. The app holds the system up until the marks are saved, with no limit of its own, and tells Windows why (`ShutdownBlockReasonCreate`), which then shows "Saving your marks…" and lets the user choose.
- A sidecar that is there but can't be read, as while another program saves it, is asked for again after half a second, then at doubling distances for about a minute and a half. When it answers, the grid reads that row again. At most 2048 at once: more is a drive that has gone.
- Failures of quick marks are collected for a quarter of a second into one notice.
- A saved binding of actual size to 1 is dropped once, if the file doesn't know `rate-1` yet: "Restore defaults" of older versions saved every default. Any other key that a user has set wins over the new commands.

- With the keyboard on a button, Space and Enter press that button, also when one of them is a command's key. Before, Space at a photo went to "Play or pause animation" and never reached the button. X, P, U, N and the digits still mark then: a button does nothing with them, and a person who has just tabbed to the top bar still looks at the photo. A button that was only clicked doesn't count, so a click in the bar takes no key from the photo. Behind a dialog, no key marks.

## Outside the grant

| File | Why |
| --- | --- |
| `src/app/viewer_controller.cpp`, `reconcileObservation` | every written sidecar made the watcher drop the decoded photos and list the folder again. If only `.xmp` files or our own temporary files differ, the controller reads those sidecars instead |
| `src/app/binding_validation.hpp` | the migration of the old key |
| `src/app/settings_policy.cpp`, `settings_file.cpp` | the new setting's type, and "Reset browsing" |
| `ui/ShortcutCheatSheet.qml` | the brief names the sheet; its categories are a list |
| `ui/Main.qml`, `ui/SavingMarks.qml` | besides the instance and the key: the reference window's own keys, the wait at closing (asked for by the lead), the controls don't hide while the bar is in use, a focused button keeps its keys (asked for by the lead), and the status note sits above the bar |
| `include/glancelot/viewer_controller.hpp` | the property |
| `tests/window_slot_tests.cpp`, `tests/folder_tree_tests.cpp` | they used X as a free key; now V |
| `tests/rating_badge_ui_tests.cpp` | the details list has the badge now; the controller reads headers and asks sidecars, see "Red tests" |
| `ui/ShortcutCheatSheet.qml` (note under "Rating & Sorting") | says how to find a name that begins with a rating key |
| `tests/shortcuts_help_tests.cpp`, `tests/perf_enum_ui_tests.cpp` | the sheet has 14 more rows; a test typed 2 on a photo to search for a name |
| `tests/meta_roles_tests.cpp` | two tests count header reads, and the controller reads the one of the photo that is shown |
| `docs/F040-PLAN.md` | names the old key |
| `ui/DeleteFlow.qml` | the notice ends above the culling bar instead of covering it |

## Fail-before changes, to be run

Each line is one change. Patch A, on `culling_controller` and the closing tests of `culling_ui`:

| Test | Change that must make it fail |
| --- | --- |
| `quickKeysMarkThePhotoThatWasShown` | a second key steps again |
| `whatAdvances` | clearing keys advance |
| `theSettingIsKept` | the setting isn't saved |
| `aLabelTogglesForAll` | the label goes when only one photo has it |
| `aFailedMarkIsTakenBack` | a failure isn't reported (in the first run only: every row waits for its deadline then) |
| `manyFailuresAreOneNotice` | only the last failure is counted |
| `photosWithOneSidecarShareTheMark` | the other photo isn't asked for |
| `aSidecarChangedOutsideIsReadAgain` | it isn't read |
| `theNextUnreviewed` | a label counts as reviewed |
| `movingOnEndsTheSearch` | the search goes on |
| `progress` | it is shown before culling begins |
| `aPickEndsARejectionInsideThePhoto` | zero stars aren't written with the pick |
| `aLabelLeavesTheStarsInsideThePhoto` | a label counts as stars |
| `contradictingSidecarsRejectNothing` | a doubt about the flag isn't looked at |
| `theDefaultKeysDontCollide` | actual size stays on 1 |
| `aSavedOldDefaultGivesTheKeyBack` | no migration |
| `aSidecarThatIsBeingSavedIsAskedForAgain` | the overlay doesn't report what it couldn't read |
| `theEndOfTheSessionWaitsWithoutAsking` | nothing listens to `commitDataRequest` |
| `closingWaitsForTheMarks` (Quit) | the command ends the app itself |
| `closeAnywaySaysHowManyPhotos` | the count is always 1 |

Patch B, on `culling_ui`:

| Test | Change that must make it fail |
| --- | --- |
| `twentyQuickKeys` | the mark goes to the photo that is loading |
| `theGridShowsAMarkWithoutANewListing` | the watcher goes on after the sidecars |
| `theGridMarksItsSelection` | only the first photo is marked |
| `advanceInTheGridMovesTheCursor` | the cursor stays |
| `typingANameStaysTyping` | the search text and the kind of file are ignored |
| `theNextUnreviewed` | the photo that was found isn't opened |
| `theBarWorksWithThePointer` | a click on the set star sets it again |
| `theBarHidesWithTheOtherControls` | no feedback without the bar |
| `theBarFits` | targets of 20 px |
| `aMarkThatCantBeRecordedIsTakenBack` | the notice isn't shown |
| `theSettingIsInBrowsing` | the switch does nothing |
| `aButtonKeepsItsKeys` | the shortcut takes the key |
| `aRejectionShowsWithTwoSidecars` | a doubt about the stars hides the rejection too |
| `theReferenceWindowHasTheNewKey` | the main window gets the keys |
| `closingWaitsForTheMarks` | the window doesn't ask |
| `theListShowsTheMarksInTheRow` | the row keeps its padding |

Patch C, on both: `aKeyOnTheCanvasMarksThePhoto` when the bar ignores the keys, `aMarkShowsAtOnceAndIsWritten` when a mark shows only once it is written, and the details list in `rating_badge_ui` when it has no badge. Other tests fail with them.

## Runs

All on Linux, offscreen, with the software renderer, on the commit named, with the CMake lines above added.

| Commit | What | Result |
| --- | --- | --- |
| 94cf28f3 | the new programs | `culling_controller` and `command_routing` pass; `culling_ui` red in `theSettingIsInBrowsing` |
| 0b9f9b50 | the same, with an earlier version of C1B's changes | all pass but `theReferenceWindowHasTheNewKey` |
| 4860a81c | neighbours: file watching, recovery, folder tree, `sidecar_write`, `window_slots`, `late_baseline`, `meta_roles_ui` and the budget test `fs_watch_budget` | pass; red: `rating_badge_ui` (2 tests), `meta_roles` (2 tests) |
| 083b9af0 | the new programs and the user interface neighbours | `culling_controller`, `culling_ui`, `command_routing`, `translation_coverage_ui`, `monitor_output`, `layout_presets_ui`, `command_handlers_ui`, `reference_pin`, `b1_followup_ui`, `open_filter_ui`, `command_list_ui`, `dialog_frame_ui`, `failed_open_ui`, `folder_grid`, `input_ui`, `meta_roles` pass; red: one test each in `shortcuts_help`, `perf_enum_ui`, `rating_badge_ui` |
| ebc61dd9 | patch A | `whatAdvances`, `theSettingIsKept`, `aLabelTogglesForAll` and `aFailedMarkIsTakenBack` fail as wanted. `quickKeysMarkThePhotoThatWasShown` stayed green and was strengthened after that. Then the program ran into its time limit, so the rest of the patch says nothing yet |

Missing, because work was paused on December 30, 2026 before they had their turn: the three red neighbours at the current head with their fixes, the new note in the shortcut sheet with its test, patch A again (with short deadlines), patch B, patch C, the branch together with C1B's current version, and the full offscreen suite.

## Red tests on the way, with their lesson

- `theSettingIsInBrowsing`: Settings gives its focus to the list of sections a moment after it opens, so the test's Space went there. Wait for a dialog's own first focus before giving it to something else.
- `theReferenceWindowHasTheNewKey` found a defect, an old one: the reference window belongs to the main window, so the main window's shortcuts got its keys first. F and 1 changed the main window's view, and now a rating key would have marked the photo there, not the one in the window with the keys. The reference window keeps its own keys, Escape included, and marks do nothing there. The test had passed before only because the test above had left Settings open, which switches the shortcuts off. A test for a second window has to check the first one too. The two rows of `closingWaitsForTheMarks` failed only because this test had left the reference window active; it now closes it after a failure too.

- `noTileReadsAFile` in `rating_badge_ui`: the photo that opened had stars inside, so the folder counted as partly reviewed and the controller read all 400 headers for the progress, while the test counted reads. The test now opens a photo without stars. The controller also looks at the open photo once more when it lists the folder, so the test waits for that first. A test that counts reads has to name everyone who may read.
- `everyLabelIsTheRegistrysOwn` in `shortcuts_help` counts the rows of the sheet (39, now 53), and `escapeFromTypeAheadReturnsToTheSameFile` in `perf_enum_ui` typed 2 on rows that count as photos. They are other files now. Looking for the changed keys in the tests' key presses wasn't enough: also look for counts of commands.
- `aTileShowsOnlyItsOwnPhotosRating` in `rating_badge_ui`: its photos exist only in the cache, and the controller's overlay made each rating wait for a question about a sidecar. The test takes the overlay away after creating the window. This also corrects what this handoff said before: only two of its tests set their own overlay.
- `theStatusSaysWhenTheOrderIsWhole` and `theWholeOrderKeepsALaterStatus` in `meta_roles`: the test lets two headers through its gate, and the controller took the first one for the photo that is shown. The order now needs one read less, and the test waits for the controller's read first.
- `quickKeysMarkThePhotoThatWasShown` stayed green without the check that it was meant for, because the stand-in for the viewer always stepped at once. It now also steps late, as the real one does.

## What C1B says, and what shows

- Each mark stands for itself: only the one that the photo's sidecars disagree about (`starsInDoubt`, `flagInDoubt`, `labelInDoubt`) isn't shown. A warning sign on the tile, in the list and in the bar says so, with words, until the user sets that mark again. A rejected photo shows as rejected whatever stars its sidecars hide.
- `PhotoResult::help` is shown instead of this side's text for the code when there is one. `WrittenNotChecked` has a text of its own.
- A label leaves the stars inside the photo as they are.

## Unverified

- Windows: nothing has been built there. That includes `ShutdownBlockReasonCreate`, and how long Windows really waits at log-off.
- The end of a session under a Linux desktop. The test calls what Qt's platform plugin calls.
- The wider effect of a controller in every `ViewerController`: it installs the process-wide rating overlay, reads the sidecars of each opened folder through the helper process, and has the new branch in the watcher. That reaches nearly every test with a viewer, so the hosted full suite has to be green, not only the neighbours.
- The look with real GPU rendering. The pictures come from the software renderer, with a stand-in for the photo.
- Screen readers; a drive that is slow or disconnects; folders of tens of thousands of photos (nothing was measured).

## Known limits

- A sidecar that another program deletes takes the watcher's normal way, with a new listing.
- A new `.xmp` file appears as a row of its own in the grid only at the next refresh.
- After a mark, the folder's time of change is newer than the known order, so the background listing of STEP-WITHOUT-LISTING runs once more, at the next step or the watcher's next report. Nobody waits for it: it takes at most half of the time, and nobody hears of it when the photos are the same. The grid isn't listed again.
- While a menu is open, the keys of the window still act on the photo, as all of them do there.
- Above 20,000 entries the folder watcher works differently, and a mark there still lists the folder again.

## Next steps

1. Lead: the CMake lines above, then the full offscreen suite and the first Windows build.
2. Mark the pull request ready, fresh review.

## Open questions for the lead

None that block. The default of keyboard advance is a product choice that the user may want to know about.
