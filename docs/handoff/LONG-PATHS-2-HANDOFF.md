# LONG-PATHS handoff, part 2: very long paths, and reading and copying out of folders that end in a dot or a space

- **Branch:** `claude/long-paths-2`
- **PR:** [dvortsis/glancelot#114](https://github.com/dvortsis/glancelot/pull/114), stacked on [#110](https://github.com/dvortsis/glancelot/pull/110)
- **Exact base:** `4b0cb2a5da302056197a6cacf1bfd6e58ad26141` (the tip of #110), with `main` at `c24483a630931fa382208c3512e7c1d1549b88a4` merged in
- **Code tip:** `7883fc13fddde08772c636492bb97f1a469ebc73`, where the tests ran; after it only this handoff and one comment in `system_path.hpp` changed
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022, long path setting of the system on (read, never changed)

## What changed

- **Photos at very long paths open like any other**, up to the 32,000 characters Windows allows a program's arguments: image, thumbnails, details, animation, RAW preview, folder list, tree and navigation. `systemPath()` gives the `\\?\` form from 240 characters on. As before it goes into the system call only.
- **One path is still too long:** the decoder can't be started with it. The status says "The path of this photo is too long. Shorten the name of a folder above it, then open it again." It used to say that a part of the app is missing.
- **That reason stays on screen.** A second try after a late first look at the folder failed without a word, and the decoder's deadline replaced the reason with "timed out" after 15 seconds. Read from the code, not run: the same happened with a missing decoder. The second try now ends at once.
- **Photos in a folder whose name ends in a dot or a space open without a neighbour too.** The decoder's check for changes used Qt, which found no such file. `fileStamp()` in `shared_file_read.hpp` asks the opened file instead.
- **Such folders, and paths of 260 characters or more, are watched by looking every two seconds.** Qt can't watch them. That isn't reported as a fault.
- **Copying single files out of such a folder works.** The confirmed file is opened once and must have the volume, file number, size and time that the confirmation recorded; the copy reads from that open file. Otherwise it stops with "Changed: it isn't the file you confirmed."
- **Commands that change files stay closed, by default.** Reading uses the wide probe (`detail::readTarget`), commands the narrow one (`snapshotTarget`). On top of that rename, move and delete refuse 260 characters or more, each with its reason.
- **A folder that holds such a path isn't deleted** either. The message names the first one inside.
- **After the review of part 1:** `path_writes_tests` knows `QImageWriter`, the shell's move, copy, rename and new-item calls and the C library's `_w` calls, and sees where an indented function ends. No place in the sources was new to it. New rows check the folder scan, the companion lookup, the watcher's snapshot and `openSharedRead` beside a neighbour.

## Lines in files of other tracks

- `copy_move_service.cpp` (PR 106): two includes, `openPlanned()`, the guard in `buildTransferPlan`, one line in the statistics loop of `startBatch`, and `plannedFile`, `confirmed` and `proven` in `processItem`.
- `navigation.cpp` (PR 105): one line, `needsOtherForm` for `ambiguousName`.

Trial merges of `69b9836c` with `claude/a2-background`, `claude/b2-slim-b2` and `lead/integrate-14` had no conflict.

## Decisions taken

- **Refused at 260, not at the length where each call stops.** One limit can be explained and checked in one place.
- **Copy out only when confirmed in the dialog, as a file, and not over an existing one.** Folders, links, files without a file number, and paste stay refused in dot and space folders.
- **No fallback** when the identity can't be proven: refused, nothing written.
- **RAW previews in dot and space folders search only the first 128 MB.** Qt can't map a file that was opened through a handle.
- **No `longPathAware` manifest,** as in part 1.

## Files changed (grant check)

```
$ git diff --name-only 4b0cb2a5..HEAD    (without what came with main)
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
tests/long_paths_tests.cpp
tests/path_writes_tests.cpp
translations/glancelot_en_XA.ts
ui/DeleteFlow.qml
ui/TransferFlow.qml
```

`cmake/LongPathsTests.cmake`, the comment in `include/glancelot/file_operations.hpp` and the restore place in `viewer_controller.cpp` are granted by the lead. Not named in a grant, and for the lead to confirm: in `viewer_controller.cpp`, two lines in the decoder's `processError` (the text for the longest path, and ending the second try). `folder_tree_model.cpp`, `numbered_name.cpp`, `animation_controller.cpp`, `metadata_parser.cpp`, `fs_monitor.hpp` and `selection_export_service.cpp` each use the helper in calls that read; without that the photo or folder would open but not be listed, watched, animated or described.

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

In `path_writes_tests`, without either of the two new rules for indented functions, all 25 rows of `sees` fail.

`opening` with a space passes without `fileStamp`: Windows drops only a dot in the middle of a path. The row stays as a guard. Switching off the form of each entry in the folder list alone isn't caught by a test of its own. The rows with a space in `ownContent` and `openingAMissingPhoto` are guards too, except for the probe.

## Results

```
$ long_paths_tests
Totals: 45 passed, 0 failed, 0 skipped, 0 blacklisted, 33538ms

$ ctest -R '^(path_writes|distinct_names|handed_paths|navigation|directory_listing|directory_model|folder_tree|file_operations|file_operation_service|asset_group)$'
100% tests passed out of 10

$ ctest -R '^(copy_move|copy_safety|mutation|selection_export|operation_journal|metadata|animation|decode_client|thumbnails|decode_tier)$'
100% tests passed out of 10

$ ctest -R '^(late_baseline|fs_watch|recovery|tabs_recovery|format|reader_limits|contract_headers|literal_text_ui|tab_file_name_ui|failed_open_ui)$'
100% tests passed out of 10
```

## Failure and cancellation cases covered

A file changed between the confirmation and the copy, before and while it is opened; the neighbour's file with the same name and size; a photo that is gone while its neighbour is there; each changing command at 260, 300 and 1,000 characters; a folder with a long path inside; a path too long for the decoder. The delete tests use a trash that only counts. No test puts a file into the Recycle Bin.

## Unverified

- Linux and the hosted Windows job: every commit has `[skip ci]`. The full suite, `folder_grid` and `fs_watch_budget` didn't run.
- `command_handlers_ui`, `asset_group_ui` and `translation_coverage_ui`: a gate took the machine before their turn. The last one checks the three messages that are new here.
- A real network share: only the text rules are tested.
- A PC whose long path setting is off.
- The new texts in `DeleteFlow.qml` and `TransferFlow.qml` have no UI test. The reasons that select them are tested. The application-interface-design skill was read before they were written.

## Limits

- Open in terminal, the export destination, paste and new folder at very long paths behave as before.
- A copy out of a dot or space folder isn't in the operation journal yet. See the next section.

## Open questions for the lead

1. Are the two lines in `processError` of `viewer_controller.cpp` fine? They are outside the places granted so far.

Agreed for later: whichever of PR 106 and this one lands second lets the journal record such a source for a copy only, with a test for a crash at each step. The list in `path_writes_tests.cpp` then also needs the lines that PR 106 adds.
