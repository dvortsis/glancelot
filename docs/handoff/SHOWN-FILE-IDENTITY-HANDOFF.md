# SHOWN-FILE-IDENTITY handoff: a file command names the file that was shown

- **Branch:** `claude/shown-file-identity`, PR [dvortsis/glancelot#162](https://github.com/dvortsis/glancelot/pull/162) (draft), against `claude/file-safety-02`
- **Exact base:** `7bf51f3e1c87f1949477334fb7d0fccbc740f58a`, the tip of `claude/file-safety-02`
- **Code tip:** `a407bd3ccdbd63e6f7e98f27666309aea13e6e5d`, after the first review (`docs/verification/SHOWN-FILE-IDENTITY-REVIEW.md` on `claude/review-shown`). Later commits change only this document unless they say otherwise
- **State:** neither compiled nor tested yet. Two Linux runs are queued, and the Windows runs are planned. See "Tests"

## What a person sees

- A command names the file that was shown. If the name belongs to another one by now, that file is left alone and named in the question or the list: "It's another file by now, so it stays in place. Check it, then try again." The other files of the selection go on.
- An edited photo is still the same photo, for every command.
- On a drive that can't tell files apart, a photo whose size or modified time changed is named too: "It changed after it was shown here".
- The companions of a refused photo stay with it, unless another photo of the selection has them too.
- The export dialog counts what it leaves out, and the list after the export gives the reason for each.
- In the Both view, a command on the photo in the preview means the one that the preview shows, from either pane.
- If the photo on screen was replaced by something that can't be shown, the message says so, and from then on a command means the new file. So a second try works.
- The open photo is followed on Windows too when it takes a name that was just given up, and it isn't read again at every look on drives whose file numbers change by themselves.

## How it works

- **What is passed on.** `SeenFile` (`file_operations.hpp`) says which file was seen: volume, number, creation, change and modified time, size. `SeenFiles` (new, `seen_files.hpp`) finds it by path. `ViewerController::seenFiles()` and `DirectoryEntryModel::seenFiles()` hand it out, QML passes it on unread, and the services look the paths up on their workers.
- **The photo on screen.** The decoder says in its answer which file it read, if that file was the same before and after reading. Nothing looks at the path again. The protocol version goes from 3 to 4. `seenFiles(others)` answers for the photo on screen first. For every other file, and while there is no picture of the photo here, it goes by `others` (the grid's answer), then by the watcher's last look at the folder. So companions and a photo that failed to open have a record too.
- **The grid.** A tile's picture and its record belong together. The thumbnail's answer says which file it was read from (`ThumbnailService::pictureRead`), and the first such record of an epoch stays until the tiles ask for new pictures. A row without one goes by the listing.
- **The listing's record** (`src/app/row_record.hpp`) is by row number, about 80 bytes for a row, so a folder of 100,000 rows has all of them. It is handed over with the rows and filled on a worker while they are on screen. A command that comes earlier has its own rows looked at first, on a worker. `seenFiles()` shares the record, so 20,000 rows cost as much as one: no copy, and no look at a file on the UI thread. It is taken when the command begins, before any question. Cut and copy take it when they are pressed, not when the files are pasted.
- **The rule** is in one place, `src/core/same_file.hpp` (`matchSeen`), with what each system's numbers and times are worth:

| Volume | Another file | Same file |
|---|---|---|
| NTFS, ReFS | Another number. A different creation time alone proves nothing, because a name given up in the last 15 seconds hands it on. Then size and modified time decide | The same number and creation time, edited or not |
| Linux file systems | Another number, or the same number with another creation time, because numbers are given out again | The same number and creation time. Without a creation time, size and modified time must be equal too |
| FAT, exFAT on Windows | Another creation time. Otherwise size and modified time decide | Equal creation time, size and modified time |
| FAT, exFAT under Linux | Another creation time. Otherwise size and modified time decide, because the number is made up and the change time is the modified time | Equal creation time, size and modified time |
| FUSE, network shares | Size and modified time decide | Equal size and modified time |

  A file that became a folder or a link, or the reverse, is always another one. On Windows a file counts as a link as soon as a program marks it, as sync programs do. If it still holds its contents itself, and has the same number and creation time, it is the same file. A folder's own times say nothing, so they aren't compared.
- **Who checks.** `planDeletion`, `planTransfer`, `planRename` and the export each compare the snapshot they take anyway. That snapshot is checked again right before the change. Undo, the journal's format and recovery are unchanged.
- **Following the open photo.** `fs_watch::renamedItem` is what `renames()` and the grid's folder rename use. Volume, number and creation time must be equal. On Windows size and modified time will do instead of the creation time, but only where the numbers last.
- **Numbers that change by themselves.** Some drives give their files other numbers at each look. `fs_watch::withNumbersTold` keeps the earlier numbers then, and only if every file that stayed as it was has a number that no file had before. One that kept its number, or has the one of another file, and the numbers count.

## Changes to shared headers

All of them only add something. A caller that passes nothing gets what it got before.

- `file_operations.hpp`: `SeenFile`; `MutationTarget::born` and `changed`; `PlanRejection::AnotherFile` and `ChangedSinceSeen`; a last parameter of `planDeletion`
- `seen_files.hpp`: new
- `file_operation_service.hpp`, `copy_move_service.hpp`, `mutation_service.hpp`: a last parameter `seen` of `planScoped`, `planTransfer` and `planRename`
- `selection_export.hpp`: `ExportSkip::AnotherFile` and `ChangedSinceSeen`
- `viewer_controller.hpp`, `directory_entry_model.hpp`: `seenFiles()`; the model's `pictureRead()`
- `thumbnail_service.hpp`: the signal `pictureRead`, just before `ready`. The thumbnail worker's answer has one field more

## Without a record

A command that gets no record goes by the path, as before. The lead has the list of places.

Dragging files out and "Open with" don't exist yet. They can take `seenFiles()` with the paths and call `matchSeen` before they hand a file over. The pair commands are the choice of files in each question (`asset`), and it uses the same record.

## Joining the comparison (PRs 156 and 157)

Nothing of `compare_follow.*` is touched.

- **Commands on a pane:** the comparison hands out a `SeenFiles` whose function returns, for a pane's path, `fs_watch::seenFile(revision)` of the file that the pane has proven, and nothing for a pane without a proof. The commands take it as their `seen`.
- **One rule:** `sameContents`, `isFile`, `sameButNumber` and `numbersChange` are in `fs_watch::follow` (`src/app/fs_revision.hpp`) in the same words as in `compare_follow.cpp` at `ec40a057`. The one that lands second deletes its copy and uses the other.

## Files changed

`git diff --name-only 7bf51f3e <tip>`:

```text
CMakeLists.txt
app/main.cpp
cmake/ShownFileIdentityTests.cmake
docs/handoff/SHOWN-FILE-IDENTITY-HANDOFF.md
include/glancelot/copy_move_service.hpp
include/glancelot/directory_entry_model.hpp
include/glancelot/file_operation_service.hpp
include/glancelot/file_operations.hpp
include/glancelot/mutation_service.hpp
include/glancelot/seen_files.hpp
include/glancelot/selection_export.hpp
include/glancelot/thumbnail_service.hpp
include/glancelot/viewer_controller.hpp
src/app/copy_move_service.cpp
src/app/decode_cache.hpp
src/app/directory_entry_model.cpp
src/app/directory_scan.hpp
src/app/file_grid_wiring.hpp
src/app/file_operation_service.cpp
src/app/fs_monitor.hpp
src/app/fs_revision.hpp
src/app/fs_source_token.hpp
src/app/mutation_service.cpp
src/app/row_record.hpp
src/app/selection_export_service.cpp
src/app/selection_export_service.hpp
src/app/thumbnail_service.cpp
src/app/viewer_controller.cpp
src/core/file_operations.cpp
src/core/read_target.hpp
src/core/same_file.hpp
src/worker/decode_protocol.hpp
src/worker/main.cpp
tests/shown_file_identity_tests.cpp
tests/shown_file_identity_ui_tests.cpp
translations/glancelot_en_XA.ts
ui/DeleteFlow.qml
ui/ExportDialog.qml
ui/Main.qml
ui/RenameFlow.qml
ui/TransferFlow.qml
```

- `ui/Main.qml`, `viewer_controller.{cpp,hpp}`, `decode_cache.hpp` (one field), `thumbnail_service.{cpp,hpp}`, `app/main.cpp` (one line) and `src/worker/main.cpp` are shared with other open pull requests. The packet needs them, and the calls are kept thin.
- `CMakeLists.txt` has one include line.
- The interface gets texts and one caption. Nothing else in it changed, so no design skill was used. The test language's 13 entries were written by hand in its pattern.
- `docs/WORK-QUEUE.yaml` isn't touched. The lead adds the row.

## Tests

`shown_file_identity` and `shown_file_identity_ui` are new. All files are generated in a temporary folder, with a fake trash.

| Test | What it covers |
|---|---|
| `whatCountsAsTheSameFile` | The rule, for both systems, with lasting numbers, with those of FAT and with made-up ones |
| `aMark`, `aMarkOnWindows` | A file that a program marks, and one that leads elsewhere. The second one needs Windows |
| `whatTheDecoderSaysComesBackWhole` | Large numbers, and an answer with a missing or odd part |
| `theOthersGoOn` | Delete, copy, move and export, with nothing changed, another photo, one written anew, a folder, an edit, and without a record |
| `aRename` | The same for a rename |
| `companionsOfARefusedFile` | Its own and shared companions; each file is named once |
| `theLastLook`, `theLastLookOfARename` | The check right before the change |
| `theListingSaysWhichFilesItFound` | The grid's record, in the units of what it is compared with, also from a listing during which the folder changed |
| `aTileStandsForTheFileOfItsPicture` | The thumbnail's answer with the real decoder; the folder listed again, in another order, hidden and shown; a second size; a new epoch |
| `everyRowHasARecord` | A file that is gone during the listing, and 100,000 rows |
| `aCommandWhileTheListingLooks` | The rows are there, and their files haven't been looked at yet |
| `theViewerSaysWhichFileItRead` | The decoder's answer, with the real decoder; what counts for other files, and after a failed open |
| `theNewVersionCantBeShown` | Before and after the message |
| `oneItemUnderTwoNames`, `theShownPhotoTakesANameThatWasJustGivenUp` | Following a name that was just given up |
| `numbersThatChangeByThemselves` | The photo isn't read again. It is where numbers last, where one file kept its number, and where two were exchanged |
| `aNumberThatAnotherFileHadCounts` | The same rule look by look, and for the photo's own look |
| `shown_file_identity_ui`: `eachCommand` | Delete, copy, cut, rename and export from the photo and from the grid, through the shipped `Main.qml`, each with the same and with another photo |
| `shown_file_identity_ui`: `theOthersOfASelectionGoOn`, `anotherChoiceInTheSameQuestion` | A selection of three, and another choice of files while the question is open |
| `shown_file_identity_ui`: `thePreviewBesideTheGrid` | The Both view, after the folder was listed again |

**Runs.** Output follows when they have ended.

- Linux, targeted, on the code tip: queued
- Linux, with 58 deliberate faults (61 on Windows) and two controls: queued
- Windows, targeted and with the faults: planned, to be started by the lead

## Decisions taken

- **An optional parameter, not a new call.** Older callers and tests stay as they are.
- **The whole record is passed, not a list of identities.** A list would be built on the UI thread for every command.
- **Where only size and time can tell, a changed photo is refused.** Edited can't be told from replaced there. The sentence says so and asks to check.
- **The record goes with the picture, not the other way round.** The other choice was to have a tile ask for its picture again when its record changes. That costs a comparison of all rows after each listing, and new pictures for files that were only edited. Now a listing within an epoch costs nothing more. If a tile's picture is made again within the epoch, its record can be older than the picture. Then a command can be refused although the tile is new.
- **A picture from the thumbnail cache has no answer.** The cache is emptied with each epoch, so the first picture of the epoch has given the record already.
- **The listing's record has no budget of its own.** It is bounded by the 100,000 rows of a listing.
- **The companions of a refused photo stay.** They belong to the photo that was meant.
- **For the photo on screen, export goes by its picture,** also when the grid has it selected.
- **The protocol version is 4.** Any other open branch that changes the decoder's answers has to take the next free one.
- **An export leaves out another photo** as the other commands do, although it writes only its name.

## Known limits

- A program that saves a photo by writing a new file under the old name makes another file, until the folder has been looked at again.
- A companion that was replaced like that stays until the next look, and the question names it. Its photo goes on.

## Open questions for the lead

None.

## Not verified

- Everything: nothing has been compiled yet
- On Windows: names that were just given up, marked files, FAT and exFAT, network drives
- That the service passes over a cancelled selection in time, and a transfer of more than 100,000 items. No test does that
- The job that looks at a command's own rows first has no check of its own: the command looks at them itself if the job is late
- `fs_watch_budget` and `folder_grid`, which need the quiet machine
- Real drives whose numbers change by themselves. The tests use a hook
- How long a command with 20,000 selected files takes
