# Ratings of a large folder: one listing for all portions (C2B)

- Branch `claude/marks-portions`. Base: `lead/integrate-27` at `5952c9a48b0dd92d66261bf9a43be44cd49d80ae`. Code tip: `1df1017170291a0709da857bdd554a9a39a674cf`; after it only this file.
- The first Linux run, on `76dae6c7`, didn't compile: `metadata_keys.hpp` declares a `FolderPass` in the outer namespace, so the same name in `sidecar` was ambiguous. It is `SidecarPass` now. Lesson: before naming a type, search the headers of the outer namespace for the name.
- No run with a result was there when this was written. Both Linux runs are queued on the code tip: the logs are `marks-portions-1df10171.log` and `marks-portions-1df10171-faults.log`.

## What was found

The `.xmp` files of a folder are read in portions of 256, 512, 1,024 and then 2,048 photos. The helper process finds them, and for each portion it listed the whole folder again. It also asked the drive twice about every photo. In between, the grid's rows ask photo by photo; such a listing counted for two seconds, and then the next row had the folder listed again.

| Who reads | Listings before | Listings now |
| --- | --- | --- |
| The marks for the grid, a filter by marks and "next unreviewed": one pass, which all three share. 1,000 photos | 3 | 1 |
| The same, 79,600 photos (`theQuestionInALargeFolder`) | 41 | 1 |
| The grid's rows with an `.xmp` file, while the folder is open | one every 2 s | none of their own |
| "Delete rejected photos": the marks are read again | 1, and one every 2 s while it looks inside the photos | 1 |
| The same command, for the `.xmp` files that go (`SidecarRule`) | 2: for the plan, and right before they go | 2, not changed |
| A mark that is written | 1 | 1, not changed |

| Looks at single files by the helper, in one pass | Before | Now |
| --- | --- | --- |
| 1,000 photos, 250 of them with an `.xmp` file | 2,250 | 0 where the listing gives the kind of each file, as on ordinary drives |

The viewer still opens and reads each `.xmp` file, as before: whether it is only online, whether it is a file, and its content. Nothing that is only online is fetched.

These numbers come from the code. The tests count the listings; the looks at files are counted by nobody, and `onlyAPassGoesByTheListing` shows that a photo isn't looked at.

**Listing isn't all of the time, and may not be most of it.** An earlier Windows log of `theQuestionInALargeFolder` (16,000 photos, 4,000 `.xmp` files) has 16 s for the filter, with 10 listings, and 28 s until the marks were read again for the command, which had one listing and at most one more every 2 s. Each `.xmp` file goes to the helper in a request of its own, and that is done for all 4,000. The fault run has `culling_question_ui_before`, which works as before this packet, beside `culling_question_ui` from the same build. The difference of the two is what the packet brings. If much is left, the next step is to send many `.xmp` files in one request.

## What changed

- `sidecar::SidecarPass` in `src/app/sidecar_service.hpp`. `reader(pass)` lists the folder for the first portion, and the later ones go by that listing. Reads of a few photos in that folder use it as well, as long as the pass lives, and still check each answer.
- `CullingController` has one pass for each reading of a folder. `folderChanged()` and `sidecarsChanged()` end its listing.
- The helper (`src/worker/sidecar_server.hpp`): with `pass`, what the listing says of a file holds. A photo without an `.xmp` file is answered at once with `none`. The protocol is version 5.
- When the person goes to another folder, the rest of the portion isn't read. Before, the new folder's rows waited for it.

Everything still runs on the reading thread and in the helper. The pass still starts at the current photo, and a search still moves it.

## What can change during a pass

| What | Then |
| --- | --- |
| The watcher tells of an `.xmp` file | The next portion lists again, and the photo is read by itself, as before |
| Photos come or go | The same, and the folder is read anew, as before |
| This app writes an `.xmp` file | The next portion lists again |
| A sidecar that the listing names is gone | Found when it is read. The folder is listed again at once |
| The helper ends, or has listed another folder | It lists again |
| A new `.xmp` file that no watcher tells of, as on some network drives | A photo that the grid asks for by itself is right. In the pass, a photo in a later portion shows as unmarked until the folder is read again. Before, that was so for the portions that had been read |
| Who an `IMG.xmp` belongs to changes, because a second RAW file comes or goes, and no watcher tells of it | The same |

No check before a write is gone. A write has its own helper process, always lists the folder, looks at each file and compares the sidecar right before it is replaced. "Delete rejected photos" reads the marks with a new listing.

## Tests

`marks_portions` (new, `tests/marks_portions_tests.cpp`) runs the helper's real code itself and counts the listings in it. A backend that counts `readDirectory` wouldn't see them: the listing is in the other process.

Plain Linux run on `1df1017170291a0709da857bdd554a9a39a674cf`: 29 programs, 26 green, 3 red. All three are red at the base `5952c9a48b0dd92d66261bf9a43be44cd49d80ae` too, on the same line with the same values, and the base has the repair in `3d44b86c`, which this branch doesn't hold yet:

```text
SidecarMoveTests::theJournalTellsACopyFromAMove()                 operations.size() 2, expected 1    sidecar_move_tests.cpp(239)
SidecarDefaultUiTests::whatGoesAlong(move, 300 photos, another file needs the last one)   64, expected 600   sidecar_default_ui_tests.cpp(229)
MarkFilterUiTests::aSidecarThatGoesTakesItsRejectionAlong()       'openGrid(media, 4)' returned FALSE   mark_filter_ui_tests.cpp(341)

88% tests passed, 3 tests failed out of 25
100% tests passed, 0 tests failed out of 4      (the budget tests, by themselves)
marks_portions ...................   Passed    2.19 sec
culling_question_ui ..............   Passed  164.00 sec
```

`theQuestionInALargeFolder` was red at the base: 9,664 of 19,900 rows after 120 s, with the marks still being read. Here it is green. That is one run each, and the machine wasn't equally busy. A green run doesn't print its times, so the 164 s are those of the whole program.

The programs: `marks_portions`, `culling_controller`, `culling_ui`, `culling_large_ui`, `culling_pairs_ui`, `culling_question_ui`, `mark_filter`, `mark_filter_ui`, `sidecar_write`, `sidecar_move`, `sidecar_tiles_ui`, `sidecar_default_ui`, `kept_marks`, `kept_marks_ui`, `asset_group`, `fs_watch_budget`, `fs_watch`, `folder_grid`, `diagnostics`, `path_writes`, `rating_badge_ui`, `shown_file_identity`, `shown_file_identity_ui`, `batch26_join`, `batch27_join`, `meta_roles`, `recovery_ux`, `input_layout_ui`, `xmp_engine`.

Fault run: one build, and each `marks_portions_fault_<n>` switches one fault on. **It has not run yet.** The table says what is expected:

| n | Fault | Red |
| --- | --- | --- |
| 1 | each portion lists | `aFolderIsListedOnce` (both), `whatChangesBetweenTwoPortionsIsSeen` (nothing) |
| 2 | a write of this app doesn't end the listing | `whatChangesBetweenTwoPortionsIsSeen` (this app writes) |
| 3 | `sidecarsChanged()` doesn't end it | `theWatcherIsHeardDuringThePass` (spelled in another way). **Green on Windows**, where the photo's own look finds that spelling too |
| 4 | a sidecar that is gone isn't noticed | `whatChangesBetweenTwoPortionsIsSeen` (a sidecar goes) |
| 5 | a portion that nobody waits for goes on | `aPortionThatNobodyWaitsForEnds` |
| 6 | single reads don't use the pass's listing | `aFolderIsListedOnce` (both, second count), `aPassIsAboutItsOwnFolder` |
| 7 | a write goes by the listing | `onlyAPassGoesByTheListing` |
| 8 | a pass looks at each photo | `onlyAPassGoesByTheListing` |
| 9 | `changed()` does nothing | `whatChangesBetweenTwoPortionsIsSeen` (the pass hears of it); on Linux also `theWatcherIsHeardDuringThePass` (spelled in another way) |
| 10 | the folder of a listing isn't compared | `whatChangesBetweenTwoPortionsIsSeen` (another folder) |
| 11 | the pass serves single reads in every folder | `aPassIsAboutItsOwnFolder` |

`culling_question_ui` is expected to be green there too. `culling_question_ui_before` only measures: it can be green or red. The call in `folderChanged()` has no fault of its own, because a new pass follows within 300 ms.

Windows: only planned.

## Grant check

`CMakeLists.txt` (one include line), `cmake/MarksPortionsTests.cmake`, `docs/handoff/MARKS-PORTIONS-HANDOFF.md`, `src/app/culling_controller.cpp`, `src/app/sidecar_service.cpp`, `src/app/sidecar_service.hpp`, `src/worker/sidecar_protocol.hpp`, `src/worker/sidecar_server.hpp`, `tests/marks_portions_tests.cpp`. No shared header. `theQuestionInALargeFolder` isn't changed.

## Decisions taken

1. **The helper keeps its own listing** instead of getting names from the grid. The grid's list leaves `.xmp` files out, and the watcher's list ends at about 20,000 files.
2. **The pass lives as long as its folder is open,** not only until the last portion. So the rows need no listing of their own afterwards. The helper still ends after 30 s without work, and its listing with it.
3. **Each notice of the watcher ends the listing,** also when only the content of a file changed. That costs a listing now and then, and no case has to be told apart.
4. **The portions stay as large as they were.** Smaller ones would let a row that is scrolled into sight get its stars sooner, and would mean more listings while somebody writes many `.xmp` files.
5. **A listing that a single read or a second look made** doesn't say what kind each file is. Later portions that use it look at the files as before.
6. `Options::listingMs` (2 s, as before) is there so that the tests needn't let time pass. `noteForTesting` in the helper is null in the app.

## Open questions for the lead

None that holds this up. Two things that are left: many `.xmp` files in one request to the helper, if the measurement says so; and sorting a folder by rating after the helper's listing was given up, which lists every two seconds only in a folder without a pass.

## Unverified

The fault run, so that each new assertion can fail; what the packet brings in seconds, which the same run measures; the three red programs together with `3d44b86c`; and everything on Windows.
