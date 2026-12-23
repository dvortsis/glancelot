# A1 seventh review: PR 7 at 07b660c, the fix for R6-N1, N2 and N3

- **Verdict: CHANGES REQUIRED.** Two blocking findings: an ordinary click and an ordinary double-click can be lost. I found no wrong file in ordinary use; R7-N2 describes one that needs two grid toggles inside a double-click.
- **Reviewed:** `git diff bbfbcb437c8100bb6c2f01b218e5a9593839704a 07b660c12328a7c71ca0dd4d984bfc9c92e84cac`
- **Reviewer:** fresh context, wrote none of it, reviewed no earlier round. Windows 11, MSVC, Qt 6.8.3, offscreen, software backend, synthetic input, generated media
- The probes ran on this head, on `bbfbcb4`'s `ui/PhotoGrid.qml` and on `main`'s (`c46cd04`, unchanged on `main` since), with two exceptions: the table in R7-B2 (b) has no `bbfbcb4` run, and the sixth review's matrix ran on this head only.

## Blocking

### R7-B1. A click is lost when a tick pushes the pressed item out of the view

`ui/PhotoGrid.qml:978`, new in this fix:

```qml
onCanceled: if (fileGrid.pathAt(cell.index) === cell.path) panel.pressedOn = null // not when the rows took the item away
```

The check assumes that an item taken away by the rows no longer has its file in its row. That holds for the definitive order. It does not hold when a tick inserts folders above the item: the view releases the item because it is now out of sight, and its row and file still agree. The press is treated as cancelled, and the release does nothing.

Steps: open a folder that is still being listed and stay at the top. Press a file, let one tick bring enough folders to push it out of the view, let go. Nothing is selected. Ctrl+click is lost the same way.

```text
folders in the tick       4..20    24, 32, 48      (tiles, 6 columns)
this head                 selected nothing selected
bbfbcb4                   selected selected
main                      selected nothing selected

folders in the tick       4, 8     12 to 48        (details)
this head                 selected nothing selected
bbfbcb4                   selected selected
main                      selected nothing selected
```

This is a regression from the approved `bbfbcb4`. It isn't rare: the top is where every folder opens, folders sort above files, a batch holds up to 2048 rows, and one arrives about every 100 ms, which is as long as a click. The committed cases stop at 10 folders in tiles, so the item never leaves the view.

**Tried, works:** also require that the item is still where it was pressed.

```qml
onCanceled: if (fileGrid.pathAt(cell.index) === cell.path && panel.pressedOn
                && Math.abs(cell.mapToItem(grid, 0, 0).y - panel.pressedOn.y) < 1) panel.pressedOn = null
```

With it, every row above selects the file, and `aCancelledPressSelectsNothing`, `aClickSelectsTheFileThatWasPressed` and `aDragSelectsNothing` pass. Please add cases with 24 or more folders in tiles and 12 or more in details.

One gap I didn't test: if a tick moves the item but leaves it in view, and the system then cancels the touch, this condition no longer sees a cancel. The file could be selected, which is R6-N2 again. Please cover that case too.

### R7-B2. A double-click right after scrolling still fails when the file under the pointer changes during it

Two places in `ui/PhotoGrid.qml` drop the first press, and the second press then only selects:

- `endPress`, line 328, `clickedOn = fileAt(x, y) === target.path ? target : null`: another file is under the pointer at the first release.
- `doubleClickAt`, line 352: the file changed after the release, so the two presses are on different files.

There are two ways to get there. `main` opens a photo in both.

**a. A tick arrives while the first press is down.** Scroll during a listing, then double-click. In tiles, one new folder is enough.

```text
                               first press  second press  this head            bbfbcb4   main
tiles, wheel, tick of 1        f02393       f02392        selects f02392       same      opens f02392
tiles, wheel, tick of 3        f02393       f02390        selects f02390       same      opens f02390
tiles, wheel, tick of 10       f02393       f02389        selects f02389       same      opens f02389
```

A flick gives the same result. A tick *between* the two clicks is handled: `f02393` opens. An ordinary press has the same protection through `stillOn`, which also accepts the item's old place.

**b. The view is still coasting. No listing is needed.** A press doesn't stop a wheel movement, as the comments and the handoff say it does: the view went on for up to 60 px while the button was down. Within about 80 ms of a notch the pointer can therefore be on another row by the release or by the second press. Details rows are low, so it shows there most.

```text
one notch, a wait, two clicks 160 ms apart, pointer still; pointer at 20, 50 and 80 % of the item
                      this head                      main
details, 0 ms         0 of 3 opened                  3 of 3
details, 40 ms        0 of 3                         2 of 3
details, 80 ms        2 of 3                         2 of 3
details, 120-240 ms   9 of 9                         8 of 9
tiles, 0 ms           2 of 3                         3 of 3
tiles, 40 ms          2 of 3                         3 of 3
tiles, 80-240 ms      12 of 12                       12 of 12
```

Six of this head's nine failures are this finding: the file changed between the presses, in five of them by the first release (in one it then changed again), and in one only after it. In the other three, and in all three on `main`, the view kept the second press as well, so nothing could open. That is Qt's behaviour and not part of the finding.

**Suggestion.** The two causes need different answers.

- For (a), use `stillOn(target, x, y)`. I tried it: all timed tiles cases, and the timed details cases, then open the first press's file, and the three new test functions still pass.
- For (b), that alone is wrong: it opened `f00588` with the pointer on `f00589`, because the user's own scroll moved the view. What is needed: if the pointer hasn't moved, and only the view's own movement changed the file, the double-click opens the file under the second press. Noting the file at the first release isn't enough, because the view can move on after it. I haven't tried a fix for this.

Please add a test for each, with real time passing between press and release. Sent back to back, the events hide (b).

## Notes, not blocking

- **R7-N1. Ctrl or Shift on a quick second press does nothing.** Scroll, then Ctrl+click twice on one photo. The first press only stops the view. The second is now taken as the end of a double-click and dropped (`doubleClickAt`). `bbfbcb4` selected the file; `main` drops it too. If the first press only stopped the view, leave a second press with Ctrl or Shift to be an ordinary click.
- **R7-N2. A noted file survives leaving the grid.** Click a photo, leave the grid and come back, click the same spot, all within the double-click interval. `f00588` opens with the pointer on `f00582`. `bbfbcb4` does the same for an ordinary click, and `main` opens `f00582`. The fix makes it possible after a stopping press too. After a folder change the second click does nothing at all. A person would hardly manage either in time. Clearing `pressedOn`, `clickedOn` and `stoppedOn` when the grid is hidden or the folder changes ends both.
- **R7-N3. Touch.** Two quick taps after a flick select the photo and don't open it. `bbfbcb4` and `main` do the same.
- **R7-N4. Test gaps.** See the survivors below.

## What I checked

**The stopping press itself** selects nothing: wheel, flick, slow end of a flick and touch, tiles and details. `bbfbcb4` and `main` do the same.

**The second press after it,** 122 cases in tiles and details. Rows that open apply to the wheel and a flick; for touch see R7-N3.

| Second press | Result on this head |
| --- | --- |
| Same photo | Opens, except R7-B2 |
| Same photo, with 2 to 4 px of hand movement | Opens with real time between the events, 8 of 8. Sent back to back after a wheel notch, nothing happens, and the same on `bbfbcb4` and `main` |
| Neighbour | Selects the neighbour, opens nothing |
| Gap between two tiles | Nothing |
| After more than the double-click interval | Selects |
| Right click, then left click | The menu opens on the pressed photo, then a plain select |
| Released on another item | Opens nothing |
| Another notch in between | Opens nothing |
| A dialog opened and closed, or focus lost and regained | Opens the same photo, which is under the pointer |
| Touch cancelled, then a tap | Selects |

**State left behind.** Every press resets `pressedOn` and `stoppedOn`, so only `clickedOn` can be stale, and only a press that Qt reports as a double-click reads it. A click on a dialog's Cancel button followed by a click on the photo behind it selects the photo; `main` opens it. If that photo was also the last one clicked, it opens, as on `main`. See also R7-N2.

**Rows move under an ordinary click.** The sixth review's matrix (4 views, 3 changes, 6 actions) passes again: 144 of 144. In 13 cases the same file stayed under the pointer, so they prove little.

**The two survivors the handoff names are real guards, not dead code.** I made the definitive order destroy the pressed item first.

| Guard | With it | Without it |
| --- | --- | --- |
| `!inputEnabled` in `releaseAt`, then a dialog opens | Selection stays | The pressed file is selected behind the dialog |
| `pressedOn = null` in `onMovementStarted`, then the user scrolls | Nothing selected | The pressed file is selected |

Keep both, and add these two cases.

**Mutations.** 16, each against `aDoubleClickBesideAWheelNotch`, `twoClicksOnTwoFilesOpenNothing`, `aCancelledPressSelectsNothing` and `aDragSelectsNothing`. The committed tests caught 9.

| Mutation | Result |
| --- | --- |
| `q2` a press in a gap is noted | Caught |
| `q7` a scroll between the clicks is not noted | Caught |
| `q8` the stopping press selects | Caught |
| `q9` any second press counts as the same file | Caught |
| `q10` another file chosen in between is ignored | Caught |
| `q11` the layout is not compared | Caught |
| `q12` a cancel is ignored | Caught |
| `q14` the stopping press is not noted | Caught |
| `q15` the first click's place is ignored | Caught |
| `q13`, `q16` the two guards above | Caught only by my probe |
| `q1` `endPress` keeps the file wherever it is let go | Survived: the line behind R7-B2 has no test |
| `q3` a new press keeps the old one | Survived |
| `q4` a scroll keeps the stopping press | Survived |
| `q5` no check that the left button is still down | Survived |
| `q6` a double-click with Ctrl or Shift opens | Survived |

I ran the survivors against these four functions only. Each of the 13 new cases can fail: 11 failed under at least one of these mutations. The other two, "one file: click, notch, click" and "a dialog opened", fail on `bbfbcb4`'s grid according to the author's `mutations-review6.txt`; I didn't repeat that run.

**Sleeps and cost.** The diff adds no `qWait` and no `sleep`. Nothing new runs in a tick. A delegate gets one more signal handler; `cellLayout` is one string for the whole grid, rebuilt only when the size changes.

**Batch 4.** `lead/integrate-4` (`ca62962`), now on `main`, doesn't touch `ui/PhotoGrid.qml`. Its `modalOpen` adds `transferFlow.modal`, which reaches the grid through `inputEnabled`, so the new copy and move dialog is covered. `Filmstrip.qml` uses none of this code.

**Suites on the unmodified `ui/PhotoGrid.qml`,** committed functions only, performance cores, in a build slot:

```text
perf_enum_ui      Totals: 111 passed, 0 failed, 2 skipped, 0 blacklisted, 406747ms   (limit 800 s; other builds were running)
literal_text_ui   Totals: 79 passed, 0 failed, 0 skipped, 0 blacklisted, 22856ms
probes            Totals: 230 passed, 9 failed, 0 skipped, 0 blacklisted, 664607ms
                  8 are R7-B1. The ninth was my expectation: a press dragged away and back to the same item selects it, as at bbfbcb4
hosted CI         ci-ok, guard, core (both), fuzz-smoke, linux-viewer (27m20s), viewer (49m18s): pass
```

All 13 new cases are in that `perf_enum_ui` run. It took 172 s in the hosted `viewer` job.

## Unverified

- `input_ui`, which the author runs.
- Any remedy for R7-B2 (b), and R7-B2 (b) on `bbfbcb4`.
- A touch cancelled after a tick moved the item, with the remedy for R7-B1.
- A real mouse, touch screen, touchpad, display or GPU. How far a view coasts was measured offscreen.
- Cost per tick, by reading only.
- The full Windows gate, which belongs to the tester.

The probes are in `A1-REVIEW-R7-probes.patch`. They contain fixed waits and are not for committing as they are.
