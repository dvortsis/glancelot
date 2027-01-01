# SHOWN-FILE-IDENTITY review, second round

- **Reviewed:** `a15112763aca5c733c7076a359cf1765c2a6cef7` (PR 162). Closely: `git diff 9c725345 a1511276`. The rest of the packet (base `7bf51f3e1c87f1949477334fb7d0fccbc740f58a`) as far as needed
- **First round:** `docs/verification/SHOWN-FILE-IDENTITY-REVIEW.md` on `claude/review-shown`
- **Method:** by reading only. Nothing was built or run
- **Verdict:** CHANGES REQUIRED. Two small points block

What was asked for: a command names the file that was shown. If the name belongs to another one by now, it's refused.

## The first round

R1 to R4 and N1 to N6 are fixed in the code. The record of a tile now belongs to its picture, a followed name needs a number that lasts, and FAT under Linux has its own rule.

## Blocking

**B1. A new test expects what the model no longer does** (`tests/shown_file_identity_tests.cpp:507-509`). `theListingSaysWhichFilesItFound` ends in the empty folder `to` and expects `!grid.seenFiles().isValid()`. `scan()` now makes a `RowRecord` for every folder that it can list, `apply()` keeps it (`directory_entry_model.cpp:592`), and `seenFiles()` returns nothing only without a record (line 991). So the last check fails on every run.

- Needed: check that the record knows none of the earlier files, or have an empty listing give no record.

**B2. A delete plan can't be stopped while it collects the records** (`src/app/file_operation_service.cpp:253`). The loop calls `seen.find()` for every file without a look at `cancel`. Since this round, `find()` may open the file (`row_record.hpp`, `look()`). With many files on a slow drive the loop goes on after Cancel. The pool has two threads, one of them meant to stay free for an execution (line 381), so two stopped plans in this loop hold up a delete that was confirmed.

- Needed: a check in the loop, as in `buildTransferPlan` and the export. A test whose `SeenFiles` function requests the stop at its first call and counts the calls.

## Not blocking

- **N1. Record and rows from one listing.** `apply()` always takes `listing.record`. `publishRows()` keeps the earlier rows if the folder has more than 100,000 entries and rows are on screen. Take the record only together with its rows.
- **N2. Two answers for one path.** `pictureRead()` keeps the one that arrives first. Two thumbnail processes can read one photo in two sizes at the same time, and the later reading can arrive first. Its comment says that a picture is never older than its record, and that doesn't hold then. It needs a grid in its own window beside the filmstrip. If a second answer names another file, the tile should count as another file until the next epoch.
- **N3. A picture that stays behind.** If a listing finds another file than the one a tile's picture was read from, and the watcher reports no change because its first look came later, the tile keeps its picture, and each try in the grid is refused until F5. "Check it, then try again" doesn't help there. Ask for new pictures when a new listing disagrees with one in `pictures`. That is a comparison of the tiles that had a picture, not of all rows.
- **N4. Looking at every file of a large folder.** Above roughly 35,000 to 50,000 rows, depending on the length of the path, no file was opened for the listing before. Now `fill()` opens all of them, outside the `IoScheduler`, and each new listing starts it again. A folder that is too large for the watcher to compare is listed again at each look, every 30 seconds at the longest. On a network drive one pass can take longer than that, so the work never ends. Image tiles have the record of their picture, and a command looks at its own rows first, so little depends on `fill()`. Leave it out, or run it once per folder and at low priority.
- **N5. Joining the comparison.** The four helpers have the same words as in `compare_follow.cpp` at `ec40a057`, but they won't get the same input. The watcher's reports now carry the numbers as told. Example: told 1 and 2, really 11 and 12, then exchanged to 12 and 11. The watcher compares 11 and 12 with 12 and 11 and sees the exchange. The comparison would compare 1 and 2 with 12 and 11, find only new numbers, and call both photos unchanged. Deleting one copy of the helpers isn't enough: the report has to say whether the numbers count. `follow()` there also accepts another creation time without asking whether the numbers last, which `renamedItem` now does. Please correct "Joining the comparison" in the handoff.
- **N6. Table and code differ.** For FAT and exFAT under Linux the handoff says that the same file needs equal size and modified time. `matchSeen` takes an equal number and creation time as the same file, edited or not, and the test row "edited" wants that. The code is reasonable, because Linux keeps such a number as long as it knows the file. Correct the table, also for network shares.
- **N7. After a failed reload.** The record then comes from the grid or the folder's last look. `observedFile` has the photo's own look, also in a folder that is too large for the other one. Take it at the moment of the message, so that the message and the record mean the same file.
- **N8. The shipped line isn't tested.** No test notices if `followPictures` is missing in `app/main.cpp`, because the window of the UI tests has its own picture provider.
- **N9. One number that stays.** If a single file keeps its number, all numbers of the folder count (`numbersChange`). On a drive that changes only some of them, the folder's pictures are made again at each look. That is the safe side. It needs a try on real drives.

## Checked, no finding

- **Tile and record.** Played through with a swap at each step: listed again, another order, hidden and shown, filter on and off, scrolled out and in, another size, edited in place. Apart from N1 to N3 the tile's record is that of its picture or older, so a doubt ends in a refusal. The thumbnail cache is in memory only and is emptied with each epoch. There is none on disk. While an epoch's new picture is on its way, the tile is empty and doesn't show the old one.
- **`RowRecord`.** Each look is under the lock and no file is opened while it is held. Names and index never change after construction. A command keeps its record when the listing is replaced. Rows are found by path, so an order or a filter can't shift them.
- **Following.** Selection, cursor and open photo go to a new name only with an equal number and creation time, or on Windows with an equal number that lasts, size and modified time.
- **The watcher.** A change of size, time, creation or change time always gets through. So does an exchange of two numbers. On drives whose numbers all change at each look, the open photo isn't read again.
- **`seenFiles(others)`.** The picture on screen comes first, then the grid, then the folder's last look. The earlier sources are the older ones, so a disagreement ends in a refusal. After a failed reload the message stays on the photo for as long as the command means the new file.
- **Marked files on Windows.** The mark alone is accepted only with the same lasting number and creation time, and not if it leads elsewhere.
- **Planners.** One pass each. The second plan of a copy always has fewer files than the first one, whatever the spelling.
- No compile error found for GCC or MSVC. No fixed sleep and no deadline under 10 s. No file outside the packet's list. `pr_guard.py` passes.

## Simpler, as advice

1. A tile with a picture goes by the file of that picture, as now.
2. A row without one goes by the size and modified time that the listing has already read with the names.
3. Then `RowRecord`, `fill()`, its thread pool and file access inside `find()` aren't needed, and B2, N1 and N4 go with them.
4. The price: a file without a picture that was edited is refused until the folder is listed again, usually within seconds.
5. Companions are such files too, so try it first with sidecars that other programs write.

## Unverified

- Everything that needs a build or a run. Please run `fs_watch`, `fs_watch_budget`, `folder_grid`, `perf_enum` and `thumbnails` besides the two new ones
- `Q_DECLARE_METATYPE(glancelot::SeenFile)` stands after `file_grid_wiring.hpp`, which connects a signal with that type. It should compile, because such bodies are made at the end of the file. Qt 6 doesn't need the line
- Marked files with real sync programs, FAT, exFAT, network drives, and the time for 20,000 files
