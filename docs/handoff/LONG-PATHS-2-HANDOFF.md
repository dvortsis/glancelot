# LONG-PATHS handoff, part 2: very long paths, and reading and copying out of folders that end in a dot or a space

- **Branch:** `claude/long-paths-2`
- **PR:** [dvortsis/glancelot#114](https://github.com/dvortsis/glancelot/pull/114)
- **Exact base:** `main` at `e252d4f1f785ff877b306c9a6a729c793e884b06` plus `lead/integrate-16` at `456c18783cea1eeed451c55f80cd7fab02bb67b4` (PR 106 and the dialog frame), which is merged in and wasn't on `main` yet
- **Code tip:** `32b71e20`. **Neither it nor the merge below it has been compiled or tested.** The last tests ran at `42855b72`, before batch 16. See "Still to run"
- **Review:** the first round reviewed `53324f9c` and asked for changes ([review](https://github.com/dvortsis/glancelot/blob/claude/review-long-paths-2/docs/verification/LONG-PATHS-2-REVIEW.md)). Everything since, without what the two merges brought:
  - `git diff 53324f9c af0f7e7f`: the answer to that round
  - `git show --remerge-diff 34b7b811`: how the conflicts with batch 16 were solved. The merge of batch 15 (`42855b72`) had none
  - `git diff 34b7b811 32b71e20`: what batch 15 and 16 made necessary
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022, long path setting of the system on (read, never changed)

## What changed

- **Photos at very long paths open like any other**, up to the 32,000 characters Windows allows a program's arguments: image, thumbnails, details, animation, RAW preview, folder list, tree and navigation. `systemPath()` gives the `\\?\` form from 240 characters on. As before it goes into the system call only.
- **One path is still too long:** the decoder can't be started with it. The status says "The path of this photo is too long. Shorten the name of a folder above it, then open it again." It used to say that a part of the app is missing.
- **That reason stays on screen.** A second try after a late first look at the folder failed without a word, and the decoder's deadline replaced the reason with "timed out" after 15 seconds. Read from the code, not run: the same happened with a missing decoder. The second try now ends at once.
- **Photos in a folder whose name ends in a dot or a space open without a neighbour too.** The decoder's check for changes used Qt, which found no such file. `fileStamp()` in `shared_file_read.hpp` asks the opened file instead.
- **Such folders, and paths of 260 characters or more, are watched by looking every two seconds.** Qt can't watch them. That isn't reported as a fault.
- **Copying single files out of such a folder works.** The confirmed file is opened once and must have the volume, file number, size and time that the confirmation recorded; the copy reads from that open file. Otherwise it stops with "Changed: it isn't the file you confirmed."
- **Commands that change files stay closed, by default.** Reading uses the wide probe (`detail::readTarget`), commands the narrow one (`snapshotTarget`). On top of that rename, move and delete refuse 260 characters or more, each with its reason. Rename also refuses a new name that would make the path that long, in the dialog while typing and again when it is confirmed.
- **A folder that holds such a path isn't deleted** either. The message names the first one inside. The look goes through the whole folder, whatever its size, and measures with the real name where a short 8.3 name was given. A folder that can't be read to the end is refused with "Not everything in it could be checked". Right before the delete, on the worker, the folder is looked through again.
- **After the review of this part:** copying out of a folder ending in a dot works on a network share too. A locked file is reported as one that can't be opened, not as changed. A move out of such a folder is refused with the hint that copying works, when it does.
- **The operation journal knows these photos too.** A copy out of a dot or space folder, or from a very long path, is recorded with the identity of the photo itself, never the neighbour's. After a crash, recovery only looks at the original. A new folder at a very long path is recorded with its identity.
- **One name the journal doesn't take stops only itself.** With PR 106, a file such as `b.png.` beside `b.png` in a copied folder would have had the journal refuse the whole batch, and nothing after it would have been copied. Such a file is now left out of the batch and refused by itself. Found by reading.
- **Sorting by date taken and by dimensions works for these photos.** `unchanged()` and `remoteNow()` in `metadata_keys.cpp` use `systemPath()`. `remoteNow()` keeps a photo whose content is only in the cloud from being fetched for a sort.
- **After the review of part 1:** `path_writes_tests` knows `QImageWriter`, the shell's move, copy, rename and new-item calls and the C library's `_w` calls, and sees where an indented function ends. No place in the sources was new to it. New rows check the folder scan, the companion lookup, the watcher's snapshot and `openSharedRead` beside a neighbour.

## Lines in files of other tracks

- `copy_move_service.cpp` (PR 106): two includes, `isPlanned()`, one line in `winPath()`, the guard in `buildTransferPlan`, the block for such an item in the statistics loop of `startBatch`, `readTarget` in `intentFor` and `identityAt`, one line in `recordAhead`, and `plannedFile`, `confirmed` and `proven` in `processItem`.
- `mutation_service.cpp` (PR 106), besides the refusals for rename: `readTarget` in `journalSnapshot`, and its include.
- `metadata_keys.cpp` (PR 105): three calls and one include.
- `navigation.cpp` (PR 105): one line, `needsOtherForm` for `ambiguousName`.

The other new code of PR 106 was read for paths that reach Windows without the `\\?\` form. `copy_safety`, the sweep and recovery build that form themselves (`winPath`, `nativePath`). Recovery's `look()` hands it to `snapshotTarget`, which takes it as it is.

## Decisions taken

- **Refused at 260, not at the length where each call stops.** One limit can be explained and checked in one place.
- **Copy out only when confirmed as a plan, as a file, and not over an existing one.** Paste in the app always makes such a plan, so it works. Folders, links, files without a file number, and a copy started without a plan stay refused in dot and space folders.
- **Each chosen folder has its own count of up to 100,000 entries,** and only the count stops there. The look for long paths goes on to the end. It keeps one open listing per level, so its memory doesn't grow with the folder, and it checks for a cancel at every entry (read, not tested: only a cancel before the look and between items has a test). The alternative, refusing at the limit, would refuse large ordinary folders.
- **No change to the contract for "can't be checked completely".** The reason stays `UnsupportedPath`; the message tells the cases apart. Only comments in `include/glancelot/file_operations.hpp` changed.
- **Only what leads elsewhere, such as a symbolic link or a junction, is left out of the look.** Other folders with a reparse mark, such as a cloud service can set, are looked into, chosen or inside. If they can't be listed, the item is refused.
- **If the real name of a folder can't be found out** and its path has a `~`, it is refused. Without a `~` there is no short name in it, and the path is used as given.
- **On Linux** an unreadable subfolder still only makes the count incomplete, because no path is too long for the Trash there.
- **Files with such a name are recorded one at a time,** not in the batch ahead of the copy. `QFileInfo`, which that batch asks, would describe the neighbour. The cost is one more write to the journal for each photo copied out of such a folder.
- **No fallback** when the identity can't be proven: refused, nothing written.
- **RAW previews in dot and space folders search only the first 128 MB.** Qt can't map a file that was opened through a handle.
- **No `longPathAware` manifest,** as in part 1.
- **The journal's test of a new folder follows the limit for paths.** A folder whose whole path has 259 characters is made and recorded with its identity. Below a path of 300 characters it is refused with the reason, and the journal has nothing about it (`aNewFolderAtTheLongestPath`, `aNewFolderAtALongPath`, both on Windows only). The older mutations of the journal's look at a folder behind 260 characters can't turn these red any more.

## Files changed (grant check)

```
$ git diff --name-only 456c1878..HEAD
cmake/LongPathsTests.cmake
docs/handoff/LONG-PATHS-2-HANDOFF.md
include/glancelot/file_operations.hpp
src/app/animation_controller.cpp
src/app/asset_group.cpp
src/app/copy_move_service.cpp
src/app/file_operation_service.cpp
src/app/folder_tree_model.cpp
src/app/fs_monitor.hpp
src/app/fs_revision.hpp
src/app/metadata_keys.cpp
src/app/metadata_parser.cpp
src/app/mutation_service.cpp
src/app/numbered_name.cpp
src/app/raw_preview.cpp
src/app/selection_export_service.cpp
src/app/shared_file_read.hpp
src/app/viewer_controller.cpp
src/core/file_operations.cpp
src/core/navigation.cpp
src/core/read_target.hpp
src/core/selection_export.cpp
src/core/system_path.hpp
src/worker/main.cpp
tests/distinct_names_tests.cpp
tests/file_operations_tests.cpp
tests/long_paths_journal_tests.cpp
tests/long_paths_tests.cpp
tests/long_paths_ui_tests.cpp
tests/path_writes_tests.cpp
tests/system_path_test_support.hpp
translations/glancelot_en_XA.ts
ui/DeleteFlow.qml
ui/TransferFlow.qml
```

All of these are granted by the lead, the two lines in `processError` of `viewer_controller.cpp` the six files that use the helper only to read, and the two functions in `metadata_keys.cpp` among them.

## Fail-before evidence

`long_paths_tests`, with one part switched off at a time:

| Switched off | Failing tests |
| --- | --- |
| Nothing | none |
| The form for long paths | `reading` (12 rows), `openingTheLongestPath`, `watching` (2), `copyingOut(300)`, `refused` (3) |
| The narrow probe, the limit of 260, `fileStamp`, the identity check, and the text for the longest path | `opening` (dot; dot, neighbour; dot, 300), `openingTheLongestPath`, `watching(300)`, `copyingOutAChangedFile`, `refused` (3), `folderWithALongPathInside` |
| Leaving unwatchable paths out of the watcher, and the form of each entry in the folder list | `watching(300)`, `watching(dot)` |
| The form in the folder scan (`directory_scan.hpp`) | `ownContent(dot)` |
| The form in the companion lookup (`asset_group.cpp`) | `ownContent(dot)` |
| The form in the watcher's probe (`fs_revision.hpp`) | 16 rows, among them `ownContent` (all 3), `reading` (6), `watching` (3) |
| The form for an entry's own ending in a snapshot | `ownContent(only a file in it)`, `reading` (short folder, 260 and 300) |
| The early return in `openSharedRead` | `openingAMissingPhoto(dot)` |
| Ending the second try to start the decoder | `openingTheLongestPath`, with "Opening this photo timed out" |

After the review, again one part at a time. The first rows are `long_paths_tests`, the last four `long_paths_ui_tests`:

| Switched off | Failing tests |
| --- | --- |
| Going on after the counted entries | `folderWithMoreThanIsCounted`, `folderThatCantBeRead`, `longPathMadeAfterTheConfirmation` |
| Refusing what can't be read | `folderThatCantBeRead` |
| The second look before the delete | `folderThatCantBeRead`, `longPathMadeAfterTheConfirmation`, `shortNameOfALongFolder` |
| The real name instead of the short one | `shortNameOfALongFolder` |
| Looking into marked folders that aren't links: inside; chosen | `markedFolder(other mark)`, each time |
| Rename: the old path; the new path | `refused` (3); `renamingToALongPath` |
| Copy out: volume and file number | `copyingOutAChangedFile(another file of the same size and time, before it is opened)` |
| Copy out: the state read at the start | `copyingOutAChangedFile(after the first look, with the same size and time)` |
| Copy out: the exception in the folder branch | `copyingOutBesideAFolderOfThatName` |
| Copy out: no folders and links; no own name with such an ending | `copyingOutWhatIsRefused`, for the folder; for the name |
| `winPath()` for a share | `copyingOutOfAShare` (2) |
| The reason for a locked file | `copyingOutALockedFile` |
| `navigation.cpp`: ordinary form for the entries | `reading` (10) |
| `folder_tree_model.cpp` | `treeRowOfAnUnlistedFolder` |
| `viewer_controller.cpp`: saved photo; saved folder; tab | `goingBack` (300, dot); `goingBack` (both, photo gone); `goingBack(dot)` |
| `asset_group.cpp`: the wide probe | `companionsAndTakenNames` |
| `selection_export.cpp`; `selection_export_service.cpp` (2) | `exportingAList`, each time |
| `numbered_name.cpp` | `companionsAndTakenNames` |
| The text for "not everything could be checked" | `deleting` |
| The text for "copy it instead" | `moving` |
| Rename: the old path; the new path | `renaming`, each time |

In `file_operations_tests`, with one count shared by all chosen items: "FAIL: each folder is counted with its own limit".

In `path_writes_tests`, without either of the two new rules for indented functions, all 25 rows of `sees` fail.

`opening` with a space passes without `fileStamp`: Windows drops only a dot in the middle of a path. The row stays as a guard. Switching off the form of each entry in the folder list alone isn't caught by a test of its own. The rows with a space in `ownContent` and `openingAMissingPhoto` are guards too, except for the probe.

The assertions that came with batch 16 have no such run yet; the table under "Still to run" says what to switch off.

## Still to run

No build or test runs on the user's PC any more. All of this needs Windows, because the limits exist only there; on Linux the new tests are skipped, and a build shows only that the shared code compiles.

- Build everything: the merge of batch 16 and `32b71e20` were never compiled.
- New: `long_paths_journal`, and `sortingByContent` in `long_paths`.
- Again: `long_paths`, `long_paths_ui`, `distinct_names`, `handed_paths`, `path_writes`, `file_operations`, `file_operation_service`, `mutation`, `copy_move`, `copy_safety`, `operation_journal`, `operation_journal_service`, `asset_group`, `selection_export`, `meta_roles`, `navigation`, `directory_listing`, `folder_tree`, `dialog_frame_ui`, `command_handlers_ui`, `translation_coverage_ui`, `contract_headers`.
- `path_writes` compares its list with the sources. Both sides of the merge changed that list, and it was only checked by reading.
- `long_paths_journal` starts itself again for every step of a copy. How long it takes isn't measured; its limit is 300 seconds.

Fail-before runs, one change at a time:

| Switch off | Must fail |
| --- | --- |
| `recordAhead`: the line with `name_guard::ambiguous` | `aRefusedNameLeavesTheRest` |
| `intentFor`: `snapshotTarget` for `readTarget` | `aCopyKilledAtAnyStep(long)` |
| Statistics loop: the line with `sourcePathBytes` | `aCopyKilledAtAnyStep` (dot; dot, neighbour) |
| `journalSnapshot`: `snapshotTarget` for `readTarget` | `aNewFolderAtALongPath` |
| `buildTransferPlan`: the check for a missing file number | `aPhotoWithoutAFileNumber` |
| `unchanged()`: the plain path in both calls | `sortingByContent` (3) |
| `remoteNow()`: the plain path | `sortingByContent` (3) |

No test tells the two calls in `unchanged()` apart: on NTFS the first one answers. `theOriginalGoesAfterTheCrash` checks recovery as PR 106 brought it. To see it fail, let `look()` in `operation_journal_reconcile.cpp` ask by the plain path.

## Results

At `42855b72`, with batch 15 and before batch 16:

```
$ long_paths_tests
Totals: 66 passed, 0 failed, 0 skipped, 0 blacklisted

$ ctest -R '^(file_operations|file_operation_service|mutation|copy_move|copy_safety|selection_export|operation_journal|handed_paths|distinct_names|path_writes)$'
100% tests passed out of 10

$ ctest -R '^(asset_group|folder_tree|navigation|directory_listing|directory_model|metadata|meta_roles|animation|gif_clear_pixels|decode_client|thumbnails)$'
100% tests passed out of 11

$ ctest -R '^(long_paths_ui|command_handlers_ui|translation_coverage_ui|failed_open_ui|contract_headers)$'
100% tests passed out of 5
```

The runs with a part switched off were made before that merge.

Before the review, at `7883fc13`, and not repeated since: `decode_tier`, `late_baseline`, `fs_watch`, `recovery`, `tabs_recovery`, `format`, `reader_limits`, `literal_text_ui` and `tab_file_name_ui` passed. The review ran `asset_group_ui` (70 passed) at `53324f9c`.

## Failure and cancellation cases covered

A file changed between the confirmation and the copy, before and while it is opened; the neighbour's file with the same name and size; a photo that is gone while its neighbour is there; each changing command at 260, 300 and 1,000 characters; a folder with a long path inside, also beyond the counted entries, made after the confirmation, or behind a short name; a subfolder that can't be read; a locked file; a photo swapped for another of the same size and time; a path too long for the decoder. Written, not run yet: a copy killed at every step, with and without a neighbour and at a very long path; the original gone after the crash; a photo without a file number. The delete tests use a trash that only counts. No test puts a file into the Recycle Bin.

## Unverified

- Everything under "Still to run".
- Linux and the hosted Windows job: every commit has `[skip ci]`. The full suite, `folder_grid` and `fs_watch_budget` didn't run.
- A share on another machine. The test uses the administrative share of the same PC and is skipped where that can't be reached.
- Copying a symbolic link out of a dot or space folder: this account may not make one, so that row of `copyingOutWhatIsRefused` had nothing to try.
- Real folders of a cloud service. The test sets a mark that no driver on the PC knows.
- A PC whose long path setting is off.

## Limits

- Open in terminal, the export destination, paste and new folder at very long paths behave as before.
- Renaming a folder can make the path of something inside it 260 characters or more. That isn't checked. The reason was that the rename ran on the interface's own thread; since PR 106 it runs on a worker, so a check is possible, but it isn't part of this change.
- A photo at 257 characters whose sidecar is at 261 is moved or deleted without the sidecar. The dialog reports the sidecar as refused.
- Something made in a folder during the short time between the second look and the delete isn't seen.

## Open questions for the lead

None.

## For the next merges

- When batch 16 is on `main`, merge `main`. It should bring nothing new here.
- `guard` measured against `main` counts batch 16 as part of this PR until then, and reports it as too large.
