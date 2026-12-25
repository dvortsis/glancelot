# LONG-PATHS handoff, part 1: names that end in a dot or a space

- **Branch:** `claude/long-paths`
- **PR:** [dvortsis/glancelot#110](https://github.com/dvortsis/glancelot/pull/110)
- **Exact base:** `f3cfa41bea83636b264604a1813002d7654c436e` (`lead/integrate-14`)
- **Code tip:** `aa056ba0d431e53ccfbabbc517bee690bc74cbd0`; the commit after it changes this handoff only
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022, long path setting of the system on (read, never changed)

Windows drops a dot or a space at the end of a name in an ordinary path, so "trip." and "trip" can be taken for one folder. This part tells them apart. Commands on very long paths behave as before and follow in part 2, with the same helper. One thing changed for them: the decoder opens files through the app's shared read now, so a photo at such a path is shown where it failed before.

## What changed

- **One helper for system calls** (`src/core/system_path.hpp`): `systemPath()` gives the `\\?\` form of a path with such a name, and every other path unchanged, very long ones too. Its result goes into the call only. It is never kept, shown, compared, or given to Qt or the shell.
- **One question before every change** (`detail::ambiguousName` in the core, `name_guard` in the app): does a name in the path end in a dot or a space? Then the change is refused with its own message before anything is touched, whether the name is the item's own, a folder's above it, or in the target. It is asked twice: early, so that the message is right, and again in the shared steps that a later command will use too.

| Command | Refused at | And again at |
| --- | --- | --- |
| Copy, move | plan (`unsupportedPath`), start of each item | `renameNoReplace`, `createNewFolder`, `replaceFileAtomically` |
| Rename | preview, live check of the name, rename | `renameNoReplace` |
| New folder | live check, creation | |
| Delete | plan (`PlanRejection::UnsupportedPath`) | `executeDeletion`, the shell backend |
| Export | dialog service (`unsupportedPath`) | the export engine |
| Journal: every recorded operation, sidecar writes included | `recordIntents` | `replaceFileAtomically` |
| Journal: put back, save a copy, move a held file to the trash | `moveBack`, `saveCopy`, the shell backend | |
| Show in Explorer, open a terminal | nothing is opened, and the status says why | |
| Copy file to the clipboard | nothing is put there, even if only one of several paths has such a name | |
| Export and import of the settings; backup, diff and restore of the settings from the command line | the chosen path | |
| Screenshot and report options of the command line | the start, with "Invalid output path" | |
| Browse… in the export dialog | the file dialog starts in its own folder, not in the neighbour | |

- **Every delete checks what the shell found** (`platform_trash::isTarget`): the item the shell made from the path must be the same file, by volume and file number, as the one that was checked. Otherwise nothing is deleted. A path that the shell found with such a name in it is refused too, because the shell could reach the neighbour with it; a short 8.3 name can lead there. Measured cost: 76 to 79 microseconds per item. Two limits: between this check and the shell's own work a small gap remains, small but not closed. And a drive that reports file number 0 for everything can't prove an identity; there the text checks protect the neighbour. `platform_trash.hpp` says so.
- **Reading goes to the right file:** listing, navigation, file states, image and metadata reads, RAW previews, thumbnails and full decodes. The decoder uses the app's `openSharedRead` now instead of its own copy of it. `openSharedRead` no longer falls back to `QFile` for such a name.
- **What leaves the app for another program** was searched for in all of `src` and `ui`. Copy file, Show in Explorer, the terminal and the start folder of the export's file dialog are the places on this base, and all four are covered. Left as they are: Copy path and Copy folder path (plain text that names the right file), Copy image (pixels), and the metadata panel's copy (text). There is no dragging out of the window, "open with", share, print or wallpaper command.
- **Paths are resolved by our own rule** (`name_guard::absolutePath`). Windows drops the ending while it resolves a path such as `C:/x/./trip./a.png` or `C:trip.`, before any check could see it. Opening a photo or a folder, and the settings backup, use it. Other paths go to Qt as before.
- **A place that forgets to ask is found:** `path_writes_tests` reads `src` and `app` and finds every line that writes, renames, changes or removes something. Each must ask about the name earlier in the same function, or stand on a list in the test with the reason why it needn't. A new line, or a changed number of lines, fails the test and is named. It is a search by text: it sees that a function asks, not that it asks about the right path.
- **Ordinary names cost nothing extra when a folder is read:** the folder's path is looked at once, and per file only the end of its own name. Before, each file's whole path was read again and copied.

## Decisions taken

- **Both endings are refused,** although a copy out of a folder that ends in a space worked. The shell resolves it to the other folder, and one rule for all commands can be checked in one place.
- **A folder that only contains such names can still be moved on the same drive, or deleted.** Neither was run in a test. The folder itself is renamed as a whole, and names can only be mixed up inside it. Copied item by item, those parts are refused, reported, and stay where they are.
- **An odd destination is the reason on each item,** not an error of the whole plan: the dialog has one text for such an error, "This folder no longer exists", which would be wrong.
- **The helper leaves very long paths alone in this part.** With the `\\?\` form they would pass the checks before a delete, and the refusal for them comes with part 2. `veryLongPathsDontReachTheTrash` holds this, on a photo that the decoder can show.
- **RAW previews open ordinary names as before.** Qt can't map a file that was opened through a handle, and without mapping only its first 128 MB are searched. So only the names in question are opened through the handle.
- **No `longPathAware` manifest.** The helper works the same on every PC, whatever its policy says.
- **Based on `lead/integrate-14`, not on `claude/b2-slim-b2`,** so that it doesn't wait for PR 106. Trial merges with `claude/b2-slim-b2`, `claude/dialog-frame` and `claude/a2-background` have no conflict, and in the B2 result each line is in the right function.

## Lines in files of other tracks

- B2: `copy_move_service.cpp`, `mutation_service.cpp`, `file_operation_service.cpp`, `operation_journal.cpp`, `operation_journal_reconcile.cpp`: calls of the guard, plus `isTarget`.
- A2: `navigation.cpp`, `directory_scan.hpp`, `metadata_parser.cpp`: `systemPath()` in the call. `absolutePath()` no longer sends a path that is absolute already through `fs::absolute`, which drops the ending.
- PR 103: one text each in `DeleteFlow.qml` and `ExportDialog.qml`, a text and a line in `TransferFlow.qml`.

## Files changed (grant check)

```
$ git diff --name-only f3cfa41bea83636b264604a1813002d7654c436e..HEAD
CMakeLists.txt
app/startup_intent.cpp
cmake/LongPathsTests.cmake
docs/handoff/LONG-PATHS-HANDOFF.md
include/glancelot/file_operations.hpp
src/app/asset_group.cpp
src/app/copy_move_service.cpp
src/app/directory_scan.hpp
src/app/file_operation_service.cpp
src/app/fs_revision.hpp
src/app/metadata_parser.cpp
src/app/mutation_service.cpp
src/app/name_guard.hpp
src/app/operation_journal.cpp
src/app/operation_journal_reconcile.cpp
src/app/platform_integration.cpp
src/app/platform_trash.hpp
src/app/raw_preview.cpp
src/app/selection_export_service.cpp
src/app/settings_file.cpp
src/app/settings_recovery.cpp
src/app/shared_file_read.hpp
src/app/viewer_controller.cpp
src/core/directory_listing.cpp
src/core/file_operations.cpp
src/core/link_policy.hpp
src/core/navigation.cpp
src/core/selection_export.cpp
src/core/system_path.hpp
src/worker/main.cpp
tests/distinct_names_tests.cpp
tests/handed_paths_tests.cpp
tests/path_writes_tests.cpp
tests/system_path_test_support.hpp
translations/glancelot_en_XA.ts
ui/DeleteFlow.qml
ui/ExportDialog.qml
ui/TransferFlow.qml
```

`include/glancelot/file_operations.hpp` and the include line in `CMakeLists.txt` are granted by the lead. `ExportDialog.qml`, `platform_integration.cpp`, `raw_preview.cpp` and `src/worker/main.cpp` weren't named in the first grant: each has a line or two that this rule needs, and the lead confirmed them. The lead also granted the places in `viewer_controller.cpp` and `settings_file.cpp`, and asked for the recovery files too. `settings_recovery.cpp` got one line, and `app/startup_intent.cpp` two calls and an include; the lead hasn't confirmed that file.

## Fail-before evidence

On Windows, `distinct_names_tests`, with one part switched off at a time:

| Switched off | Result |
| --- | --- |
| Nothing | 51 passed, 0 failed, 1 skipped (the row for other systems) |
| The rule itself (`hasAmbiguousPart` always false) | 12 passed, 38 failed: every row of `transfer`, `rename`, `newFolder`, `trash`, `exportTo` and `sidecarWriteAndUndo`, both endings; `folderInsideATransfer`, `shellItemIsTheTarget`, `reading` with a dot, `rawPreview`, and the short rows of `verbatimForm` with an ending |
| Only the second check in the shared steps, the core's export and delete, `saveCopy`, the identity in `isTarget`, and the path form in `openSharedRead` | 41 passed, 9 failed: `trash`, `exportTo` and `sidecarWriteAndUndo` with both endings, `shellItemIsTheTarget`, `reading` with a dot, `rawPreview` |
| Only the limit to such names (long paths get the form too) | 49 passed, 2 failed: `veryLongPathsDontReachTheTrash` and the long row of `verbatimForm` |

The second and third rows ran on the commit before the code tip, which had 50 checks. `reading` with a space also passes without the change: only a dot is dropped there. The row stays as a guard.

For what leaves the app, with one part as it was before:

| As before | Result |
| --- | --- |
| Copy file, the two status texts and the start folder | `handed_paths_tests`: 2 passed, 2 failed, both endings, at the first `copyFileUrls`. `distinct_names_tests`: 49 passed, 2 failed, `exportTo` with both endings, at `folderUrl` |
| Only the status text of Show in Explorer | `handed_paths_tests`: 2 passed, 2 failed, "Could not open file manager." |
| Only the status text of the terminal | `handed_paths_tests`: 2 passed, 2 failed, "Could not open terminal." |

After the first review, with the new parts taken out again:

| Taken out | Result |
| --- | --- |
| The checks in the settings export, import and backup, and of the output options | `handed_paths_tests`: `settingsExport`, `settingsImport`, `settingsBackup` and `commandLine` fail with both endings. `path_writes_tests` fails and names the lines |
| The check of the name that the shell found | `shortNameOfSuchAFolder` fails |
| Our own resolving | six rows of `absolutePath` fail, and `openingKeepsTheName` with a dot |
| The check where a settings backup is read | `settingsBackup` fails with both endings: with a dot the neighbour's backup is read, with a space the message is a wrong one |

`openingKeepsTheName` with a space passes without the change, since Qt keeps a space there. It stays as a guard.

## Results

```
$ distinct_names_tests
Totals: 64 passed, 0 failed, 1 skipped, 0 blacklisted, 4649ms

$ handed_paths_tests
Totals: 14 passed, 0 failed, 0 skipped, 0 blacklisted, 1989ms

$ path_writes_tests
Totals: 23 passed, 0 failed, 0 skipped, 0 blacklisted, 143ms

$ fs_watch_tests
Totals: 90 passed, 0 failed, 0 skipped, 0 blacklisted, 86726ms

$ ctest -R '^(navigation|directory_listing|directory_model|folder_tree|file_operations|late_baseline|asset_group|decode_tier|path_writes|distinct_names|handed_paths)$'
100% tests passed out of 11
```

These ran on a439b356. After it only `package::read` in `settings_recovery.cpp` and the test of it changed; on the code tip `handed_paths_tests` (14 passed) and `path_writes_tests` (23 passed) ran again. `file_operation_service`, `recovery`, `recovery_startup`, `ui_settings`, `monitor_customization`, `selection_export`, `operation_journal`, `copy_move`, `copy_safety` and `mutation` passed on 1ef4e393's code, before `isLink` and `probe` were given their final shape. Not run again after the review: `metadata`, `metadata_safety`, `animation`, `format`, `format_fixtures`, `format_gaps`, `reader_limits`, `decode_client`, `thumbnails`, `asset_group_ui`, `export_ui`, `platform_integration`, `contract_headers` and `translation_coverage_ui`, which passed on earlier commits of this branch. Not run here: the full suite (hosted `viewer` job), and `fs_watch_budget` and `folder_grid`, which the full gate runs.

Reading a folder of 20,000 files, six runs of each version in turn, other builds running, measured before `isLink` and `probe` got their final shape, the middle run in milliseconds from the fastest to the slowest:

| | `fs_watch::snapshot` | `openDirectory` |
| --- | --- | --- |
| Base | 739, 744, 754, 993, 1021, 1189 | 1216, 1275, 1278, 1602, 1738, 1877 |
| Before this round | 761, 789, 813, 894, 987, 1280 | 1243, 1339, 1348, 1701, 1709, 2122 |
| Now | 720, 740, 744, 765, 807, 1385 | 1145, 1193, 1217, 1267, 1273, 1772 |

## Failure and cancellation cases covered

Refusal of each command with both endings, on the same volume and through another drive letter, out of and into such a folder, with and without the neighbour. After each, both folders and the target are compared with what they held before. The delete tests use a trash that only counts. No test puts a file into the Recycle Bin.

## Unverified

- A real network share: the text rules for shares are tested, not a share itself.
- The new dialog texts in `DeleteFlow.qml`, `TransferFlow.qml` and `ExportDialog.qml` have no UI test of their own; the services' reasons that select them are tested. `lupdate` isn't installed here, so the four new messages were added to the pseudo-locale by a script with the repository's own `pseudolocalize.py`. The ui-design-skills weren't read: only texts in existing places changed.
- A real delete through the shell on such a path: refused before the shell is asked, so there is nothing to run safely.
- Linux, and the hosted Windows job: every commit so far has `[skip ci]`.
- Undo: no command for it exists on this base. `recordIntents` refuses such a path, which is tested, so the same check in `moveBack` can't be reached with a record of this version, and has no test.
- The full decode is tested up to its first reply, which has the photo's size. Its `fileStamp` still comes from Qt. It is only compared with earlier stamps of the same path, and never shown.
- OneDrive folders, and a PC whose long path setting is off.

## Open questions for the lead

None.

## Follow-ups

- When this and `claude/b2-slim-b2` are both in: the list in `path_writes_tests.cpp` needs the lines that B2 adds and moves in `copy_move_service.cpp`, about twenty. The test fails until then, and names each. The other open branches and `main` add none.
- Part 2: very long paths, and copying out of such a folder with the identity of each file proven.
- After B2: `winPath()` in `copy_move_service.cpp` and `nativePath()` in `operation_journal_reconcile.cpp` become calls of the helper.
- A photo in such a folder without a neighbour still can't be opened: the worker's check for changes while decoding asks Qt, which finds no file. It is part 2's, as nothing wrong is shown.
