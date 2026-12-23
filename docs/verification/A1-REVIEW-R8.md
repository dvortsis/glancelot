# A1 eighth review: PR 7 at 8f5e19c, one click area for the grid

- **Verdict: APPROVED.** No blocking finding. Two rare wrong-target cases and two test gaps are listed as follow-ups; both cases have a small fix that I tried.
- **Reviewed head:** `8f5e19caa9918d52b245febfb70c4e1af1387311` (code tip `55aa41d16db8b3638c3a57dabbe0cad98ea9f5d4`)
- **Reviewed diff:** `git diff aecf3fb0b33d0df9d2953b40af7ab9342bdc1246 8f5e19caa9918d52b245febfb70c4e1af1387311`
- **The merge `aecf3fb` is clean:** `git merge-tree --write-tree` of its two parents (`07b660c`, `ff56b6c`) gives tree `4f9aea5352cf5aff3f9f8d81e8619bb2507e808d`, the tree that was committed.
- **Reviewer:** fresh context, wrote none of it, reviewed no earlier round. Windows 11, MSVC, Qt 6.8.3, offscreen, software backend, synthetic input, generated media.

Probes ran on this head, on `07b660c`'s `ui/PhotoGrid.qml` ("round 7") and on `main`'s, with the same test program.

## The two findings of round 7

Both are fixed.

- **R7-B1.** A file pushed out of the view under the button is selected on release, in tiles and details (`q5Pushed`). Enter then opens it, and the delete command's targets name it, also after one more tick. Round 7 and `main` select nothing.
- **R7-B2.** After a wheel notch, 36 of 36 double-clicks opened the first press's file, at 0 to 240 ms and at three heights in the item. The view moved 0 px under the button.

## Is it a problem that rows still arrive under a held button?

No. The target is the path taken at the press, and nothing I tried made the click, the double-click, the menu or a later command use another file because of it. The view only looks restless: the pressed item can move or leave the view, and after the release the selected file can be out of sight. Enter and the delete targets still use the right file.

## Follow-ups, not blocking

### R8-N1. Double-clicking an entry of the grid's menu can open an earlier photo

`ui/PhotoGrid.qml:340`, `doubleClick`. Click photo A, right-click it, and double-click "Select all" in the menu. The first press goes to the menu, which closes. The second reaches the grid as the second half of a double-click, and `clickedOn` is still the click on A from before.

```text
                 A        under the pointer   result
this head        f00580   f00581              opens f00580
round 7          f00580   f00581              selects f00581
main             f00580   f00581              opens f00581
```

Opening A is new in this diff: round 7 only selected. It is the photo the user clicked before, not the one under the pointer, and the new selection is replaced. I don't block on it, because it takes a double-click on a menu entry, `main` opens an unasked-for photo with the same gesture, and nothing on disk changes. By reading, any other popup that takes a press without changing `inputEnabled` could do the same.

**Tried, works:** `onContextRequested: forgetPresses()` on the panel. The file under the pointer is then selected. This covers only the grid's own menu. Clearing `clickedOn` at any press that doesn't land on the grid would cover the rest; I haven't tried that.

### R8-N2. A right-click in the frame after a tick can name the neighbouring file

`ui/PhotoGrid.qml:916`. The left press reads the path from the item on screen. The right press asks the view for a row number and looks it up in the model. Between a tick's insert and the view's next layout, the numbers are the old ones and the model is already new. At the top of a folder, with 4 folders in the tick, the item drawn there was `f02945` and the menu's targets, including those for the Recycle Bin, were `f02941`.

It is not new: that line is unchanged in this diff, and round 7 and `main` do the same in this probe. The window is at most a frame per tick, about a tenth of a second apart, and only while a folder fills. The wrong file is visibly selected and named in the menu. It equals what a press one frame later would have hit. So a user can't tell it from having been slightly late, and I rank it as a follow-up. It does break the "a press records its file" rule, and it should be fixed before 1.0.

**Tried, works:** read the path from the item, as the left press does. The probe hit that frame in 4 of 6 runs, with and without the change. On this head the menu named the wrong file all 4 times, and with this change the right one all 4 times:

```qml
onPressedChanged: if (pressed) { const item = grid.itemAtIndex(rowUnder(point)); pressedPath = item ? item.path : "" }
```

### R8-N3. Two parts of the new code have no test

- `notePress` with the path looked up by row instead of read from the item (`m2`): every committed test I ran still passes. My probe catches it, in 4 of 6 runs. `ArrivalFixture::step` always lays the view out, so no test can press in the frame of R8-N2.
- `releaseAt` without `fileAt(x, y) !== target.path` (`m4`): nothing fails. No test moves the pointer along with a file that a tick has moved.

### R8-N4. The time of `perf_enum_ui`

It hides no hang. 192 passed in 518 s here beside other builds; hosted Windows took 246 s and hosted Linux 158 s on this head. A look at it halfway through showed it busy, not waiting.

| Part | Rows | Time |
| --- | --- | --- |
| `aPressDecides` | 64 | 178 s |
| `aClickSelectsTheFileThatWasPressed` | 12 | 36 s |
| `aDoubleClickOpensTheFileOfItsFirstClick` | 12 | 36 s |
| `aCancelledPressSelectsNothing` | 9 | 21 s |
| `aDoubleClickBesideAWheelNotch` | 7 | 19 s |
| `aScrolledViewKeepsItsRowOverManyTicks` | 6 | 17 s |
| Everything else | | 211 s |

Nearly every row costs 2 to 3 s, whatever it does. That is the fixture: starting the whole window took 2.5 to 3.3 s in four measured starts, against 0.1 to 0.2 s for the listing and 0.05 to 0.13 s for the click. Waits and repeats are not the cost.

- **What would help:** keep one window for the rows of a table and list the folder again for each row. The first five tables are 104 rows and 290 s. At my estimate of half a second a row they would take about 50 s, and the suite about 280 s here, beside other builds. Doing the same for the smaller tables should bring it to about 200 s. I didn't build this.
- **What would not:** splitting the program. `scripts/build.ps1` runs `ctest` without `-j`, so the parts would run one after another, and running them side by side would disturb the timing tests.
- `aPressDecides` also overlaps the two tables of 12 for the definitive order. Merging them saves up to 24 rows.

### R8-N5. Small things

- `ui/PhotoGrid.qml:905` still says that left clicks stay with the delegates.
- The A1 row in `docs/WORK-QUEUE.yaml` stops at round 6.

## What I checked

**Clicks, holds and drags.** 89 of 89 rows of round 7's button, touch, fuzz, view-change and wheel probes pass. The fuzz made 122 random clicks, double-clicks and right-clicks while folders arrived: 0 wrong files and 0 lost. Pressing both buttons, a key or "Select all" under the button, a dialog, leaving the grid and another folder under the button all end on the pressed file or on nothing.

**After an odd release** (`q3Stuck`, 12 of 12): the grid hidden, another folder, focus lost, a dialog, a filter, or let go outside, with either button. `pressIsHeld` is false afterwards, and the next press stops the view and selects its own file.

**Under the click area.** An item still shows hover. The accessibility tree returns the item under the pointer, with its name. Focus, the wheel, empty space, the gap between items and the scroll bar work. A press on the bar stops a flick and selects nothing. A finger's tap opens no menu. Tick boxes, dragging files out and rubber-band selection don't exist in this grid.

**A tap that stops a flick** selects nothing, and the tap after it is a first tap, also when a file had been tapped before the flick.

**The two failing probes of round 7.** The author is right about both.

- `yGuard(scroll)` asserts that a wheel notch under the button cancels the click. The new rule says the opposite. A drag still cancels it.
- `yStopTick(tiles tail 10 before)` stops in `stirs`, before any press, because the flick has already ended. In 10 runs each: 0 failures on this head, 2 on round 7's grid, at that same line.

**Mutations.** Ten of my own, each against 34 committed cases, which all pass without a mutation. Six are caught.

| Mutation | Result |
| --- | --- |
| `m1` a right press doesn't stop the view | Caught |
| `m2` the pressed path is looked up by row | Survived, R8-N3 |
| `m3` a press in the gap counts for the item beside it | Caught |
| `m4` only the item's old place counts at the release | Survived, R8-N3 |
| `m5` the cursor is noted as the path clicked | Survived: the two are the same after any click that selects |
| `m6` a right-click on a file that has gone opens the menu | Caught |
| `m7` a double-click doesn't select before it opens | Survived: the file already has the cursor, so the same one opens |
| `m8` a double-click keeps the press | Caught |
| `m9` the click area doesn't let the view take a drag | Caught |
| `m10` a click doesn't end the waiting placement | Caught |

My first run of `m3`, `m7` and `m9` was invalid: Qt's QML cache goes by the file's time, and those copies had the same time as the one before. The table is from a run with the cache off.

**Speed.** One program, the two grids in alternation, order swapped each round, under the gate lock, 4.4 GB free. Median of 5, in ms:

```text
                                       until listed          longest pause of the UI thread
                                       round 7   this head   round 7   this head
10,000 rows, generated source             66        77          14        43
100,000 rows, generated source           333       339          44        47
10,000 real files                        320       323          41        43
100,000 real files                       595       568          53        53
```

No difference that a user could see. The 10,000 generated rows take either about 66 or 77 to 87 ms on both grids, depending on whether a third frame falls inside; this head did so three times of five and round 7 once.

**Scope, sleeps, handoff.** The diff touches `ui/PhotoGrid.qml`, `tests/perf_enum_ui_tests.cpp`, `cmake/PerfEnumTests.cmake` and A1's documents, all granted. It adds one `qWait`, 50 ms to show that nothing moves, marked `sleep-ok`. I found no wrong claim in the new part of the handoff. Its note that no hosted Windows run had finished is out of date: it has, and it passed.

**Suites on the unmodified head,** performance cores, in a build slot (`folder_grid` under the gate lock):

```text
perf_enum_ui               Totals: 192 passed, 0 failed, 2 skipped, 0 blacklisted, 518219ms
folder_grid                Totals: 74 passed, 0 failed, 4 skipped, 0 blacklisted, 252199ms
stack_confirm_ui           Totals: 30 passed, 0 failed, 1 skipped, 0 blacklisted, 188761ms
fs_watch_ui                Totals: 3 passed, 0 failed, 0 skipped, 0 blacklisted, 5571ms
monitor_customization_ui   Totals: 13 passed, 0 failed, 1 skipped, 0 blacklisted, 35361ms
hosted CI on 8f5e19c       ci-ok, guard, core (both), fuzz-smoke, linux-viewer, viewer: pass
```

## Unverified

- A real mouse, wheel, touchpad, pen, touch screen, display or GPU.
- `input_ui` locally on this head. The author ran it on the same grid, and hosted CI passed.
- A second finger during a press.
- How often R8-N2 happens on a real display.
- The full Windows gate, which belongs to the tester.

My probes are in `A1-REVIEW-R8-probes.txt`. They go after round 7's in the test class and use its helpers. They contain fixed waits and are not for committing as tests.
