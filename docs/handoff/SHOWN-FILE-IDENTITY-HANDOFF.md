# SHOWN-FILE-IDENTITY handoff: a file command names the file that was shown

- **Branch:** `claude/shown-file-identity`, PR (draft) against `claude/file-safety-02`
- **Exact base:** `7bf51f3e1c87f1949477334fb7d0fccbc740f58a`, the tip of `claude/file-safety-02`
- **Code tip:** `d3f65af28e0ed9f0c90f2fb2efd08697febb4561`. Later commits change only this document unless they say otherwise
- **State:** neither compiled nor tested yet. Two Linux runs are queued, and the Windows runs are planned. See "Tests"

## What a person sees

- A command names the file that was shown. If the name belongs to another one by now, that file is left alone and named in the question or the list: "It's another photo by now, so it stays in place. Check it, then try again." The other files of the selection go on.
- An edited photo is still the same photo, for every command.
- On a drive that can't tell files apart, a photo whose size or modified time changed is named too: "It changed after it was shown here".
- The companions of a refused photo stay with it, unless another photo of the selection has them too.
- The export dialog counts what it leaves out, and the list after the export gives the reason for each.
- The open photo is followed on Windows too when it takes a name that was just given up, and it isn't read again at every look on drives whose file numbers change by themselves.

## How it works

- **What is passed on.** `SeenFile` (`file_operations.hpp`) says which file was seen: volume, number, creation, change and modified time, size. `SeenFiles` (new, `seen_files.hpp`) finds it by path. `ViewerController::seenFiles()` and `DirectoryEntryModel::seenFiles()` hand it out, QML passes it on unread, and the services look the paths up on their workers.
- **The photo on screen.** The decoder says in its answer which file it read, if that file was the same before and after reading. Nothing looks at the path again. The protocol version goes from 3 to 4.
- **The grid.** The listing already records each row's file. `seenFiles()` shares that record, so 20,000 rows cost as much as one: no copy, and no look at a file on the UI thread. It is taken when the command begins, before any question. Cut and copy take it when they are pressed, not when the files are pasted.
- **The rule** is in one place, `src/core/same_file.hpp` (`matchSeen`), with what each system's numbers and times are worth:

| Volume | Another file | Same file |
|---|---|---|
| NTFS, ReFS | Another number. A different creation time alone proves nothing, because a name given up in the last 15 seconds hands it on. Then size and modified time decide | The same number and creation time, edited or not |
| Linux file systems | Another number, or the same number with another creation time, because numbers are given out again | The same number and creation time. Without a creation time, size and modified time must be equal too |
| FAT, exFAT on Windows | Another creation time. Otherwise size and modified time decide | Equal creation time, size and modified time |
| FUSE, FAT under Linux, network shares | Size and modified time decide | Equal size and modified time |

  A file that became a folder or a link, or the reverse, is always another one. A folder's own times say nothing, so they aren't compared.
- **Who checks.** `planDeletion`, `planTransfer`, `planRename` and the export each compare the snapshot they take anyway. That snapshot is checked again right before the file is moved: deletion did so already. A move by renaming, a copy and a rename do it now too, after the journal was written. So from the picture to the move it is one file. Undo, the journal's format and recovery are unchanged.
- **Following the open photo.** `fs_watch::renamedItem` is what `renames()` and the grid's folder rename use. Volume and number must be equal, and the creation time too, or on Windows size and modified time. `keepNumber` keeps the earlier number where the volume's numbers are made up and nothing else changed.

## Changes to shared headers

All of them only add something. A caller that passes nothing gets what it got before.

- `file_operations.hpp`: `SeenFile`; `MutationTarget::born` and `changed`; `PlanRejection::AnotherFile` and `ChangedSinceSeen`; a last parameter of `planDeletion`
- `seen_files.hpp`: new
- `file_operation_service.hpp`, `copy_move_service.hpp`, `mutation_service.hpp`: a last parameter `seen` of `planScoped`, `planTransfer` and `planRename`
- `selection_export.hpp`: `ExportSkip::AnotherFile` and `ChangedSinceSeen`
- `viewer_controller.hpp`, `directory_entry_model.hpp`: `seenFiles()`

## Where the path alone still decides, and why

- **The folder tree.** It shows names, no pictures.
- **A photo that is still loading or couldn't be read.** No picture of it was shown.
- **Grid rows without a record:** while a folder is still being read, and in very large folders past the limit on that record.
- **Copy as files or paths for other programs, and showing a file in the file manager.** These hand over a name only.
- **Deleting the current folder, and the report of files that an interrupted rename left behind.** Neither starts from a picture.
- `pasteTo`, `enqueueTransfer` and `renamePath` have no caller in the interface.

Dragging files out and "Open with" don't exist yet. They can take `seenFiles()` with the paths and call `matchSeen` before they hand a file over. The pair commands are the choice of files in each question (`asset`), and it uses the same record.

## Joining the comparison (PRs 156 and 157)

Nothing of `compare_follow.*` is touched.

- **Commands on a pane:** the comparison hands out a `SeenFiles` whose function returns, for a pane's path, `fs_watch::seenFile(revision)` of the file that the pane has proven, and nothing for a pane without a proof. The commands take it as their `seen`.
- **One rule:** `isFile(a, b, bornTravels)` there and `fs_watch::renamedItem(a, b, bornTravels)` here say the same. The one that lands second can use the first. `kBornTravels` is in both, too.

## Files changed

`git diff --name-only 7bf51f3e <tip>`:

```text
CMakeLists.txt
cmake/ShownFileIdentityTests.cmake
docs/handoff/SHOWN-FILE-IDENTITY-HANDOFF.md
include/glancelot/copy_move_service.hpp
include/glancelot/directory_entry_model.hpp
include/glancelot/file_operation_service.hpp
include/glancelot/file_operations.hpp
include/glancelot/mutation_service.hpp
include/glancelot/seen_files.hpp
include/glancelot/selection_export.hpp
include/glancelot/viewer_controller.hpp
src/app/copy_move_service.cpp
src/app/decode_cache.hpp
src/app/directory_entry_model.cpp
src/app/directory_scan.hpp
src/app/file_operation_service.cpp
src/app/fs_monitor.hpp
src/app/fs_revision.hpp
src/app/fs_source_token.hpp
src/app/mutation_service.cpp
src/app/selection_export_service.cpp
src/app/selection_export_service.hpp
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

- `ui/Main.qml`, `viewer_controller.{cpp,hpp}`, `decode_cache.hpp` (one field) and `src/worker/main.cpp` are shared with other open pull requests. The packet needs them, and the calls are kept thin.
- `CMakeLists.txt` has one include line.
- The interface gets texts and one caption. Nothing else in it changed, so no design skill was used. The test language's 13 entries were written by hand in its pattern.
- `docs/WORK-QUEUE.yaml` isn't touched. The lead adds the row.

## Tests

`shown_file_identity` and `shown_file_identity_ui` are new. All files are generated in a temporary folder, with a fake trash.

| Test | What it covers |
|---|---|
| `whatCountsAsTheSameFile` | The rule, for both systems, with lasting and with made-up numbers |
| `whatTheDecoderSaysComesBackWhole` | Large numbers, and an answer with a missing or odd part |
| `theOthersGoOn` | Delete, copy, move and export, with nothing changed, another photo, one written anew, a folder, an edit, and without a record |
| `aRename` | The same for a rename |
| `companionsOfARefusedFile` | Its own and shared companions; each file is named once |
| `theLastLook`, `theLastLookOfARename` | Another photo after the plan, right before the move |
| `theListingSaysWhichFilesItFound` | The grid's record, in the units of what it is compared with, also from a listing during which the folder changed |
| `theViewerSaysWhichFileItRead` | The decoder's answer, with the real decoder |
| `oneItemUnderTwoNames`, `theShownPhotoTakesANameThatWasJustGivenUp` | Following a name that was just given up |
| `numbersThatChangeByThemselves` | The photo isn't read again; where numbers last, it is |
| `shown_file_identity_ui`: `eachCommand` | Delete, copy, cut, rename and export from the photo and from the grid, through the shipped `Main.qml`, each with the same and with another photo |
| `shown_file_identity_ui`: `theOthersOfASelectionGoOn`, `anotherChoiceInTheSameQuestion` | A selection of three, and another choice of files while the question is open |

**Runs.** Output follows when they have ended.

- Linux, targeted, on the code tip: queued
- Linux, with 34 deliberate faults and two controls: queued
- Windows, targeted and with the faults: planned, to be started by the lead

## Decisions taken

- **An optional parameter, not a new call.** Older callers and tests stay as they are.
- **The whole record is passed, not a list of identities.** A list would be built on the UI thread for every command.
- **Where only size and time can tell, a changed photo is refused.** Edited can't be told from replaced there. The sentence says so and asks to check.
- **The companions of a refused photo stay.** They belong to the photo that was meant.
- **For the photo on screen, export goes by its picture,** also when the grid has it selected.
- **An export leaves out another photo** as the other commands do, although it writes only its name.

## Open questions for the lead

None.

## Not verified

- Everything: nothing has been compiled yet
- On Windows: names that were just given up, FAT and exFAT, network drives
- Real drives whose numbers change by themselves. The tests use a hook
- How long a command with 20,000 selected files takes
