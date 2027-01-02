# SHOWN-FILE-IDENTITY handoff: a file command names the file that was shown

- **Branch:** `claude/shown-file-identity`, PR [dvortsis/glancelot#162](https://github.com/dvortsis/glancelot/pull/162) (draft), against `claude/file-safety-02`
- **Exact base:** `7bf51f3e1c87f1949477334fb7d0fccbc740f58a`, the tip of `claude/file-safety-02`
- **Code tip:** the last commit before this document's, after the third review (`docs/verification/SHOWN-FILE-IDENTITY-REVIEW.md` on `claude/review-shown`, `-REVIEW-R2.md` on `claude/review-shown-r2`, `-REVIEW-R3.md` on `claude/review-shown-r3`). Its hash is under "Runs"
- **State:** neither compiled nor tested yet. Two Linux runs are queued on the code tip, and the Windows runs are planned. See "Tests"

## What a person sees

- A command names the file that was shown. If the name belongs to another one by now, that file is left alone and named in the question or the list: "It's another file by now, so it stays in place. Check it, then try again." The other files of the selection go on.
- An edited photo is still the same photo, for every command, if its picture was shown and the drive can tell files apart.
- Where nothing but size and modified time can tell, a photo on which they changed is named too: "It changed after it was shown here". That is so on a drive that can't tell files apart, and for a row of the grid that shows no picture.
- A selected row stays selected when another file takes its name. It means the file that was selected until its tile has shown the other one's picture, or until it is selected again. Until then a command leaves it out and names it. The list view and files without a picture show none, so there only selecting it again helps, also after an edit. The text then says so: "It was replaced or changed after you selected it, so it stays in place. Check it, select it again, then try again."
- The companions of a refused photo stay with it, unless another photo of the selection has them too.
- A sidecar goes with its photo by name, also if another program has written it since. The other photo of a pair has to be the one that was seen.
- On a delete or a move, a sidecar stays when any photo that it may belong to stays. If `b.cr2` is left out, `b.xmp` and `b.cr2.xmp` stay too and are named below it ("Its edits stay with it: b.cr2.xmp, b.xmp."), and `b.jpg.xmp` goes along with `b.jpg`. A copy takes them all, because nothing is parted by it.
- The export dialog counts what it leaves out, and the list after the export gives the reason for each.
- In the Both view, a command on the photo in the preview means the one that the preview shows, from either pane.
- If the photo on screen was replaced by something that can't be shown, the message says so, and from then on a command means the new file. So a second try works.
- The open photo is followed on Windows too when it takes a name that was just given up, and it isn't read again at every look on drives whose file numbers change by themselves.

## How it works

- **What is passed on.** `SeenFile` (`file_operations.hpp`) says which file was seen: volume, number, creation, change and modified time, size. `SeenFiles` (new, `seen_files.hpp`) finds it by path. `ViewerController::seenFiles()` and `DirectoryEntryModel::seenFiles()` hand it out, QML passes it on unread, and the services look the paths up on their workers.
- **The photo on screen.** The decoder says in its answer which file it read, if that file was the same before and after reading. Nothing looks at the path again. The protocol version goes from 3 to 4. `seenFiles(others)` answers for the photo on screen first. For every other file, and while there is no picture of the photo here, it goes by `others` (the grid's answer), then by the watcher's last look at the folder. So companions and a photo that failed to open have a record too.
- **The grid.** A tile's picture and its record belong together. The thumbnail's answer says which file it was read from (`ThumbnailService::pictureRead`), and the first such record of an epoch stays until the tiles ask for new pictures. If a second size of the picture was read from another file, the tile counts as neither until then. If a listing finds another size or time than a picture's file had, the thumbnails are asked for again (`picturesBehind`).
- **A row without a picture** goes by what the listing has read with the names: kind, size and modified time (`directory_scan::RowFacts`, 24 bytes for a row beside the index that the listing has anyway). No file is opened for it. It is handed over together with the rows it belongs to, never changes, and `seenFiles()` shares it. So 20,000 rows cost as much as one: no copy, and no look at a file. Only while a folder is still arriving is it made from the rows that are there. It is taken when the command begins, before any question. Cut and copy take it when they are pressed, not when the files are pasted.
- **A selected row.** The model keeps the earlier record of a selected row only when the row begins to stand for something else: when its picture is dropped with the epoch, or when a new listing finds another size, time or kind. The worker compares the two listings, so the UI thread handles only what differs, and "select all" is as before. `PhotoGrid.qml` calls `tileShown()` once the tile is in view with its picture. It goes by the middle of the tile, which lies in the picture, because at its edge there can be nothing but the name.
- **The rule** is in one place, `src/core/same_file.hpp` (`matchSeen`), with what each system's numbers and times are worth:

| Volume | Another file | Same file |
|---|---|---|
| NTFS, ReFS | Another number. A different creation time alone proves nothing, because a name given up in the last 15 seconds hands it on. Then size and modified time decide | The same number and creation time, edited or not |
| Linux file systems | Another number, or the same number with another creation time, because numbers are given out again | The same number and creation time, edited or not. Without a creation time, size and modified time must be equal too |
| FAT, exFAT on Windows | Another creation time. Otherwise size and modified time decide | Equal size and modified time, and no other creation time |
| FAT, exFAT under Linux | Another creation time. Otherwise size and modified time decide | Equal size and modified time, and no other creation time |
| FUSE, network shares | Size and modified time decide | Equal size and modified time |
| Any, for a row without a picture | Size and modified time decide, and whether it is a file, a folder or a link | Equal size and modified time |

  An edited photo is therefore the same photo only where the numbers last, and only if its picture was shown. `numberProves` says that in one place, for `matchSeen` and for `renamedItem`.
  A file that became a folder or a link, or the reverse, is always another one. On Windows a file counts as a link as soon as a program marks it, as sync programs do. If it still holds its contents itself, and has the same number and creation time, it is the same file. A folder's own times say nothing, so they aren't compared.
- **Who checks.** `planDeletion`, `planTransfer`, `planRename` and the export each compare the snapshot they take anyway. That snapshot is checked again right before the change. Undo, the journal's format and recovery are unchanged.
- **Following the open photo.** `fs_watch::renamedItem` is what `renames()` and the grid's folder rename use. Volume and number must be equal. With an equal creation time, size and modified time the file is the same one. If one of these differs, the numbers have to last: then it was edited, or, on Windows, it took a name that was just given up.
- **Numbers that change by themselves.** Some drives give their files other numbers at each look. `fs_watch::withNumbersTold` keeps the earlier numbers then, and only if every file that stayed as it was has a number that no file had before. One that kept its number, or has the one of another file, and the numbers count. What that costs: on a drive that changes only some numbers, the pictures of the folder that is open are made again at each look, every 2 to 30 seconds. Nothing wrong is shown or touched. Telling such a drive from one where a file was replaced would need more than one look back, so it isn't done here. It needs a try on real drives.

## Changes to shared headers

All of them only add something. A caller that passes nothing gets what it got before.

- `file_operations.hpp`: `SeenFile`; `MutationTarget::born` and `changed`; `PlanRejection::AnotherFile` and `ChangedSinceSeen`; a last parameter of `planDeletion`
- `seen_files.hpp`: new
- `file_operation_service.hpp`, `copy_move_service.hpp`, `mutation_service.hpp`: a last parameter `seen` of `planScoped`, `planTransfer` and `planRename`
- `selection_export.hpp`: `ExportSkip::AnotherFile` and `ChangedSinceSeen`
- `viewer_controller.hpp`, `directory_entry_model.hpp`: `seenFiles()`; the model's `pictureRead()`, `tileShown()`, `standsForEarlier()`, `ticksBehind` with its signal, and the signal `picturesBehind`
- `thumbnail_service.hpp`: the signal `pictureRead`, just before `ready`. The thumbnail worker's answer has one field more

## Without a record

A command that gets no record goes by the path, as before. The lead has the list of places.

Dragging files out and "Open with" don't exist yet. They can take `seenFiles()` with the paths and call `matchSeen` before they hand a file over. The pair commands are the choice of files in each question (`asset`), and it uses the same record.

## Joining the comparison (PRs 156 and 157)

Done in batch 24: [C2A-C3-JOIN-HANDOFF.md](C2A-C3-JOIN-HANDOFF.md). The commands get the record of the selected pane, the comparison gets the folder's looks as they were, and the rules are in `fs_watch::follow` only.

## Joining other open branches

Conflicts in the text, by `git merge-tree` of this branch with the head named:

| Branch | Conflicts | To watch |
|---|---|---|
| `claude/cloud-files` (PR 166, `aa72d91c`) | `CMakeLists.txt`, `src/core/file_operations.cpp`, `src/core/read_target.hpp`, `src/worker/decode_protocol.hpp`, `translations/glancelot_en_XA.ts`, `ui/PhotoGrid.qml` | **It sets `kDecodeProtocolVersion` to 4 as well, for other changes to the messages.** Keeping "4" looks right and is wrong: the one that lands second takes 5. It also changes what counts as a link, in the listing, in `fs_revision.hpp` and in `file_operations.cpp`. All three have to come along |
| `claude/c3`, `claude/c3-view` (PRs 156 and 157, `ec40a057`, `dbc59da7`) | `CMakeLists.txt`, `src/app/thumbnail_service.cpp`, `src/app/viewer_controller.cpp` | The two steps above |
| `claude/c2a` (PR 134, `26a1ed9c`) | `CMakeLists.txt`, `src/worker/main.cpp` | It still has protocol version 2, and this branch 4 |
| `claude/e4-recovery` (PR 159, `3dd8db7c`) | none | |

## Files changed

`git diff --name-only 7bf51f3e <tip>`:

```text
CMakeLists.txt
app/main.cpp
cmake/ShownFileIdentityTests.cmake
docs/contracts/ASSET-GROUP.md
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
src/app/asset_group.cpp
src/app/asset_group_internal.hpp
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
ui/PhotoGrid.qml
ui/RenameFlow.qml
ui/TransferFlow.qml
```

- `ui/Main.qml`, `viewer_controller.{cpp,hpp}`, `decode_cache.hpp` (one field), `thumbnail_service.{cpp,hpp}`, `app/main.cpp` (one call in place of two) and `src/worker/main.cpp` are shared with other open pull requests. The packet needs them, and the calls are kept thin.
- `CMakeLists.txt` has one include line.
- `ui/PhotoGrid.qml`: a tile says when it is in view with its picture. Nothing looks different.
- `docs/contracts/ASSET-GROUP.md`: one line on `sidecars`, granted by the lead.
- The interface gets texts and one caption. Nothing else in it changed, so no design skill was used. The test language's 18 entries were written by hand in its pattern.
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
| `companionsOfARefusedFile` | Delete, move and copy with its own and shared companions; each file is named once |
| `aPairWithARefusedHalf` | Five files of one pair, and another file has the name of its RAW: delete, move and copy, planned and carried out, with one or both photos selected. A rename of the set changes nothing; that row also holds without this change, and a fault shows that it can fail |
| `companionsOfAProvenFile` | A sidecar and the other photo of a pair, edited and saved by replacing, with the record of a picture and of a listing |
| `aPlanThatIsStopped` | A newer question ends the one that is being prepared |
| `theLastLook`, `theLastLookOfARename` | The check right before the change |
| `theListingSaysWhatItFound` | What the grid says of a row without a picture, in the units of what it is compared with |
| `aTileStandsForTheFileOfItsPicture` | The thumbnail's answer with the real decoder and the wiring that the app uses; the folder in another order; another file that nobody has reported; a new epoch |
| `twoSizesOfOnePicture` | A second size, read from the same file and from another one |
| `everyRowOfALargeFolder`, `moreFilesThanAreListed` | 100,000 rows, and a folder with more than are listed |
| `aTickMeansTheFileThatWasTicked`, `tickedAgain` | A selected row whose name another file takes: listed again, hidden and shown, until its tile has shown the other one or it is selected again |
| `aTickStaysWithItsName`, `aTickGoesAlongWithItsFile` | The same when files of the folder are renamed |
| `theViewerSaysWhichFileItRead` | The decoder's answer, with the real decoder; what counts for other files, and after a failed open |
| `theNewVersionCantBeShown` | Before and after the message, also in a folder that is too large to be looked at whole |
| `oneItemUnderTwoNames`, `theShownPhotoTakesANameThatWasJustGivenUp` | Following a name that was just given up, and what a number proves on each kind of drive |
| `numbersThatChangeByThemselves` | The photo isn't read again. It is where numbers last, where one file kept its number, and where two were exchanged |
| `aNumberThatAnotherFileHadCounts` | The same rule look by look, and for the photo's own look |
| `shown_file_identity_ui`: `eachCommand` | Delete, copy, cut, rename and export from the photo and from the grid, through the shipped `Main.qml`, each with the same and with another photo |
| `shown_file_identity_ui`: `theOthersOfASelectionGoOn`, `anotherChoiceInTheSameQuestion` | A selection of three, and another choice of files while the question of a delete or a move is open, with the sidecar named below its photo |
| `shown_file_identity_ui`: `thePreviewBesideTheGrid` | The Both view, after the folder was listed again |
| `shown_file_identity_ui`: `aSelectedTileAndItsNewPicture` | Through the shipped grid: left out until the tile has shown the new picture, also while only its name is in view, and in the list view until the row is selected again |
| `shown_file_identity_ui`: `itHasToBeSelectedAgain` | The text for such a row: delete, move and rename |

**Red in its first run (batch 22).** `thePreviewBesideTheGrid`, "another tile": the test selected c.jpg in the model alone, so the grid still waited for the opened photo, and delete got no target. That is the rule from `c66eeb4a` and right: every click and key in the app says that the person chose. The test now chooses through the grid's own `select()`. Lesson: choose a tile as a click does it, not through the model.

**Runs.** Output follows when they have ended. Code tip: `49051e2ce1a4220beeb88c748e8c3c386fce1083`.

- Linux, targeted, on the code tip: queued
- Linux, with 87 deliberate faults (90 on Windows) and two controls: queued
- Linux, `fs_watch_budget` and `folder_grid` alone on the quiet machine: prepared, to be started by the lead
- Windows, targeted and with the faults: planned, to be started by the lead

## Decisions taken

- **An optional parameter, not a new call.** Older callers and tests stay as they are.
- **The whole record is passed, not a list of identities.** A list would be built on the UI thread for every command.
- **Where only size and time can tell, a changed photo is refused.** Edited can't be told from replaced there. The sentence says so and asks to check.
- **A listing's size and time for a row without a picture** (the lead's decision). The other choice was to open every file of the folder after the listing. That was 100,000 opened files in a large folder, also on network drives. What it costs: an edited photo whose tile never showed a picture is refused until the folder has been listed again and its tile seen.
- **A selected row isn't dropped when its file changes.** A copy would miss a photo unnoticed then. It is named in the question instead.
- **Only a picture answers for a selected row.** A failed tile, a row of the list view and a file without a picture show nothing that tells two files apart. The other choice was to let a row answer once its new size and date are in view, but that is the moment of the listing, before anybody has looked. What it costs: in the list view a ticked file that was edited has to be selected again.
- **Select all, and a range that is added with Ctrl+Shift, don't count as selecting such a row again.** They also take rows that nobody sees. A selected tile that is in view with its picture counts already, without them.
- **Opening the photo doesn't count either.** The viewer can read a photo again while the grid covers it, so its picture alone doesn't say that somebody has seen it. The text says what helps instead.
- **A new picture is asked for when a listing disagrees,** for all tiles at once, because there is one epoch. It happens only where nobody has reported the change.
- **A picture from the thumbnail cache has no answer.** The cache is emptied with each epoch, so the first picture of the epoch has given the record already.
- **The companions of a refused photo stay.** They belong to the photo that was meant.
- **Sidecars that stay** (the lead's decision). It goes by the names in the folder: `b.xmp` may belong to every photo called `b`, `b.cr2.xmp` to `b.cr2`. It counts for every photo that the plan rejects for any reason, except one that is gone or named twice. Since batch 22 that holds for a sidecar that was selected itself too (`BATCH22-SIDECAR-MARK-HANDOFF.md`): who selects everything means the photo with all that belongs to it. One that is selected alone goes, and so does one whose photo is gone. The list of companions says "Not included" for each that stays.
- **For the photo on screen, export goes by its picture,** also when the grid has it selected.
- **The protocol version is 4.** Any other open branch that changes the decoder's answers has to take the next free one.
- **An export leaves out another photo** as the other commands do, although it writes only its name.
- **A message about a copy that stays names the copy itself,** not only its folder: with "Keep both" the two names differ by a number. It says what is known about the original, and when that isn't enough, it asks to check both (`CopyDiffers`, `CopyNotCompared`). `SourceUnknown` and `CopyUnconfirmed` name the copy too. Tests: `whatCouldNotBeCheckedIsSaid` and `anUncheckedOriginalIsSaidWithItsCopysFolder` in `asset_group_ui`.
- **A whole copy goes only while its original is there, as the same file** (the lead's decision). The rule is in `OPERATION-JOURNAL.md`, point 9. What it costs: when a program saves a photo or a sidecar by writing a new file under its name while it is copied or moved, the older version stays in the destination, and the message asks to check both. On drives that can't tell files apart an edit in place does the same. The copy has an ordinary name, so it can be renamed, used and deleted as any other file. It is read-only only when no name worked; the viewer and the file manager can rename and delete it then too. Tests: `aCopyThatIsToBeChecked`, `aCopyThatIsToBeCheckedStays`, `aCopyOfAnotherLengthStaysWhenTheSourceIsGone` and `aKeptCopyIsNoLeftoverForAnyJournal` in `operation_journal_service`; `aSourceWhoseNameIsTaken`, `aSourceWrittenAnewWithTheSameSizeAndTime`, `anEditedSourceIsStillThere`, `aCopyWhoseSourceCannotBeLookedAtAgain` and `theComparisonDoesNotEnd` in `file_safety_02`; `aSourceReplacedDuringAMoveIsKept` in `asset_group`.

## Known limits

- A program that saves a photo by writing a new file under the old name makes another file, until the folder has been looked at again.
- A companion photo that was replaced like that stays until the next look, and the question names it. Its photo goes on.
- In a folder with more than 100,000 entries a new listing doesn't replace the rows. A row without a picture whose file was edited is refused there until the folder is left and opened again.
- NTFS can report an older size or time in a folder's listing for a file that is open for writing or has several names. A row without a picture can then be refused. This is from the documentation, not from a test.

## Open questions for the lead

None.

## Not verified

- Everything: nothing has been compiled yet
- On Windows: names that were just given up, marked files, FAT and exFAT, network drives
- That the service passes over a cancelled selection in time, and a transfer of more than 100,000 items. No test does that
- `fs_watch_budget` and `folder_grid`, which need the quiet machine
- Real drives whose numbers change by themselves. The tests use a hook
- How long a command with 20,000 selected files takes
