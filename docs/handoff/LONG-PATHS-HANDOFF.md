# LONG-PATHS handoff, part 1: names that end in a dot or a space

- **Branch:** `claude/long-paths`
- **PR:** [dvortsis/glancelot#110](https://github.com/dvortsis/glancelot/pull/110)
- **Exact base:** `f3cfa41bea83636b264604a1813002d7654c436e` (`lead/integrate-14`)
- **Code tip:** `d1dfd268ccfa9b39534453547e5e5eb44ba76064`; the commit after it changes this handoff only
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022, long path setting of the system on (read, never changed)

Windows drops a dot or a space at the end of a name in an ordinary path, so "trip." and "trip" can be taken for one folder. This part tells them apart. Very long paths behave as before and follow in part 2, with the same helper.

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
| Show in Explorer, open a terminal | nothing is opened | |

- **Every delete checks what the shell found** (`platform_trash::isTarget`): the item the shell made from the path must be the same file, by volume and file number, as the one that was checked. Otherwise nothing is deleted. Measured cost: 76 to 79 microseconds per item.
- **Reading goes to the right file:** listing, navigation, file states, image and metadata reads, RAW previews, thumbnails and full decodes. The decoder uses the app's `openSharedRead` now instead of its own copy of it. `openSharedRead` no longer falls back to `QFile` for such a name.

## Decisions taken

- **Both endings are refused,** although a copy out of a folder that ends in a space worked. The shell resolves it to the other folder, and one rule for all commands can be checked in one place.
- **A folder that only contains such names can still be moved on the same drive, or deleted.** Neither was run in a test. The folder itself is renamed as a whole, and names can only be mixed up inside it. Copied item by item, those parts are refused, reported, and stay where they are.
- **An odd destination is the reason on each item,** not an error of the whole plan: the dialog has one text for such an error, "This folder no longer exists", which would be wrong.
- **The helper leaves very long paths alone in this part.** With the `\\?\` form they would pass the checks before a delete, and the refusal for them comes with part 2. `veryLongPathsDontReachTheTrash` holds this.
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
src/app/shared_file_read.hpp
src/core/directory_listing.cpp
src/core/file_operations.cpp
src/core/link_policy.hpp
src/core/navigation.cpp
src/core/selection_export.cpp
src/core/system_path.hpp
src/worker/main.cpp
tests/distinct_names_tests.cpp
tests/system_path_test_support.hpp
translations/glancelot_en_XA.ts
ui/DeleteFlow.qml
ui/ExportDialog.qml
ui/TransferFlow.qml
```

`include/glancelot/file_operations.hpp` and the include line in `CMakeLists.txt` are granted by the lead. `ExportDialog.qml`, `platform_integration.cpp`, `raw_preview.cpp` and `src/worker/main.cpp` weren't named in the grant: each has a line or two that this rule needs.

## Fail-before evidence

On Windows, `distinct_names_tests`, with one part switched off at a time:

| Switched off | Result |
| --- | --- |
| Nothing | 51 passed, 0 failed, 1 skipped (the row for other systems) |
| The rule itself (`hasAmbiguousPart` always false) | 12 passed, 38 failed: every row of `transfer`, `rename`, `newFolder`, `trash`, `exportTo` and `sidecarWriteAndUndo`, both endings; `folderInsideATransfer`, `shellItemIsTheTarget`, `reading` with a dot, `rawPreview`, and the short rows of `verbatimForm` with an ending |
| Only the second check in the shared steps, the core's export and delete, `saveCopy`, the identity in `isTarget`, and the path form in `openSharedRead` | 41 passed, 9 failed: `trash`, `exportTo` and `sidecarWriteAndUndo` with both endings, `shellItemIsTheTarget`, `reading` with a dot, `rawPreview` |
| Only the limit to such names (long paths get the form too) | 49 passed, 2 failed: `veryLongPathsDontReachTheTrash` and the long row of `verbatimForm` |

The second and third rows ran on the commit before the code tip, which had 50 checks. `reading` with a space also passes without the change: only a dot is dropped there. The row stays as a guard.

## Results

```
$ distinct_names_tests
Totals: 51 passed, 0 failed, 1 skipped, 0 blacklisted, 4627ms

$ ctest -R '^(distinct_names|file_operations|file_operation_service|copy_move|copy_safety|mutation|operation_journal|asset_group|metadata|metadata_safety|animation|format|format_fixtures|format_gaps|reader_limits|decode_client|decode_tier|thumbnails|asset_group_ui)$'
100% tests passed out of 19
```

These ran on the code tip. `directory_listing`, `directory_model`, `navigation`, `selection_export`, `platform_integration`, `folder_tree`, `late_baseline`, `contract_headers`, `export_ui` and `translation_coverage_ui` passed just before it; only the way `raw_preview.cpp` opens a file, and one check in `distinct_names_tests`, changed after that. Not run here: the full suite (hosted `viewer` job), and `fs_watch`, `fs_watch_budget` and `folder_grid`, which need the gate lock. `fs_revision.hpp`, which they use, changed.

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

- One point about `viewer_controller.cpp`, which is not granted for it, went to the lead directly.

## Follow-ups

- Part 2: very long paths, and copying out of such a folder with the identity of each file proven.
- After B2: `winPath()` in `copy_move_service.cpp` and `nativePath()` in `operation_journal_reconcile.cpp` become calls of the helper.
- A photo in such a folder without a neighbour still can't be opened: the worker's check for changes while decoding asks Qt, which finds no file. It is part 2's, as nothing wrong is shown.
