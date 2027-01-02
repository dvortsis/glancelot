# C2B handoff: session tags, a filter by marks, and its file commands

- **Branch:** `claude/c2b`, PR [dvortsis/glancelot#186](https://github.com/dvortsis/glancelot/pull/186) (draft), against `claude/grid-look`
- **Exact base:** `f4a8ead55ddfa98e3f20d7c139dca559396b4d21`, the tip of `claude/grid-look` (PR 184)
- **Code tip:** `4c17aedb9f4a0c3e5e643677c04a5fabed8483ec`. Only this document changed after it
- **State:** the findings of both reviews are fixed. **Nothing of this packet has been compiled or tested yet**, because none of its earlier runs got its turn. Linux runs are queued on the code tip, and the Windows runs are planned. See "Tests"

| Commit | What |
|---|---|
| `5eef2691` | the tag and the filter |
| `57c59e43` | the file commands for the filtered photos, and marks that go before a file command |
| `5c40afa2` | the dialog says when it reads the marks at the confirmation; a failed UI test leaves no dialog open |
| `35481c78` | stars inside a photo that can't be read, or that nobody looks for; tests that cancel a waiting command |
| `c11bc681` | photos planned together with their own sidecars (review) |
| `9d3fdd68` | the three findings and the smaller points of the review |
| `c708df68` | a sidecar that stays with its photo is no Stop; a lost mark protects both halves of a pair after a rename |
| `81b174fe` | a sidecar stays with every file that needs it (second review) |
| `4c17aedb` | a count in the test with the large folder |

## The second review

| Point | What was done | Tests |
|---|---|---|
| A sidecar could go although a file that it belongs to stays. The case that the review names: `live.heic` is rejected, and `live.mov.xmp` goes although `live.mov` stays | One rule, `SidecarRule` in `file_operation_service.cpp`: a sidecar goes only when no file is left that it may belong to. Every file in the folder that isn't a sidecar and isn't really going counts. It is asked for the plan, and again right before the sidecars of a folder go, each time from one look at the folder on the worker. If that fails, they stay | `asset_group`: `aSidecarStaysWithEveryFileThatNeedsIt`, `aVideoKeepsItsSidecar`, `aSidecarStaysWithWhatIsLeft`, `aSidecarStaysInDoubt`, `sidecarsAmongTheNamedFiles`, `sidecarsStayWhenTheirFolderCantBeRead`, `stopWhileTheFolderIsReadAgain`, `theFolderIsReadOnceEachTime`, and the scope `asset` in `sidecarsGoAfterTheirPhotos` |
| The ordinary deletion with "the files that belong with them" | follows the same rule. With "only the selected files", a sidecar that was selected stays only for a file that was selected too | the same tests, rows `asset`; `sidecarsAmongTheNamedFiles` |
| What stays is said | The question lists it: "It stays, because “IMG.tif” may need it." If it only shows when the files have gone, the notice says it, and no list of failures opens: "Moved 1 item to the Recycle Bin. You can restore it from there. “IMG.xmp” stays, because another file may need it." If something failed as well, it is in that list, with a calm sign | `asset_group_ui`: `aSidecarThatStaysIsSaidInTheNotice`, `choosingAssetTrashesWhatItShowsAndIsNotRemembered` |
| The reason when the photo was gone | "It stays in place, because “IMG.jpg” was gone before it could be moved." | `aSidecarStaysInDoubt` |
| A rating inside a rejected photo that can't be read | The photo stays out, as with any rating that can't be read | `meta_roles`: one row of `whetherTheRatingIsKnown` |
| Work on the interface thread | The key for a lost mark is made only when a mark was lost. The question goes through its files once, not three times | `culling_question_ui` measures it |
| 100,000 photos | `culling_question_ui` measures the question itself: 79,600 photos and 19,900 sidecars in one folder, from the command to the open question, and how long the interface thread is held | |

## The first review's findings

| Finding | What was done | Tests |
|---|---|---|
| 1. A sidecar that is gone still rejects | `MetaKeys::ownRating` and the role `ownRating` hold what the photo itself says, and no sidecar ever has a say in them. The culling controller reads only that as "inside the photo". Once the sidecars have been read and none rates the photo (`noneInSidecars`), the tile takes it too | `mark_filter`: `anOldSidecarIsNoRejectionInsideThePhoto` (five rows); `mark_filter_ui`: `aSidecarThatGoesTakesItsRejectionAlong`, through the watcher, tile and filter |
| 2. A lost mark | A photo whose last stars or flag were lost stays, with its other half, until the notice is closed or a later mark makes up for it. The question says "its last mark wasn't saved". It follows a rename | `mark_filter`: `aPhotoWithALostMarkStays` (five rows); `mark_filter_ui`: `aPhotoWhoseMarkWasLostStays` |
| 3. Hidden stars | Stars in a further sidecar count when the first one rejects (`PhotoMarks::starsElsewhere`), and EXIF stars count when the photo's XMP rejects it | `mark_filter`: `starsBehindARejectionAreFound` (two rows); `meta_roles`: one row of `whetherTheRatingIsKnown` |
| Sidecars | They go with the rejected photos, and the question counts them. One that another file may need stays, see above | `asset_group`: `sidecarsGoAfterTheirPhotos`, `onlySidecarsGoWithThePhotos`, `sidecarsStayWhenTheirFolderCantBeRead`; `operation_journal_service`: `aSidecarThatStaysWithItsPhotoIsNoStop`; `mark_filter_ui`: `rejectedPhotosGoThroughTheConfirmation`, `aPhotoThatStaysKeepsItsSidecar` |
| The title | "Move 3 rejected photos in “Holiday” to the Recycle Bin?" | `rejectedPhotosGoThroughTheConfirmation` |
| The other half | Found by its name in what the plan read from the folder, so also when no list has shown it yet | `aHalfThatIsNotChosenKeepsItsPair` |
| The keyboard focus | The switch keeps it while the list is made again. If nothing is left to switch, it goes to Cancel | `theSwitchKeepsTheKeyboard` |
| The bar over a detached photo | Off while a question is open | `theBarOfADetachedPhotoWaitsForTheQuestion` |
| 100,000 photos | `aHundredThousandScatteredPhotos` logs the times of the filter in the grid's model, and of the start of a command. Not of the question: that is in the second review | |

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
- The confirmation is the existing one. For rejected photos it says so, names the folder, and takes their .xmp files along. It says how many photos stay and why, and has a switch for rejected photos that have stars or may have some. It is off each time. For CR3, RAF, ORF and RW2 it says for how many photos stars given in the camera aren't known.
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
| The sidecars go by default, with no choice offered when it would change nothing (decided by the lead) | they hold the marks, and alone they'd be litter | leave them, and say so |
| The files of a folder go first, then one look at the folder, then its sidecars (changed in the second review) | one look can only tell what is left when the files have gone. After Stop more sidecars can be left without their photos, which loses nothing | each sidecar right after its photos, which needs a look at the folder for each one |
| In a Live Photo of which only the picture goes, `IMG.xmp` goes with it and `IMG.mov.xmp` stays | decided by the lead | |
| In the ordinary deletion too, `IMG.xmp` stays beside an `IMG.tif` that is left out, or any other file called `IMG` | nobody can say whose it is. A sidecar that is left over isn't harmless: a later photo of that name in the folder shows as rejected, until somebody marks it again. That is less than losing the ratings of a file that stays (corrected with SIDECARS) | an exception for edited copies |
| With "only the selected files", a file that wasn't selected holds no sidecar back | the person named exactly these files | |
| A sidecar that was selected itself goes when its photo was missing already | the person wants it gone, and a test of an earlier packet holds it | |
| A lost label doesn't keep a photo back | it says nothing about the rejection | |
| A lost rejection doesn't keep a photo back from "Delete rejected photos", but it does from the other commands with a filter | there the file's older mark is what the person replaced | |
| The tile takes the photo's own rating, instead of one more place that clears the cache | a value from a sidecar can't come back | |
| A long folder name is shortened in the middle, to 40 characters | the title stays readable in a small window | |

### Stars inside a photo (decided by the lead)

The header reader now passes on what the file itself says, as `MetaKeys::ownStars`:

| The file | "Delete rejected photos" | Filters |
|---|---|---|
| has something that points to a rating and can't be read, or its metadata goes on past the 64 KB that are read, or it is damaged | stays, with a reason of its own. The switch includes it | unknown: neither Unreviewed nor any number of stars |
| is of a format in which nobody looks for stars (CR3, RAF, ORF, RW2) | goes, and one line says for how many photos that is so | has none |
| has nothing that points to a rating, such as an ordinary PNG | goes | has none |

Details that follow from it:

- Formats that the reader doesn't recognise, such as HEIC and AVIF, count as not searched too.
- The Rejected filter can't show a photo without a sidecar whose rating can't be read, because that could be a rejection. It is counted behind the sign.
- "Next unreviewed" still stops at a photo whose stars can't be read. Only the filter leaves it out.
- If a sidecar rejects the photo and says "0 stars", the photo's own stars still keep it back. The sidecar's answer doesn't tell 0 from "not known" here, so the careful reading counts.
- A mistake of the first version is fixed: in the app a sidecar's rejection took the place of the rating inside, so stars inside a rejected photo weren't noticed. `onlyCertainRejectionsAreTaken` now runs with the sidecars' say installed, as the app does.

**Metadata past 64 KB in a JPEG isn't looked up.** Going on by the segment lengths would be little code, but it reads past `kMaxReadBytes`. META-ROLES promises that nothing does, a test in `meta_roles` holds it, and each read is admitted for that many bytes. So these photos are in the first row of the table. How often cameras write such files is unverified. The same goes for RAW files that are TIFF inside (CR2, NEF, ARW, DNG) if their XMP block lies past 64 KB: all of them would then stay, and be missing from Unreviewed. One real file of each is needed before the release. If it is common, a second read only for this command and the filters would help, without touching the sort order's reading.

## Files changed, against the grant

`git diff --name-only f4a8ead5..<tip>`. Not in the grant:

- `ui/RenameFlow.qml`, 18 lines: a rename waits for the marks, which the row asks for
- `ui/CompareFlow.qml`, the lists of commands: `compare_panes_ui` fails for a command that isn't in one
- `ui/MarkChips.qml`, `ui/MarkGlyph.qml`, `ui/ShortcutCheatSheet.qml`: the tag's sign, and the rows for the new keys
- `src/app/file_grid_wiring.hpp`: gives the filter to the grid
- `tests/culling_ui_support.hpp`, two lines: a test can bring its own trash
- `tests/shortcuts_help_tests.cpp`: the numbers of rows
- `CMakeLists.txt`: one include line and the two new QML files

Granted later, for the stars inside a photo: `src/app/metadata_keys.cpp` and `.hpp`. With them `tests/meta_roles_tests.cpp`, a new column and rows, and `docs/contracts/META-ROLES.md`, the copy of the struct. The lead has accepted the edits in the list above.

New: `src/app/mark_filter.hpp`, `ui/MarkFilterMenu.qml`, `ui/ShownPhotos.qml`, `cmake/MarkFilterTests.cmake` and two tests.

For the review's findings, also outside the grant: `src/app/asset_group.cpp`, `src/app/asset_group_internal.hpp`, `src/app/file_operation_service.cpp`, `src/app/sidecar_service.cpp` and `.hpp`, `ui/AssetCompanions.qml`, one line of `ui/Main.qml`, `docs/contracts/ASSET-GROUP.md`, and `tests/asset_group_tests.cpp`, `tests/operation_journal_service_tests.cpp`, `tests/rating_badge_ui_tests.cpp`.

For the second review, also outside the grant: `cmake/CullingTests.cmake`, `tests/culling_large_ui_tests.cpp`, `tests/asset_group_ui_tests.cpp`.

**Added to shared headers**, granted by the lead, January 1, 2027:

- `include/glancelot/directory_entry_model.hpp`: `setPhotoPass(std::shared_ptr<const QSet<QString>>)`, `Q_INVOKABLE QStringList photoPaths() const`, and the role `OwnRatingRole` after the last one
- `include/glancelot/file_operation_service.hpp`: only the comment: one more value of `scope`, `sidecars` (a second one, `assetInOrder`, was the same as `asset` and went with SIDECARS), and the rule for sidecars with the key `kept` of a result

Nothing was changed or removed. The journal stores the scope as text and nothing there reads it.

## Tests

**Queued on Linux, on the code tip.** One plain run, first in line, log `c2b-4c17aedb.log`. Everything in it is expected green: `about_page_ui`, `animation_visibility_ui`, `asset_group`, `asset_group_ui`, `b1_followup_opened_ui`, `b1_followup_targets_ui`, `b1_followup_ui`, `backdrop_keep_ui`, `cache`, `capability`, `capability_ui`, `close_clean_slow`, `command_handlers_ui`, `command_list_ui`, `command_routing`, `compare_panes`, `compare_panes_ui`, `contrast_ui`, `copy_move`, `culling_controller`, `culling_large_ui`, `culling_pairs_ui`, `culling_question_ui`, `culling_ui`, `decode_tier`, `diagnostics`, `diagnostics_folder_ui`, `dialog_frame_ui`, `directory_model`, `export_question_ui`, `export_ui`, `failed_open_ui`, `file_opening_ui`, `file_operation_service`, `file_operations`, `file_safety_02b`, `filter`, `folder_grid`, `folder_panel_ui`, `folder_tree`, `fs_watch_ui`, `grid_density`, `grid_header_ui`, `grid_search`, `handed_paths`, `hidden_items_ui`, `high_contrast_ui`, `info_pane_ui`, `input_layout_ui`, `input_ui`, `io_scheduler`, `kept_files_clear`, `kept_files_clear_ui`, `lasting_notice_ui`, `layout_presets_ui`, `literal_text_ui`, `long_paths`, `long_paths_journal`, `long_paths_ui`, `mark_filter`, `mark_filter_ui`, `menu_target_ui`, `meta_roles`, `meta_roles_ui`, `metadata_inspector_ui`, `monitor_customization`, `monitor_customization_ui`, `monitor_output`, `mutation`, `open_filter_ui`, `open_in_file_manager_ui`, `operation_journal`, `operation_journal_service`, `operation_journal_ui`, `pathbar_ui`, `perf_enum`, `perf_enum_ui`, `portable_settings`, `rating_badge_ui`, `raw_dates`, `recovery`, `recovery_controller`, `recovery_moves`, `recovery_ux`, `reference_pin`, `reference_pin_native`, `restart_report`, `restart_report_ui`, `shortcuts_help`, `shown_file_identity`, `shown_file_identity_ui`, `sidecar_write`, `stack_confirm_ui`, `step_without_listing`, `tab_file_name_ui`, `tabs_recovery`, `tabs_recovery_slow`, `themes`, `translation_coverage_ui`, `ui_settings`, `viewer_acceptance`, `window_slots`, and the four split runs of `b1_followup_opened_ui`. These are all programs that compile a changed file or load a changed QML file.

**Fail-before:** four fault runs take the code back piece by piece, so that one fault doesn't hide another. A run counts only if it compiled. They are the faults of the first review on the new code, joined with those of the second. Two old faults are replaced, because the code that they broke is gone: the one in `AfterItsPhotos` by the look before the sidecars go (`faults1`), and the one in `keepForOthers` by the look for the plan (`faults2`). Tag `faults1`, these must be red:

| Program | Red |
|---|---|
| `mark_filter` | `eachFilterShowsItsPhotos` (rows rejected and unmarked), `nothingCountsAsUnmarkedBeforeItIsRead`, `aTagIsInNoFile`, `aTagGoesWithItsPhoto`, `aMarkedPhotoStaysUntilThePersonGoesOn` (both rows), `aRefreshKeepsWhatShows`, `theFilterEndsWithTheFolderUnlessItIsPinned`, `theGridFollowsInPlace`, `onlyCertainRejectionsAreTaken`, `aFileCommandWaitsForTheMark`, `aPhotoOnItsWayTakesNoMark`, `aHalfThatIsNotChosenKeepsItsPair`, `whatNobodyKnowsAboutStars` (all nine rows) |
| `asset_group` | `sidecarsGoAfterTheirPhotos` (three rows), `onlySidecarsGoWithThePhotos`, `aSidecarStaysWithEveryFileThatNeedsIt` (the rows "comes"), `aVideoKeepsItsSidecar`, `aSidecarStaysInDoubt` (the rows "while the question is open"), `sidecarsStayWhenTheirFolderCantBeRead` (the rows "for the run"), `sidecarsAmongTheNamedFiles`, `stopWhileTheFolderIsReadAgain`, `theFolderIsReadOnceEachTime` |
| `operation_journal_service` | `aSidecarThatStaysWithItsPhotoIsNoStop` |
| `mark_filter_ui` | `aTagWritesNoFile`, `theGridShowsWhatTheFilterSays`, `nextGoesOnFromThePhotoThatWasMarked`, `oneKeyAfterTheOtherInTheGrid`, `theFilterIsInReach` (both rows), `rejectedPhotosGoThroughTheConfirmation`, `aPairIsNotTakenForOneHalf`, `theWordsSayWhatIsTaken`, `aMarkThatWaitsIsInTheList` (three rows), `theConfirmationSaysWhatNobodyKnows`, `aCancelledCommandStaysCancelled` (three rows), `cancelAfterAgreeingMovesNothing`, `aPhotoThatStaysKeepsItsSidecar` |
| `meta_roles` | `aMissingFileFails`, and of `whetherTheRatingIsKnown` the rows: CR3, RAF, ORF, RW2, no picture, the three damaged ones and the damaged JPEG, JPEG with its frame past the limit, another prefix, no whole number, EXIF 0 with an XMP rating that is no whole number, EXIF 99, a rejection in XMP and 99 in EXIF, PNG with its pixels past the limit, PNG with a text across the limit, WebP with XMP or EXIF announced and past the limit |

Tag `faults2`:

| Program | Red |
|---|---|
| `mark_filter` | `anOldSidecarIsNoRejectionInsideThePhoto` (five rows), `aPhotoWithALostMarkStays` (five rows), `starsBehindARejectionAreFound` (two rows), `aHalfThatIsNotChosenKeepsItsPair` |
| `mark_filter_ui` | `rejectedPhotosGoThroughTheConfirmation` (the title), `theSwitchKeepsTheKeyboard`, `aPhotoWhoseMarkWasLostStays`, `aSidecarThatGoesTakesItsRejectionAlong`, `theBarOfADetachedPhotoWaitsForTheQuestion` |
| `meta_roles` | `whetherTheRatingIsKnown`, the rows with a rejection in XMP and stars or 99 in EXIF; `theOverlayDecidesTheRating` |
| `asset_group` | `planScopedAssetListsAndTrashesTheIncludedList`, `sidecarsGoAfterTheirPhotos` (three rows), `onlySidecarsGoWithThePhotos`, `aSidecarStaysWithEveryFileThatNeedsIt` (the rows "is there"), `aVideoKeepsItsSidecar`, `aSidecarStaysWithWhatIsLeft` (two rows), `aSidecarStaysInDoubt` (the rows "before the plan"), `sidecarsStayWhenTheirFolderCantBeRead` (four rows), `stopWhileTheFolderIsReadAgain`, `theFolderIsReadOnceEachTime` |
| `asset_group_ui` | `choosingAssetTrashesWhatItShowsAndIsNotRemembered`, `aSidecarThatStaysIsSaidInTheNotice` |
| `shown_file_identity` | for the delete: `companionsOfARefusedFile` (shared), `aPairWithARefusedHalf` (both rows), `aSelectedSidecarOfAPhotoThatStays` (five rows) |

Tag `faults3`:

| Program | Red |
|---|---|
| `mark_filter` | `aPhotoWithALostMarkStays`, the row with another name (the half that kept it) |
| `mark_filter_ui` | `aSidecarThatGoesTakesItsRejectionAlong` (the tile), `rejectedPhotosGoThroughTheConfirmation` and `aPairIsNotTakenForOneHalf` (no sidecars), `aPhotoThatStaysKeepsItsSidecar`, `theSwitchKeepsTheKeyboard` (focus at Cancel) |
| `meta_roles` | `whetherTheRatingIsKnown`, the rows with a rating |
| `rating_badge_ui` | `aRatingComesAndChangesInPlace` |
| `culling_controller` | `aRejectionEndsBeforeItsSidecarWasRead` (both rows), `aSidecarChangedOutsideIsReadAgain` |
| `asset_group` | `sidecarsAmongTheNamedFiles` (the order) |

For the tile, `faults3` takes away two things: the tile's own rating, and the cache that is cleared when a sidecar changes. With the first alone the test may stay green, because the row is usually read again in time.

Tag `faults4`: `mark_filter`, `aPhotoWithALostMarkStays`, the row with another name (the photo itself); `meta_roles`, `theRolesSayWhatIsKnown`; `asset_group`, `aVideoKeepsItsSidecar`, `aSidecarStaysInDoubt` (six rows), `sidecarsStayWhenTheirFolderCantBeRead` (the rows "for the run"), `theFolderIsReadOnceEachTime` (with 300 photos); `operation_journal_service`, `aSidecarThatStaysWithItsPhotoIsNoStop` (the state).

`aHundredThousandScatteredPhotos` and `theQuestionInALargeFolder` have no fault of their own. They measure. The second also fails when the interface thread is held for five seconds at once.

Failure and cancellation: a contradiction, an unreadable sidecar, a mark taken back while the question is open, a write that doesn't get on, a write that fails, a photo that can't be moved, a folder that can't be read, a selection, no filter, a set of which one half isn't rejected. Cancel while delete, move or rename waits for a mark, and after the person has agreed to a deletion.

## Unverified

- Everything above, until the runs are in. No build has seen this code.
- A folder with 100,000 files: no number yet. The line "a folder of 79600 photos and 19900 .xmp files" of `culling_question_ui` in the log of the plain run will have the times of the filter, of each step to the question, and the longest that the interface thread was held. If its end says that not every .xmp file could be checked, the two seconds for the look at a folder weren't enough, and those sidecars stay. On Windows the folder has a fifth of that. The line of `aHundredThousandScatteredPhotos` has the filter in the grid's model.
- The run itself reads each folder with sidecars once more. That isn't timed on its own.
- 20,000 photos: a test bounds the model's work for the filter at 2 s and logs the time.
- Windows, a real Recycle Bin, and the keys on a real keyboard (`docs/runbooks/keyboards.md`, check 6).

## Likely conflicts

`ui/PhotoGrid.qml` and `src/app/viewer_controller.cpp` with PR 185; `ui/DeleteFlow.qml` and `src/app/directory_entry_model.cpp`, `src/app/metadata_keys.cpp`, `tests/meta_roles_tests.cpp` and `docs/contracts/META-ROLES.md` with PR 166; `ui/TransferFlow.qml` with PR 170; `ui/Main.qml` with PR 163. `translations/glancelot_en_XA.ts` with most: regenerate it.

`ui/DeleteFlow.qml` changed in the question only, not in the code of its notices.

## Open questions for the lead

None.

For the second review no skill was read again: the texts and the notice use what was there.

UI skills: `application-interface-design`, `layout-spacing`, `responsive-layout` and `iconography-ui` were read, and the first two again for the changed question.
