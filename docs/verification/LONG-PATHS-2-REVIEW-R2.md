# LONG-PATHS part 2: second review

- **Verdict: APPROVED by reading. The Windows behaviour is unverified until the Windows gate**
- **PR:** [dvortsis/glancelot#114](https://github.com/dvortsis/glancelot/pull/114)
- **Reviewed:** `023fe9a27994d31deffb5c2ee459829e2924cdc5` (code tip `32b71e20`), everything since `53324f9c`:
  - `git diff 53324f9c af0f7e7f`, the answer to the [first review](https://github.com/dvortsis/glancelot/blob/claude/review-long-paths-2/docs/verification/LONG-PATHS-2-REVIEW.md)
  - `git show --remerge-diff 34b7b811`, the conflicts with batch 16
  - `git diff 34b7b811 32b71e20`, new in this round
- **Reviewer:** a fresh session that wrote none of this code and did neither earlier review
- **What the approval rests on:** reading, and one targeted build and test run on Linux (below). The new code has never been compiled or run on Windows, and the tests of what this PR is about run only there. So this approval doesn't replace the gate, nor the runs listed below

Line numbers are those of the reviewed commit unless a branch is named.

## Findings

None blocks this PR by itself. Findings 1 to 3 have to be dealt with by whoever lands second.

### 1. Should fix when PR 123 meets this one: the watcher merges without a conflict, and is then wrong

`src/app/fs_monitor.hpp`. This PR keeps paths that Qt can't watch away from the watcher (`watchable()`, line 29, used at line 144). PR 123 adds a second place that registers a photo, `nextImage()` (its lines 237 and 240), and that one doesn't ask. After the merge, a step to the next photo in a folder that ends in a dot or a space, or at a very long path:

- registers the photo with Qt, which watches the neighbour's photo instead or nothing at all;
- reports the folder as badly watched, because `covered` is never true there. The viewer then shows "Folder monitoring is degraded" until the next full look.

**Needed:** ask `watchable()` in `nextImage()` too, and count a path that can't be watched as no gap in the coverage, as the full look does. No test of either PR sees it, so add one that steps through such a folder with a neighbour.

### 2. Should fix when PR 123 meets this one: a test no longer compiles, and one conflict

- `tests/long_paths_tests.cpp:748` calls `snapshot().files.at(0)`. PR 123 makes `files` a `SharedFiles`, which has no `at()`. Use `[0]`.
- `src/core/navigation.cpp:86` is the only conflict. Both changes are needed: `needsOtherForm(directory)` from this PR, and the choice of `directory_options` by `failed` from PR 123. With `ambiguousName(directory)` from the other side, the `\\?\` form would reach the list of photos in folders from 240 characters on. `reading` in `long_paths_tests` would show that.

### 3. Should fix when PR 126 meets this one: the same line twice

Both PRs leave a refused name out of the batch in `recordAhead` (`src/app/copy_move_service.cpp:1895` here, line 1906 in PR 126). The merge has no conflict and keeps both. Keep the one of this PR: it comes before `QFileInfo` is asked, which would describe the neighbour. While both are there, switching one off fails no test, so the fail-before run for that line means nothing.

### 4. Minor: a fail-before hint in the handoff doesn't work

`docs/handoff/LONG-PATHS-2-HANDOFF.md:167` says that `theOriginalGoesAfterTheCrash` fails when recovery's `look()` asks by the plain path. By reading, it passes: `snapshotTarget()` adds the `\\?\` form for a dot folder itself, and at a long path the original isn't found, which is what the test expects. That change should fail `aCopyKilledAtAnyStep(long)` instead (M9 below). To see `theOriginalGoesAfterTheCrash` fail, switch off the rule it checks (M10).

### 5. Minor: a result at a very long destination has no test

`identityAt` (`src/app/copy_move_service.cpp:1907`) was changed to the wide probe. No test copies a folder to a destination of 260 characters or more with a journal, so M8 below is expected to survive. A row in `long_paths_journal_tests.cpp` would close it.

### 6. Minor: folders of a cloud service

The look into a folder before a delete now also lists folders that a cloud service keeps (`src/core/file_operations.cpp:218`). It opens no file, so by reading no photo is downloaded. Whether listing a folder that isn't on the PC yet makes the service fetch its list, and what happens offline, needs a real cloud folder. If it can't be listed, the item is refused.

## Checked by reading

| Area | Result |
|---|---|
| Blocking findings and "should fix" of the first review | All answered in code, each with a test |
| Delete, as a whole | The checks of both sides are kept, in the order identity, then the look into the folder. The platform code still compares the item right before the call, and still refuses anything that wouldn't go to the Recycle Bin |
| Records for the crash journal: `intentFor`, `identityAt`, `journalSnapshot` | They describe the photo itself. The path is stored without the prefix. Recovery decides by identity |
| The line in `recordAhead` | The refused file is reported by its own name with "UnsupportedPath", its folder ends as incomplete, and all others are copied. In a move, that file and its folder stay |
| Copy out of a dot or space folder | Only a confirmed single file with a proven identity, and only as a copy. The original is never removed |
| `systemPath()` and the forms built by hand | Applied once; a path that has the prefix stays as it is. Followed for drive, share, `\\?\`, `\\?\UNC\`, `\\.\` and relative paths. None reaches the interface, the settings or the journal |
| Sorting by date taken and dimensions | Cloud-only photos stay unread |
| Linux | The helpers return the path itself; no change in behaviour found |
| New code read like a compiler | Includes, signatures, names, macros, linked sources: nothing found. GCC has since accepted the shared part |
| Tests | Files only inside folders of their own, no fixed sleeps, deadlines of 10 s or more, only a counting trash. The child process that is killed is always the test's own |

By script: the list in `tests/path_writes_tests.cpp` agrees with the sources (45 rows, 131 places, no difference). The script is a copy of the test's rules in Python; the test itself has since passed on Linux. The script also passes on both trial merges below, apart from the conflict.

## Meeting other PRs

Trial merges with `git merge-tree`:

| With | Text | What whoever lands second does |
|---|---|---|
| `main` at `e252d4f1` | clean | Nothing |
| PR 126 (COPY-DURABLE) at `fafb106d` | clean | Finding 3. Its rules for reading a record accept what this PR writes: a copy may have such a source, any other path may not. Run `long_paths_journal`, `long_paths`, `operation_journal`, `operation_journal_service`, `copy_move`, `copy_safety` and `path_writes` on the merged code. A copy has more steps then, so look at the run time of `long_paths_journal` (limit 300 s) again |
| PR 123 (STEP-WITHOUT-LISTING) at `b0658cd1` | conflict in `src/core/navigation.cpp` | Findings 1 and 2. Then `long_paths`, `navigation`, `fs_watch` and that PR's own tests |

## Linux run

The lead had the reviewed commit built with GCC on a Linux test machine, without any patch, and these programs run. I read the log, which holds only the summary of `ctest`:

| Program | Time | What it shows |
|---|---|---|
| `long_paths`, `long_paths_journal` | 0.02 s, 0.01 s | **Only that they compile.** On Linux each has a single test, which skips itself ("Only Windows has these limits"). `ctest` counts that as passed |
| `path_writes` | 0.07 s | It really ran: the list agrees with the sources, as the script had said |
| `copy_move`, `operation_journal_service`, `asset_group`, `meta_roles` | 1 to 22 s | They ran and passed: the shared code still behaves on Linux as these tests expect. Their Windows-only cases skip themselves; the log doesn't count them |

The viewer and the decoder compiled too. So the merge with batch 16 and the new code are accepted by GCC, as far as they are compiled on Linux. The run says nothing about findings 1 to 6, about M1 to M11, or about the code inside `#ifdef` for Windows. The other programs in the list below weren't built.

## What has to run on Windows

1. A build of everything.
2. New: `long_paths_journal`, and `sortingByContent` in `long_paths`. Note the run time of the first.
3. Again: `long_paths`, `long_paths_ui`, `distinct_names`, `handed_paths`, `path_writes`, `file_operations`, `file_operation_service`, `mutation`, `copy_move`, `copy_safety`, `operation_journal`, `operation_journal_service`, `asset_group`, `selection_export`, `meta_roles`, `navigation`, `directory_listing`, `folder_tree`, `fs_watch`, `dialog_frame_ui`, `command_handlers_ui`, `translation_coverage_ui`, `contract_headers`.
4. Fail-before, one change at a time. The lead has a patch file for each; all pass `git apply --check` at the reviewed commit.

| | Switch off | Program | Must fail |
|---|---|---|---|
| M1 | `recordAhead`: the line for refused names | `long_paths_journal_tests` | `aRefusedNameLeavesTheRest` |
| M2 | `intentFor`: narrow probe | `long_paths_journal_tests` | `aCopyKilledAtAnyStep(long)` |
| M3 | Statistics: the line with `sourcePathBytes` | `long_paths_journal_tests` | `aCopyKilledAtAnyStep` (dot; dot, neighbour) |
| M4 | `journalSnapshot`: narrow probe | `long_paths_journal_tests` | `aNewFolderAtALongPath` |
| M5 | `buildTransferPlan`: the check for a missing file number | `long_paths_journal_tests` | `aPhotoWithoutAFileNumber` |
| M6 | `unchanged()`: plain path in both calls | `long_paths_tests` | `sortingByContent` (3) |
| M7 | `remoteNow()`: plain path | `long_paths_tests` | `sortingByContent` (3) |
| M8 | `identityAt`: narrow probe | `long_paths_journal_tests` | Nothing, see finding 5 |
| M9 | Recovery's `look()`: plain path | `long_paths_journal_tests` | `aCopyKilledAtAnyStep(long)` |
| M10 | Recovery: keeping an unfinished copy whose original is gone | `long_paths_journal_tests` | `theOriginalGoesAfterTheCrash` (3) |
| M11 | The second look before a delete | `long_paths_tests` | `folderThatCantBeRead`, `longPathMadeAfterTheConfirmation`, `shortNameOfALongFolder` |
| M12 | The identity check before a delete | `file_operations_tests` | the checks for a replaced or changed file |

M11 and M12 show that solving the conflict in the delete code kept both sides.

## Unverified

- Until the Windows gate: that the code compiles with MSVC, and everything under "What has to run on Windows"
- A share on another machine, a real cloud folder, a PC whose long path setting is off
- The full suite and the hosted jobs: every commit has `[skip ci]`
