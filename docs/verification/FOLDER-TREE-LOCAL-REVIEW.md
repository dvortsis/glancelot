# FOLDER-TREE-LOCAL review: the current folder beyond the tree's listing limit (PR 35)

- **Verdict: APPROVED** (no blocking findings, 4 non-blocking)
- **Reviewer:** fresh-context Opus subagent on the user's Windows PC. It did not implement this packet.
- **Reviewed head:** `3cd8831d6eeacdfdcd2d98e67a463a1a7867b0dd` (`claude/fix-folder-tree-local`)
- **Base:** `aba84eb3d82b094ea78ea6cea0f52b8b4cfd68b7` (`main`)
- **Diff:** `git diff aba84eb 3cd8831`: `src/app/folder_tree_model.cpp`, `tests/folder_tree_tests.cpp`, the handoff. All within the grant.

## The explanation is correct (reproduced)

The temp folder held 5,141 subfolders when I counted. In the order Windows lists them, `grid_ui_tests*` starts at position 2491 and `input_ui_tests*` at 2674, both past the 2,000 limit. I built `input_ui_tests` with only `folder_tree_model.cpp` put back to `aba84eb`, and ran `treeDeleteKeyMatchesItsMenuOnARoot` with only `TEMP`/`TMP` changed:

| Temp folder | Subfolders | Result with the base model |
| --- | --- | --- |
| normal `%TEMP%` | 5136-5137 | FAIL twice (before and after the row below), `h.folders.currentRow() >= 0`, 58 s each |
| empty folder in the build directory | 0 | PASS, 2.7 s |

With the fix, all of `folder_grid` and `input_ui` pass in the normal temp folder.

## Blocking findings

None.

## Non-blocking findings

1. **The revealed row is lost when its parent is listed again** (reproduced). `processReveal()` clears `revealKey` once the reveal succeeds (`folder_tree_model.cpp:303`), and `sync()` does nothing while the directory is unchanged (`:401`).
   - *Scenario:* the current folder is one of more than 2,000 siblings and was added by this fix. The user moves a sibling to the Recycle Bin, so `refreshTreeParents()` (`file_operation_wiring.hpp:34`) collapses and expands the parent. Closing and reopening the parent by hand does the same.
   - *Result:* `currentRow` is -1 until the user goes to another folder. My scratch test measured -1 above the limit and 1 below it.
   - `main` never shows the row at all, so this is an incomplete fix and not a regression. Suggested follow-up: when a cut-off listing of the current folder's parent arrives, reveal the current folder again.
2. **No test covers a check that finishes after it was replaced.** Removing `probe.seq != seq` (`:223`) leaves all three new tests green. `supersededReveal...` only covers a check that never started. The code is right: my scratch test for this case passes, and fails with the guard removed. It is worth adding.
3. **The added row shows the name as the viewer spelled it, not as it is on disk** (`:254`). Opening `A 3` for a folder named `a 3` shows `A 3` (reproduced). Matching is not affected and there is no duplicate row. Cosmetic.
4. **Making room can remove the row the keyboard cursor is on** (from reading only). `insertUnlistedChild()` (`:234`) removes the last closed child without knowing the list's cursor, so the cursor can move to a neighbour. Delete always opens a confirmation that lists the target, so nothing is trashed silently. It needs a parent at the limit and a cursor on that last row.

## What I checked

| Area | Result | How |
| --- | --- | --- |
| Insert and remove ranges, sort order, duplicates, row growth | Correct over 40 reveals in one full parent, with mixed case and trailing separators: the count stays at 2,001, with no duplicates and natural order throughout | scratch test with `QAbstractItemModelTester` |
| Stale results | The check carries its own sequence number, and is cancelled by a new directory, a new root, browse mode and teardown | scratch test, mutation, reading |
| Parent closed or listed again during a check | Closed: dropped. Still loading: the listing's completion resumes the reveal | reading |
| UI thread | The existence and link checks run on the pool. `sync()` and `processReveal()` only handle strings | reading |
| Slow or dead paths | A check uses one of the two existing worker slots, so jobs stay bounded. A stuck one holds a slot until the OS returns, as a stuck listing already does. Teardown abandons the pool after 1 s, and the job captures only values | reading |
| Junctions | Neither the junction nor a folder below it is added | scratch test with `mklink /J` |
| Hidden folders | Revealed, as in an ordinary listing, which does not filter them | scratch test, reading |
| UNC | `\\localhost\C$\...` is revealed two levels deep | scratch test |
| Folders without read access | A failed check gives up. A folder that exists but cannot be listed is added, then marked as such by its own listing | reading |
| Closed cut-off parent | It is listed again for a reveal. It cannot loop: with no room left for rows the reveal stops (`:316`) | mutation, reading |
| Folders below the limit | The new branch needs an open `Truncated` parent, so there is no extra job, row change or signal | reading |
| Fixed sleeps | One `msleep(5)` in the injected lister, which holds a worker until released and is marked `sleep-ok`. Every wait has a 10 s deadline | reading |

## Mutations

Each row rebuilt `folder_tree_tests` with only that change and ran the three new tests.

| Change | Failing test |
| --- | --- |
| base model | `currentFolderBeyondTheListingLimitIsRevealed` |
| no removal at the limit | the same |
| insert without sorting | the same |
| closed cut-off parent stays closed | the same |
| no check that the folder is usable | `unusableFolderBeyondTheListingLimitIsNotAdded` |
| `sync()` does not cancel the check | `supersededRevealBeyondTheListingLimitAddsNothing` |
| no sequence check | none (finding 2) |

## Test output

Unmodified `3cd8831`, clean worktree, normal temp folder. `folder_tree` ran three times in a build slot; the other two ran once each under the gate lock, and neither needed a rerun.

```
HEAD 3cd8831d6eeacdfdcd2d98e67a463a1a7867b0dd dirty=0
folder_tree  Totals: 32 passed, 0 failed, 0 skipped, 0 blacklisted, 12127ms
folder_tree  Totals: 32 passed, 0 failed, 0 skipped, 0 blacklisted, 11286ms
folder_tree  Totals: 32 passed, 0 failed, 0 skipped, 0 blacklisted, 12752ms
HEAD 3cd8831d6eeacdfdcd2d98e67a463a1a7867b0dd dirty=0 TEMP=C:\Users\dvort\AppData\Local\Temp subfolders=5135 start=2026-12-21T20:46:48
folder_grid  Totals: 74 passed, 0 failed, 4 skipped, 0 blacklisted, 268270ms
input_ui     Totals: 33 passed, 0 failed, 1 skipped, 0 blacklisted, 78828ms
```

The skips are the opt-in screenshot tests. The scratch tests and mutations ran afterwards, were temporary, and are not in the PR. The worktree was clean again at the end.

## Unverified

- Symbolic directory links: this account cannot create them, so the PR's own case logs `UNVERIFIED`. Junctions were tested and use the same check.
- A remote or dead network share, a folder without read access, and the 20,000-row limit: reading only.
- Scroll position and cursor in the real window when a row is replaced at the limit.
- Linux behaviour. The hosted `core` jobs pass, but they do not build the viewer.
- The hosted Windows `viewer` job was still pending at the verdict. `guard` and both `core` jobs passed. The lead must see `ci-ok` green before merging.
