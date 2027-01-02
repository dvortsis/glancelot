# Ratings of a large folder: one listing for all portions (C2B)

- Branch `claude/marks-portions`. Base: `lead/integrate-27` at `5952c9a48b0dd92d66261bf9a43be44cd49d80ae`. Reviewed first at `1df1017170291a0709da857bdd554a9a39a674cf`. `8f54b3b63b7db00496abc429449822efb21795a0` merges `lead/integrate-27` at `02ea8a22`, without a conflict. The fix for the review is `18c1169cc42a3847ec61cfd697c8d8493cecedd2`, and `48e627e73f485815dc089282bc39fb83f7f47c32` was approved. The fix for a large folder that is read again and again follows it: `8d464e63` and `ed580473cfd9bb9ab22db1500d4b8a9e729995e0`. After that only tests (`ddb4ffc0`, `b5c4b85143214783622bd6043578f410e9d4bf10`), until the third review (`docs/verification/MARKS-PORTIONS-REVIEW-R3.md` on `claude/review-marks-portions-r3`) found that a folder that is away was looked at again too late. `bbb209a1d0878804aaa3283032524ac4a80a2f31` corrects that and its second point. After it come only a correction of its new test (`623a5916fc1112d403b62a4f8892f6b216cfa321`) and this file.
- The first Linux run, on `76dae6c7`, didn't compile: `metadata_keys.hpp` declares a `FolderPass` in the outer namespace, so the same name in `sidecar` was ambiguous. It is `SidecarPass` now. Lesson: before naming a type, search the headers of the outer namespace for the name.
- The review (`docs/verification/MARKS-PORTIONS-REVIEW.md` on `claude/review-two-jan2`) found one blocking point, and it was right: with 16 photos or fewer, "Delete rejected photos" went by the old listing of the pass. This file had said that it doesn't. Lesson: when a cache begins to live longer, look at every reader that could rely on its short life, and not only at those that the change is for.

## A large folder was read again and again

`theQuestionInALargeFolder` was red in the plain run on `48e627e7`: 11,200 of 19,900 rows after 120 s. Alone it passed. A diagnostic run beside other programs wrote down who asks for what, and was red again, with 8,128 rows:

- The watcher also watches the folder above the open one. There that is the folder for temporary files, and the other programs made files in it all the time: about 1,000 events, against 4 for the photo folder. Each had the photo folder looked at, 168 times.
- A look ends at 20,000 files, so for a larger folder it is never complete. The viewer took every such look for a change: 166 reports, and nothing had changed.
- Each report started the reading of the marks from the first row, 144 times. With 0.3 s of waiting, 0.3 s for the list and 0.3-0.6 s for a listing, the next report came before the reading had got past what it knew already.
- The helper started once, its queue was empty or had one request, and no thumbnail was being read in the samples.

A person gets that with more than 20,000 files and a busy folder above, such as Downloads. Without one, a report still came every 30 s, which is too often for a slow drive.

Lesson: "nobody knows" isn't "it has changed", and a report that can come again must not throw away what its receiver has done. A large test passes alone and fails beside others for a reason in the app.

What is different now:

| | Before | Now |
| --- | --- | --- |
| A look at a folder above the limit finds nothing new | Reported as changed | Not reported. A checksum of the whole folder decides |
| Something happens in the folder above | The whole look | The folder is asked whether it is still there, the same one and as it was. If not, the whole look follows at once: renamed, moved, deleted, replaced, or back again |
| A report while the marks are read | From the beginning | The portion ends. Then come the sidecars that nobody has read, the headers that nobody has read, and only then a second look at the rest |
| The second look at a sidecar | Opened and sent to the helper | Only its size, times and number on the disk, if they are as they were. Two seconds after a change they aren't trusted yet |
| Another report during the second look | From the beginning, and no header is read until a whole second look has ended | What nobody has read still comes first |

**The checksum** has what two complete looks compare: name, kind, size, times and, where the drive's file numbers last, the number. It is a sum, so the order of the listing doesn't matter. On Windows all of it comes with the names, and no file is opened; the count of hard links isn't in it there. If anything can't be read, the look says "unknown", and that is reported as a change is. If somebody needs the watcher in the middle of it, for example for the next photo, it ends and says nothing, and the next look compares with the same earlier one.

**What the third review found.** Each look now says how far it got: to the end, to its limit, or not even that.

- A look was followed by a wait of ten times its own time, also when the folder couldn't be reached. For a share that is away, the system's network timeout would have made that up to five minutes, and "It opens by itself when the folder is back" would have come as late. Now only a look that ended at its limit has that wait. Everything else waits as before this packet, at most 30 s. Lesson: a time that is measured says nothing without its reason. Ask what else can take that long.
- A mark that was written during a look at a small folder cleared the decoded photos. That look can't be whole, and the next one was taken as "changed" instead of being compared with the last whole one. Now it is compared, and only the marks are read again. It still counts as changed if a look in between ended at its limit, if the folder was away, or if there is nothing to compare with.
- The look during which the mark was written still has the folder listed anew, as before this packet: by itself it can't say what it was.

**What stays as it is,** from the same review:

- While somebody goes from photo to photo without a pause, the checksum of a very large folder on a slow drive doesn't get to its end. New, renamed and removed files are found all the same. One that was only rewritten is found at the first pause.
- A reading that waits for the one before keeps its list of paths until its turn, with 200,000 files some tens of MB. A portion takes seconds at most on an ordinary drive, so there are few.

**What one look costs** on the Linux machine, with the names still in the system's memory (`fs_watch_cost` in the fault patch, three times each, no more than 3% apart):

| Files | The look, which ends at 20,000 | The checksum after it |
| --- | --- | --- |
| 20,000 | 0.12 s, complete | 0.10 s, not made for a complete look |
| 50,000 | 0.12 s | 0.25 s |
| 200,000 | 0.12 s | 1.03 s |

The same on the Windows machine, at `d749caff`:

| Files | The look, which ends at 20,000 | The checksum after it |
| --- | --- | --- |
| 20,000 | 1.5 s, complete | 0.11 s, not made for a complete look |
| 50,000 | 1.5 s | 0.28 s |
| 200,000 | 1.5 s | 1.1 to 1.2 s |

Both run on the watcher's own thread. On Windows the look opens every file, and the checksum opens none. So what is saved there is mostly the looks: each event in the folder above cost one of 1.5 s, and now costs none.

In memory: the look keeps at most 20,000 files and 16 MB, as before; here it was about 7 MB, and about 10 MB on Windows. The checksum keeps one number. While it is made it holds 64 KB on Windows and one file at a time elsewhere. What the pass remembers of the sidecars is one entry for each, at most 100,000, for as long as the folder is open.

## What was found

The `.xmp` files of a folder are read in portions of 256, 512, 1,024 and then 2,048 photos. The helper process finds them, and for each portion it listed the whole folder again. It also asked the drive twice about every photo. In between, the grid's rows ask photo by photo; such a listing counted for two seconds, and then the next row had the folder listed again.

| Who reads | Listings before | Listings now |
| --- | --- | --- |
| The marks for the grid, a filter by marks and "next unreviewed": one pass, which all three share. 1,000 photos | 3 | 1 |
| The same, 79,600 photos (`theQuestionInALargeFolder`) | 41 | 1, and one more when the watcher's first look at the folder ends during the pass |
| The grid's rows with an `.xmp` file, while the folder is open | one every 2 s | none of their own |
| "Delete rejected photos": the marks are read again, before the question and when it is confirmed | 1 each time (for 16 photos or fewer none, if there was a listing in the last 2 s), and one every 2 s while it looks inside the photos | 1 each time, however few photos there are |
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
- `SidecarService::read()` and `reader()` have `strict`: the folder is listed for this read, whatever was listed before. `CullingController::settle()` and the check of kept marks use it.
- `CullingController::watchBegan()`: when the watcher has looked at a folder for the first time, the listing of the pass ends. One line in `viewer_controller.cpp` calls it.
- The helper (`src/worker/sidecar_server.hpp`): with `pass`, what the listing says of a file holds. A photo without an `.xmp` file is answered at once with `none`. The protocol is version 5.
- When the person goes to another folder, the rest of the portion isn't read. Before, the new folder's rows waited for it.

Everything still runs on the reading thread and in the helper. The pass still starts at the current photo, and a search still moves it.

## What can change during a pass

| What | Then |
| --- | --- |
| The watcher tells of an `.xmp` file | The next portion lists again, and the photo is read by itself, as before |
| Photos come or go, or a folder above the limit changes | The same. The reading goes on with what nobody has read, and then looks at the rest again |
| This app writes an `.xmp` file | The next portion lists again |
| A sidecar that the listing names is gone | Found when it is read. The folder is listed again at once |
| The helper ends, or has listed another folder | It lists again |
| A new `.xmp` file that no watcher tells of, as on some network drives | A photo that the grid asks for by itself is right. In the pass, a photo in a later portion shows as unmarked until the folder is read again. Before, that was so for the portions that had been read |
| Who an `IMG.xmp` belongs to changes, because a second RAW file comes or goes, and no watcher tells of it | What is shown is old until the folder is read again. What is done to files isn't, see below |
| An `.xmp` file comes after the listing and before the watcher's first look, so that the watcher never tells of it | The photos that are still to be read get a new listing after that look. **For 1.1:** one whose portion had been read by then shows as unmarked to the filter until the folder is read again. That was so before this packet, too |

## What decides about files, and which listing it goes by

| Read | Listing |
| --- | --- |
| Delete, cut, copy, move and copying paths by a filter (`CullingController::settle()`) | Its own, each time. A delete asks before the question and when it is confirmed. A move or a copy asks for its plan, and not again when that is confirmed, as before |
| The same command looks inside the photos | None. It takes what the photo itself says (`ownRating`), not what the grid shows |
| A rename, and commands on selected files | They read no marks. `settle()` only waits for marks that are being written |
| A mark that is written: which sidecar, whether it is shared, and the stars that a rejection has to keep | Its own, in the helper process for writes. The sidecar is compared right before it is replaced |
| Kept marks: whether the sidecar says something newer | Its own now. Without one when it asks for 16 photos or fewer and none of them has a sidecar at that moment. What is then written is checked again as any mark is |
| Which `.xmp` files go along with a delete, a move or a rename (`SidecarRule`, `assets::expand`) | They read the folder themselves, in the viewer, for the plan and again right before the files go. They never ask the service |
| Which edit a key stands for, for example that a label is taken away when all photos have it | What is shown, because the person decided by that. So it can go by the pass |
| The rating in the grid, sorting by it, the filter and "next unreviewed" | The pass. They change no file |

No check before a write is gone.

## Tests

`marks_portions` (new, `tests/marks_portions_tests.cpp`) runs the helper's real code itself and counts the listings in it. A backend that counts `readDirectory` wouldn't see them: the listing is in the other process.

New for the review: a row with 10 rejected photos in `aFolderIsListedOnce`, where the question and the confirmation list the folder once each; `aSecondRawFileKeepsThePhotoWhereItIs`; `aStrictReaderListsTheFolderItself`; and `whatCameBeforeTheWatcherIsFound`. No test shows that the check of kept marks passes `strict`, or that the viewer calls `watchBegan()`: both are one line.

Runs so far, all on Linux:

| Head | Run | Result |
| --- | --- | --- |
| `1df1017170291a0709da857bdd554a9a39a674cf` | 29 programs | 3 red, all red at the base too, and repaired there by `3d44b86c` |
| `48e627e73f485815dc089282bc39fb83f7f47c32` | 29 programs | 28 green. `culling_question_ui` red, see "A large folder was read again and again" |
| the same | faults 1-13 | Each red in exactly the rows of the table. Alone, `culling_question_ui` took 70 s, and as before the packet 105 s |
| the same, with the diagnosis | 7 programs | `culling_question_ui` red, on purpose also if it had passed |
| `ed580473cfd9bb9ab22db1500d4b8a9e729995e0` | 35 programs | 33 green. `culling_question_ui` took 58 s beside the others. Red: `marks_portions` and `mark_filter_ui`, see below |
| the same | faults 1-23 | Each red as in the table. `marks_portions` was red without a fault too, so those of the marks run again |
| `ddb4ffc02c43cea3d1b918c092ecc73bd141532e`, with the diagnosis | the two red tests | Named both causes, see below |

The 35 programs are those below with `fs_watch_ui`, `late_baseline`, `recovery_controller`, `cloud_files`, `compare_follow` and `step_without_listing`.

The two that were red, both repaired in the tests:

- **`aReadingGoesOnAfterAChange` counted 9 reads instead of 8.** `p0700.xmp` is opened twice. It came after its photo had been read. Then the photo's header is read, which also gets the grid the rating that it shows, and for that the `.xmp` file is asked. Nobody knows of it before the second look, and the headers don't wait for that look, so that a filter gets to its end. It costs one small read for each such file. The test says so and still counts exactly. Lesson: reading a header asks the sidecar too, so a count of reads has to include it.
- **`aPhotoThatStaysKeepsItsSidecar` found one reason instead of two.** No mark and no sidecar was read late: the diagnosis shows both sidecars read strictly twice, before the question and when it is confirmed. The list on screen makes its second row a moment later than the dialog opens: in 2 of 12 runs there was one row at first, while the result had both files. The test now compares the files in the question and the result itself at once, and waits only for the rows. Lesson: compare what was done in the model, and wait for the rows of a list.

| Head | Run | Result |
| --- | --- | --- |
| `b5c4b85143214783622bd6043578f410e9d4bf10` | these two programs, five times each | Green |
| the same | the faults of the marks | Each red as in the table, and `marks_portions` without a fault green |
| `d749caff`, **Windows** | 22 programs | 20 green, `fs_watch` with all its rows among them. `marks_portions` red only at the old count, and `cloud_files` for causes that are known and not of this packet |
| the same, **Windows** | faults 1-23 | Each red as in the table, where the run got that far: 9, 19, 22 and 23 ran out of time after their first red rows. `marks_portions` was red there without a fault too, at the old count. `culling_question_ui` took 75 s, and as before the packet 75 s |
| `bbb209a1d0878804aaa3283032524ac4a80a2f31` | 13 programs: watcher, recovery, folder listing and marks | 12 green. `fs_watch` red only in the new `aMarkDuringALookKeepsTheDecodedPhotos`, see below |
| the same | faults 14-18, 21, 24, 25, and the tests of 19 and 22 that had run out of time | Each red as in the table. Of 25 only the watcher's own row counts, and of 26 nothing, because of that test |

- **`aMarkDuringALookKeepsTheDecodedPhotos` never got to its mark.** It opened one photo and waited for two decoded ones. The second one never came, in three times the time it had. Now the test opens both photos, and waits for the watcher's first look before it decodes, as the other tests of that cache do. Lesson: a test makes the state that it starts from itself, and doesn't wait for the app to get there by looking ahead.
- `fs_watch` took 176 s there and has 180. About 60 s of that were the two red rows, because Qt waits three times as long before it gives up. With the corrected test it takes 120 s.

**On `623a5916fc1112d403b62a4f8892f6b216cfa321`, Linux:** `fs_watch` is green with all its rows. Faults 25 and 26 are red in exactly the rows of the table: no decoded photo was left.

**Not finished on Windows:** the run on `7176763f` compiled there, and the connection to the machine broke during `fs_watch`, the first program. Until then the other new tests of the third review were green, and the one that is corrected since was red for the same reason as on Linux. The run is queued again, on `ea7c0551`: the watcher, recovery and marks programs, the faults and `fs_watch_cost`.

**The filter itself isn't faster on the Windows machine:** `culling_question_ui` takes the same 75 s with and without the packet, when it runs alone on a local drive. On Linux it was 50 s against 59 s. There the listing is a small part of the time, and each of the 4,000 `.xmp` files still has a request of its own. What the packet brings is that the reading gets to its end beside a busy folder, and fewer listings on a slow drive. The next step for speed is many `.xmp` files in one request.

`theQuestionInALargeFolder` was red at the base: 9,664 of 19,900 rows after 120 s, with the marks still being read. Here it is green. That is one run each, and the machine wasn't equally busy. A green run doesn't print its times, so the 164 s are those of the whole program.

The programs: `marks_portions`, `culling_controller`, `culling_ui`, `culling_large_ui`, `culling_pairs_ui`, `culling_question_ui`, `mark_filter`, `mark_filter_ui`, `sidecar_write`, `sidecar_move`, `sidecar_tiles_ui`, `sidecar_default_ui`, `kept_marks`, `kept_marks_ui`, `asset_group`, `fs_watch_budget`, `fs_watch`, `folder_grid`, `diagnostics`, `path_writes`, `rating_badge_ui`, `shown_file_identity`, `shown_file_identity_ui`, `batch26_join`, `batch27_join`, `meta_roles`, `recovery_ux`, `input_layout_ui`, `xmp_engine`.

Fault run: one build, and each `marks_portions_fault_<n>` or `fs_watch_fault_<n>` switches one fault on.

| n | Fault | Red |
| --- | --- | --- |
| 1 | each portion lists | `aFolderIsListedOnce` (all three), `whatChangesBetweenTwoPortionsIsSeen` (nothing), `aReadingGoesOnAfterAChange` (both) |
| 2 | a write of this app doesn't end the listing | `whatChangesBetweenTwoPortionsIsSeen` (this app writes) |
| 3 | `sidecarsChanged()` doesn't end it | `theWatcherIsHeardDuringThePass` (spelled in another way). **Green on Windows**, where the photo's own look finds that spelling too |
| 4 | a sidecar that is gone isn't noticed | `whatChangesBetweenTwoPortionsIsSeen` (a sidecar goes) |
| 5 | a portion that nobody waits for goes on | `aPortionThatNobodyWaitsForEnds` |
| 6 | single reads don't use the pass's listing | `aFolderIsListedOnce` (all three, second count), `aPassIsAboutItsOwnFolder`, `aStrictReaderListsTheFolderItself`, `aReadingGoesOnAfterAChange` (both) |
| 7 | a write goes by the listing | `onlyAPassGoesByTheListing` |
| 8 | a pass looks at each photo | `onlyAPassGoesByTheListing` |
| 9 | `changed()` does nothing | `whatChangesBetweenTwoPortionsIsSeen` (the pass hears of it), `whatCameBeforeTheWatcherIsFound`, `aReadingGoesOnAfterAChange`; on Linux also `theWatcherIsHeardDuringThePass` (spelled in another way) |
| 10 | the folder of a listing isn't compared | `whatChangesBetweenTwoPortionsIsSeen` (another folder) |
| 11 | the pass serves single reads in every folder | `aPassIsAboutItsOwnFolder` |
| 12 | a strict read goes by an earlier listing, as at `1df10171` | `aFolderIsListedOnce` (10 of them rejected), `aSecondRawFileKeepsThePhotoWhereItIs`, `aStrictReaderListsTheFolderItself` |
| 13 | `watchBegan()` does nothing | `whatCameBeforeTheWatcherIsFound` |
| 14 | each look at a large folder is reported | `aLargeFolderIsToldOfOnlyWhenItChanges` |
| 15 | an event in the folder above leads to a whole look | `aBusyFolderAboveLeavesALargeOneAlone` |
| 16 | the checksum has only the names | `theChecksumSeesWhatTwoLooksWouldSee` (size; time; another file), `aLargeFolderIsToldOfOnlyWhenItChanges`, `aLookSaysOnlyWhatItKnows` |
| 17 | after an event above, nobody asks whether the folder is the same | `aLargeFolderThatMovesIsFoundAtOnce` (moved away, replaced, back again). The system tells of the other two itself |
| 18 | a strict read takes what the pass remembers | `aMarkThatChangedJustBeforeTheReportDecides`, `aFolderIsListedOnce` |
| 19 | a reading starts from the beginning after a report | `aReadingGoesOnAfterAChange`, `aChangeDoesntHoldUpTheFilter` |
| 20 | nothing is remembered of the sidecars | `aReadingGoesOnAfterAChange` (the count: 11 reads) |
| 21 | a look that was cut short forgets what it compares with | `aLookSaysOnlyWhatItKnows` |
| 22 | no second look | `aReadingGoesOnAfterAChange`, `aChangeDoesntHoldUpTheFilter`. Not `aMarkThatChangedJustBeforeTheReportDecides`, as this table said before it had been run: the strict read shows its answer in the grid, too. That test is for 18 |
| 23 | the headers wait for the second look | `aChangeDoesntHoldUpTheFilter`, `aReadingGoesOnAfterAChange` (the count: 8 reads) |
| 24 | every look that isn't whole waits ten times its time | `theWaitForTheNextLook`, `aFolderThatIsAwayIsLookedAtAgainSoon` (both) |
| 25 | the look after one that was cut short always counts as changed | `aCompleteLookIsComparedWithTheLastOne` (something was written during a look), `aMarkDuringALookKeepsTheDecodedPhotos` (both) |
| 26 | what may have changed isn't settled by a whole look | `aMarkDuringALookKeepsTheDecodedPhotos` (the next look comes before it is told) |

19 and 22 ran out of time at first, after `aReadingGoesOnAfterAChange` and the first row of `aChangeDoesntHoldUpTheFilter`. The rest has entries of its own now, and was seen red. `culling_question_ui` was green there too, in 50 s. `culling_question_ui_before` only measures: 59 s. The call in `folderChanged()` has no fault of its own, because a new pass follows within 300 ms.

New for the third review, in `fs_watch`: the four tests from `theWaitForTheNextLook` to `aMarkDuringALookKeepsTheDecodedPhotos`. The look at a folder that is away takes 3 s there through a hook, on both systems.

New for the large folder: `aReadingGoesOnAfterAChange`, `aChangeDoesntHoldUpTheFilter` and `aMarkThatChangedJustBeforeTheReportDecides` in `marks_portions`, and in `fs_watch` the six tests from `theChecksumSeesWhatTwoLooksWouldSee` to `aBusyFolderAboveLeavesALargeOneAlone`. The last one makes 20 files in the folder above while the marks are read, and counts the looks; it has no limit of time. In these tests a look takes three files instead of 20,000.

## Grant check

`CMakeLists.txt` (one include line), `cmake/MarksPortionsTests.cmake`, `docs/handoff/MARKS-PORTIONS-HANDOFF.md`, `src/app/culling_controller.cpp`, `src/app/culling_controller.hpp`, `src/app/viewer_controller.cpp` (one line, for the third point of the review), `src/app/sidecar_service.cpp`, `src/app/sidecar_service.hpp`, `src/worker/sidecar_protocol.hpp`, `src/worker/sidecar_server.hpp`, `tests/marks_portions_tests.cpp`. Granted later, for the large folder: `src/app/fs_monitor.hpp`, `src/app/fs_revision.hpp`, `tests/fs_watch_tests.cpp`, the test that was red in `tests/mark_filter_ui_tests.cpp`, and in `viewer_controller.cpp` the lines that take the watcher's reports. The grant says `src/app/*watch*`; the watcher is in those two headers. No shared header. `theQuestionInALargeFolder` isn't changed.

## Decisions taken

1. **The helper keeps its own listing** instead of getting names from the grid. The grid's list leaves `.xmp` files out, and the watcher's list ends at about 20,000 files.
2. **The pass lives as long as its folder is open,** not only until the last portion. So the rows need no listing of their own afterwards. The helper still ends after 30 s without work, and its listing with it.
3. **Each notice of the watcher ends the listing,** also when only the content of a file changed. That costs a listing now and then, and no case has to be told apart.
4. **The portions stay as large as they were.** Smaller ones would let a row that is scrolled into sight get its stars sooner, and would mean more listings while somebody writes many `.xmp` files.
5. **A listing that a single read or a second look made** doesn't say what kind each file is. Later portions that use it look at the files as before.
6. **A strict read also lists for photos that seem to have no sidecar.** It costs one listing for each question and each confirmation, and finds a sidecar that is spelled in another way. The check of kept marks doesn't, because it runs at the start and mostly finds nothing.
7. **The watcher's first look ends the listing** instead of being waited for. Waiting would hold up the marks of a slow drive.
8. `Options::listingMs` (2 s, as before) is there so that the tests needn't let time pass. `noteForTesting` in the helper is null in the app.

9. **A real change in a large folder is told twice,** once at once and once with the next quiet look. What is written while the first one is told could otherwise be missed, because the checksum is made only when nothing else says that the folder has changed. So no checksum is made while photos are being copied into the folder.
10. **The checksum of the first look is made after the look is told.** Nobody waits for it then. A file that is rewritten in place between the listing and that moment isn't noticed, as in a smaller folder between its listing and the first look.
11. **After a slow look at a folder that is too large for one, the next waits ten times as long as it took,** at most five minutes. Events come through meanwhile. A folder that is away, or whose listing broke off, isn't meant.
12. **What changed in a row that was read already shows last,** after what nobody has read. Before, the reading began at the current photo each time. Whatever decides about files reads the marks itself, strictly, and doesn't depend on that.

## Open questions for the lead

None that holds this up. Two things that are left: many `.xmp` files in one request to the helper, if the measurement says so; and sorting a folder by rating after the helper's listing was given up, which lists every two seconds only in a folder without a pass.

## Unverified

- On Windows: the corrected tests, the faults 24 to 26, and every program but `fs_watch` with the code for the third review.
- A real network drive, a drive whose file numbers don't last, and one that can't list the numbers with the names.
- No test shows that the check of kept marks passes `strict`, that the viewer calls `watchBegan()`, that looks come more rarely on a slow drive, or what happens when a folder goes from above the limit to below it.
