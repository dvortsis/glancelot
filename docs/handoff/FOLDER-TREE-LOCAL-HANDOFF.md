# FOLDER-TREE-LOCAL handoff: the current folder beyond the tree's listing limit

For the lead and a fresh reviewer. Implementer: a Claude Code (Opus) subagent on the lead's Windows PC. It did not review this packet.

| | |
| --- | --- |
| Branch | `claude/fix-folder-tree-local` |
| Base (exact) | `aba84eb3d82b094ea78ea6cea0f52b8b4cfd68b7` (`origin/main`), not stacked |
| Code tip | `7ccd5c8924af2316eafc38df1f5eb1ca6a6fa887`; the commit that adds this file changes nothing else |

## Problem and cause

On this PC, `folder_grid` failed 4 tests and `input_ui` failed 3 and timed out (`docs/verification/E6-REVIEW.md` on `claude/review-e6`). `main` fails the same seven tests here, so PR 25 did not cause it.

This is a product bug that this PC's temp folder exposes. `FolderTreeModel` lists at most `kMaxChildren` (2000) folders per parent. When the folder on the way to the current one was not among them, `processReveal()` gave up and `currentRow` stayed -1. The user sees a tree with no current folder. It happens with any photo folder that sits among more than 2000 others.

The tests create their media in `%TEMP%`, which has about 5,136 subfolders here. Windows lists them by name, and the `grid_ui_tests-*` and `input_ui_tests-*` folders start at positions 2489 and 2672.

## Evidence: one factor changed

Same `main` binaries, `treeDeleteKeyMatchesItsMenuOnARoot` (`input_ui`), only `TEMP`/`TMP` changed for the process:

| Temp folder | Subfolders | Result |
| --- | --- | --- |
| this PC's `%TEMP%` | 5135 | fail |
| generated | 0 | pass |
| generated | 2100 | fail |
| the same folder, trimmed | 1900 | pass |

All seven reported tests, `main`:

- **Normal `%TEMP%`:** 4 of 4 grid tests and 3 of 3 input tests fail on the reported checks.
- **Empty temp folder inside the worktree:** none fails on the reported check. Two fail at a later step; see "Unverified".

The seven tests also ran much faster with the fix: 9 s against 159 s for the grid set and 6.5 s against 175 s for the input set. The slow runs are why `input_ui` hit its 240 s limit.

Path case, the Qt reinstall, drives and load were not needed to explain the failure: the binaries, Qt and machine were the same in every row above.

## Change

- `src/app/folder_tree_model.cpp`: when the next folder on the way to the current one is missing from a cut-off listing, one worker job checks that single path. If it is a real folder and not a link, its row is added in natural order. At a limit it replaces another child, preferring one that is not open. The parent stays marked `Truncated`.
- A cut-off parent that was closed opens again for a reveal, as other parents already do.
- `tests/folder_tree_tests.cpp`: three tests that use an injected lister, so they do not depend on the temp folder.

## Fail-before evidence

Each row rebuilt `folder_tree_tests` with only that change to the product file.

| Product file | Failing test |
| --- | --- |
| base (`aba84eb`) | `currentFolderBeyondTheListingLimitIsRevealed` |
| no eviction at the limit | the same |
| evicts the last child even if open | the same |
| closed cut-off parent stays closed | the same |
| no check that the folder is usable | `unusableFolderBeyondTheListingLimitIsNotAdded` |
| new directory does not cancel the check | `supersededRevealBeyondTheListingLimitAddsNothing` |

The last two tests pass on the base. They guard the new code and do not reproduce the bug.

## Grant check

`git diff --name-only aba84eb..<tip>`: `docs/handoff/FOLDER-TREE-LOCAL-HANDOFF.md`, `src/app/folder_tree_model.cpp`, `tests/folder_tree_tests.cpp`. The task asked for the smallest correct fix. No shared header, CMake, workflow or lead script changed, and neither did the grid or input UI tests.

## Test results

`ctest -R '^(folder_tree|folder_grid|input_ui)$'`, once, under the gate lock, on the code tip, with the normal crowded `%TEMP%`:

```
HEAD 7ccd5c8924af2316eafc38df1f5eb1ca6a6fa887 dirty=1 TEMP=C:\Users\dvort\AppData\Local\Temp subfolders=5133
1/3 Test  #9: folder_tree ......................   Passed   10.62 sec
2/3 Test #12: folder_grid ......................   Passed  230.72 sec
3/3 Test #13: input_ui .........................   Passed   81.65 sec
100% tests passed out of 3
Total Test time (real) = 323.17 sec
folder_tree: Totals: 32 passed, 0 failed, 0 skipped, 0 blacklisted, 10502ms
folder_grid: SKIP   : GridUiTests::topBarReviewCaptures() Set GLANCELOT_REVIEW_CAPTURE to write captures.
folder_grid: SKIP   : GridUiTests::reviewCapturesMixedFolder() Set GLANCELOT_REVIEW_CAPTURE to write review captures
folder_grid: SKIP   : GridUiTests::reviewCapturesCombined() Set GLANCELOT_REVIEW_CAPTURE to write review captures
folder_grid: SKIP   : GridUiTests::deleteReviewCaptures() Set GLANCELOT_REVIEW_CAPTURE to write review captures
folder_grid: Totals: 74 passed, 0 failed, 4 skipped, 0 blacklisted, 230535ms
input_ui: SKIP   : InputUiTests::reviewCaptures() Set GLANCELOT_REVIEW_CAPTURE to write captures.
input_ui: Totals: 33 passed, 0 failed, 1 skipped, 0 blacklisted, 81391ms
```

`dirty=1` is this file, not yet committed.

## Failure and cancellation cases

Covered: a missing folder, a missing parent, a file, a check overtaken by a newer folder, a cut-off parent that is already open or was closed, and the child limit.

## Decisions taken

- **Limit unchanged.** Raising `kMaxChildren` changes a frozen header and only moves the threshold.
- **Tests keep using `%TEMP%`.** Pointing them elsewhere would hide the bug.
- **`src/core/link_policy.hpp` included from `src/app`,** as `perf_context.hpp` already is. `childFolders()` applies the same policy but would read the whole folder.

## Unverified

- Directory links: this account cannot create one, so that case logged `UNVERIFIED` here. The test covers it where links can be created.
- The 20,000-row limit has no test of its own on this path.
- With the empty temp folder inside the worktree, two tests failed on `main` at a later step. `treeTrashRowRunsTheDeleteCommandOnTheCursorFolder` compared `glancelot` with the `Glancelot` I had typed in the temp path; the folder on disk is `glancelot`. `treeRowClickEnterAndChevron` did not find the `album` row (`rowFor`); I did not find out why. Both pass with the fix and the normal `%TEMP%`.
- Linux, and hosted Windows, until the PR's CI has run.

## Open questions for the lead

None.
