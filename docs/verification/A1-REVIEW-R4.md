# A1 fourth review: fix diff 5018b8f..7fbee60

**Verdict: CHANGES REQUIRED**

- **Reviewed head:** `7fbee60b9bdb4ccc3fe53b5a2601f545bd198721` (`claude/a1-perf-enum`, PR 7).
- **Scope:** `git diff 5018b8f 7fbee60`, including the conflict resolution in merge `56f4a02` (parents `5018b8f` and `main` at `15a8fe8`).
- **Reviewer:** fresh context; I did not write this code. Windows 11, MSVC, Qt 6.8.3, offscreen with the software backend, `build-review-a1-r4`.
- **UI skills:** `application-interface-design` and `motion-ui` read. The change adds no animation. The relevant principle is that content must not move by itself.

The round-3 fixes work: R3-B1, R3-I2, the renumbering bug, the merge and the Linux test changes are all sound. One finding blocks. Fixing R3-I1 in the test hides a product fault: the "one line" of drift adds up with every tick, and a scrolled view ends up several screens from the row the user was looking at.

## Round-3 findings

| Finding | Status | Evidence |
| --- | --- | --- |
| R3-B1, first frame with a filter on | **Fixed** | The committed test passes. With `onCountChanged: panel.restoreAfterReset()` removed, both filter rows fail at 397 lines. |
| R3-I1, one line off | **Diagnosis right, conclusion wrong** | The definitive order does keep the row in view. The drift before it is a product fault and accumulates: **R4-B1**. |
| R3-I2, selection count lag | **Fixed** | `selectedArrived` flags the tick. The committed model test passes. |
| Renumbering, row 920 for 1000 | **Fixed** | See below. |

## Blocking

### R4-B1. While folders arrive, a scrolled view drifts further with every tick (medium)

`ui/PhotoGrid.qml:303-331`: nothing holds the view across an arrival tick. The view relies on GridView's own compensation.

**What happens.** GridView compensates an insert above the view by whole lines. When a tick's folder count is not a multiple of the column count, the remainder is lost. The next tick starts from the shifted view, so the losses add up. The handoff's open question 1 says "at most one line per tick", which is literally true. It does not say that the ticks accumulate, and the lead was asked to accept it on that basis.

`zDriftOverManyTicks`, unmodified product code. The user scrolls to row 600, then 29 ticks of 64 rows arrive. The numbers are lines between that row and the top of the view, after each tick:

```text
columns 6, visible lines 3.3
folders/tick  9: 0 1 1 2 2 3 3 4 4 5 5 6 6 7 7 8 8 9 9 10 10 11 11 12 12 13 13 14 14
folders/tick 10: 0 1 2 2 3 4 4 5 6 6 7 8 8 9 10 10 11 12 12 13 14 14 15 16 16 17 18 18 19
folders/tick 11: 0 1 2 3 4 5 5 6 7 8 9 10 10 11 12 13 14 15 15 16 17 18 19 20 20 21 22 23 24
folders/tick 12: 0 for every tick (a multiple of the 6 columns)
folders/tick 13: 0 0 0 0 0 1 1 1 1 1 1 2 2 2 2 2 2 3 3 3 3 3 3 4 4 4 4 4 4
folders/tick 15: 0 1 1 2 2 3 3 4 4 5 5 6 6 7 7 8 8 9 9 10 10 11 11 12 12 13 13 14 14
```

The multiple-of-six row is the control: it confirms the rounding explanation.

**Why it blocks.**
- 24 lines is about seven screens here, and it is permanent: the definitive order then faithfully keeps the wrong place.
- Rounds 2 and 3 blocked on the wrong page for a single frame. This one stays wrong.
- It is worst on a slow share, which this packet is for: rows flush every 100 ms for as long as the listing takes.

**Limits.**
- It needs a folder with subfolders spread through the listing, and a user who has scrolled while it loads.
- On a fast local disk the window is short. The 100k trace here had 17 insert signals, within about 390 ms.
- An untouched grid does not drift. In `zPlacedPhotoStaysInView` the open photo, once placed, moves back and forth by one line but stays in view through all 29 ticks and after settling, at 9, 10, 11, 12 and 15 folders per tick. I measured this and did not trace why it stays bounded.
- A cursor elsewhere does not help. After scrolling away from the placed photo, 10 folders per tick again drifted 19 lines. The view is not pulled back to the cursor.

**Fix.** Choose one row when the user stops scrolling and keep that same row across ticks. Choose again only when the user moves the view. Picking the top row afresh on every tick accumulates in the same way.

`A1-REVIEW-R4-trial-fix.patch` does this in about 30 lines: it remembers the row at `rowsAboutToBeInserted` and restores it on the model's `countChanged`, in the same call and before any frame. With it, the worst drift is 1 line in every row above and never grows, the untouched photo no longer moves at all, the scrolled-away case reads 0 on every tick, and the whole `perf_enum_ui` suite passes (59 passed, 0 failed, 1 opt-in skip, my probes included). It is a trial, not a finished change. Still to check:
- a tick during a flick or a scrollbar drag, since setting `contentY` can stop a flick;
- the cost of `forceLayout` against the 6 ms drain budget.

Commit a many-tick test such as `zDriftOverManyTicks`. The committed tests hold once and release, so they see one or two folder ticks and cannot catch this.

## Important

### R4-I1. With a filter on, a view at the top is thrown to the far end by the definitive order

`ui/PhotoGrid.qml:218-223`. `onLayoutChanged` restores only if `saved.scroll > 0 || saved.cursorVisible`, with the comment "at the top stays at the top". `restoreAfterReset` has no such check. If the user scrolls down and back up, with no cursor in view:

```text
filter off (layout change): row at top 0,    old top row now at 2935 of 3000
filter on  (reset):         row at top 2934, old top row now at 2935 of 2999
```

By reading, `5018b8f` had the same result through its deferred restore, so this is not new in this diff. It is still A1's, because A1 is what shows rows before the definitive order.

**Required in this round, with R4-B1.** It is one guard in a function this round added: when `fileGrid.arriving`, skip the restore at scroll 0 with no visible cursor. Leave settled refreshes alone. The trial patch includes it, and both cases then stay at row 0.

## Non-blocking

- **R4-N1. The handoff understates the drift.** Correct open question 1, the R3-I1 row and the matching "Decisions taken" entry. The comment in `checkTheDefinitiveOrderKeepsTheView` can stay: it is true of the definitive order.
- **R4-N2. Footer number format.** See question 2.

## What I checked

**The `countChanged` restore.** `restoreAfterReset` consumes its saved position once, so an ordinary insert's `countChanged` does nothing, and the `Qt.callLater` fallback does nothing after a normal reset. `zResetPaths` compared the position straight after each reset with the position after everything queued had run:

| Path | Result |
| --- | --- |
| Kind filter; clearing a filter | On the anchor's line at once (rows 1500 and 1027), no later move |
| Text filter that keeps the anchor | No later move. The anchor landed on the first line, so this case does not tell a restore from a plain reset |
| Text filter that drops the anchor | Old scroll offset, clamped to the end, no later move |
| Filter with no match, then cleared | 0 while empty, then back on row 1500 |
| Nothing to anchor, at the top | Stays at 0 |
| Scroll made straight after a reset | Kept; nothing queued undoes it |
| Another folder opened while a filtered listing arrives | Starts at the top of the new folder; no position carried over |
| Folders above, filter on | Committed test passes; `forceLayout` in `onModelAboutToBeReset` runs while the old rows are intact |

**Renumbering.** `endProvisional()` now runs after the about-to signal in `applyFilter(true)`, `reorder`, `reset` and `release`, and with the index swap in `updateMetadata`. Every path that replaces the index ends the provisional state, and a filter changed during arrival correctly leaves it on. Moving the call back before `beginResetModel` in `applyFilter` makes `rowsReadTrueAsTheDefinitiveOrderIsAnnounced` fail with "the cursor reads row 920". An in-place merge still has a lagging index between its own row signals, as on `main`.

**The merge.** `git show --remerge-diff 56f4a02` shows conflicts in two files only.
- `CMakeLists.txt` keeps both test includes.
- `ui/PhotoGrid.qml` keeps all of `main`'s EN-07 branches. The only change is `settleByUser()` before the four selection commands. It now runs only when the command acts on the grid, which is better than before.
- `ui/Main.qml` differs from `main` only in the A1 footer expression, so no EN-07 handler was lost. `command_handlers_ui` passes.

**The test changes.**
- `trace10k` still checks the half-time ratio on Windows, under `Q_OS_WIN`: first row at 42 and 50 ms of 411 and 407 ms. The Linux reason is sound, and the ordering checks stay on every platform.
- `definitiveOrderDoesNotWaitForIdentityProbes` is stronger: it holds the probes and requires the order to land meanwhile.
- The one-line slack in `definitiveOrderBeforeAnyFrameKeepsTheVisibleRow` is right for a row chosen before the release.
- The A1 test changes add no fixed sleep.

## The handoff's open questions

1. **Can the visible row move by one line while rows arrive above it?** One line in total is acceptable: when the insert is not a multiple of the columns, the row changes column and may have to change line. One line per tick is not, because it accumulates. That is R4-B1.
2. **"1,024" while loading, "1024" once settled.** Use the grouped form everywhere: the same count should not change format when loading ends, and the grid's header already groups. It does not block. Since another round is needed, I suggest the lead grants the two settled branches of that same expression in `ui/Main.qml` now, with `theFooterSaysSoFarWhileRowsArrive` updated. Otherwise it belongs in PR 2.

## ctest output

Unmodified head, in a build slot, with other sessions building:

```text
1/9 Test  #4: directory_listing ................   Passed   33.12 sec
2/9 Test  #7: viewer_acceptance ................   Passed   14.68 sec
3/9 Test #16: directory_model ..................***Failed   85.46 sec
4/9 Test #20: grid_search ......................   Passed    0.44 sec
5/9 Test #21: grid_density .....................   Passed    0.27 sec
6/9 Test #26: fs_watch_ui ......................   Passed    7.52 sec
7/9 Test #30: filter ...........................   Passed    4.85 sec
8/9 Test #51: command_handlers_ui ..............   Passed  138.58 sec
9/9 Test #53: perf_enum_ui .....................   Passed  201.80 sec
89% tests passed, 1 tests failed out of 9
```

The failure is a timing check under load, `largeInterleavedRefreshStaysResponsive`: "GUI thread stalled 383 ms on interleaved inserts", limit 250. Rerun once under the gate lock, it passed:

```text
1/1 Test #16: directory_model ..................   Passed   23.18 sec
```

`perf_enum --repeat until-fail:10`, under the gate lock: 10 of 10.

```text
Passed 51.19, 46.76, 56.51, 44.11, 44.03, 43.72, 44.66, 43.68, 51.05, 52.31 sec
100% tests passed out of 1
Total Test time (real) = 478.06 sec
```

`perf_enum_ui --repeat until-fail:5`, in a build slot: 5 of 5, so six passes in all with R3-I1's test in them.

```text
Passed 186.71, 130.47, 104.90, 88.06, 86.56 sec
100% tests passed out of 1
Total Test time (real) = 596.73 sec
```

`pr_guard.py` from the head, against `origin/main`: `code=True, 0 error(s)`. Hosted checks on this head, the `viewer` job included, are green.

## Not verified

- `folder_grid` and `input_ui`, skipped as instructed: they fail an unrelated folder-tree check on this PC. I did not look into whether A1 is involved. The hosted job ran them green on this head.
- These suites from the handoff were not run here: `translation_coverage_ui`, `stack_confirm_ui`, `recovery`, `recovery_startup`, `recovery_process`, `tabs_recovery`, `fs_watch` and `fs_watch_budget`. Only the hosted `viewer` job covers them on this head.
- A real slow share, a real display, a GPU, or the threaded render loop. The drift was measured through the enumeration seam.
- The trial patch during a flick or drag, its cost at 100k rows, and any suite other than `perf_enum_ui`.
- The implementer's other mutations. I repeated two.
- The full suite and `docker build`, which belong to the gate.

My probes are in `A1-REVIEW-R4-scratch-tests.patch` (names start with `z`). Both patches apply to `7fbee60` with `git apply`.
