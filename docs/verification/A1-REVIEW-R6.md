# A1 sixth review: PR 7 at bbfbcb4, the round 5 fix

- **Verdict: APPROVED.** I found no way to make a click, double-click, Ctrl or Shift click, or right-click act on a neighbour because rows moved.
- **Reviewed:** `bbfbcb437c8100bb6c2f01b218e5a9593839704a` (`claude/a1-perf-enum`): `729e127`, `b0e7385`, `569daf9`, and the merge `7e4ecca` (its base on `main` is `c46cd04`)
- **Reviewer:** fresh context, wrote none of it, reviewed no earlier round. Windows 11, MSVC, Qt 6.8.3, offscreen, software backend, synthetic input
- Round 5's blocking finding, R5-B1, is fixed.

## Findings, none blocking

### R6-N1. A double-click soon after a wheel notch no longer opens the photo

`ui/PhotoGrid.qml:725`, `onMovementEnded: panel.clickedOn = null`. It happens in every folder, with no listing running, so it is the one to fix first.

Steps: scroll one wheel notch, then double-click a photo within about 0.3 s. The wheel movement ends between the two clicks and clears the first one. The photo is selected but doesn't open. A second double-click works.

```text
wait after the notch   this head       main's PhotoGrid.qml
0, 60, 150, 250 ms     selected only   opened
350, 600 ms            opened          opened
```

It does nothing instead of opening a wrong file, so under the lead's rule for scroll findings it doesn't block. Suggested fix: keep the first click if the view hasn't moved since it, for example by comparing `contentY`. Removing the line fails none of the eight new test functions (mutation `own4`), so add one with a real wheel event. The committed scroll cases call `movementStarted` themselves.

### R6-N2. A cancelled press still counts as a click

`ui/PhotoGrid.qml:1278-1286`. The passive handler takes any end of the press as a release, unless the left button is still down.

- **Touch:** press a file, then let the system cancel the touch. The file is selected. With `main`'s grid nothing is selected.
- **Mouse:** hold the button on file X, open the rename dialog from the keyboard, then let go. X becomes the selection behind the dialog. With `main`'s grid the selection stays.

Only the file that was pressed is affected. From reading the code, the rename, delete and export dialogs each keep the paths they opened with, and the export dialog also reports that the selection has changed. Suggested fix: clear `pressedOn` when the MouseArea or the handler reports a cancel, and ignore the release while `inputEnabled` is false.

### R6-N3. A layout change between two quick clicks opens the first file

`stillOn` accepts the old place after a Ctrl+wheel zoom or a window resize. Click `f00610`, zoom one step, click again at once: the pointer is on `f00603`, and `f00610` opens. `main` opened `f00603`. The opened file is the one the user clicked first, and the change must fall inside one double-click, so this is minor.

### R6-N4. Test gaps

Six of my mutations survived; see below. No wrong-file action appeared behind any of them.

### Also on `main`, not caused by this PR

- **The menu's Open ignores the file that was right-clicked.** Select `f00002` to `f00004` with a Shift click, right-click `f00003`, choose Open: `f00004` opens. `openGridMenu` (`ui/Main.qml:1417`) leaves the cursor where it is when the item is already selected, and Open uses the cursor. `main`'s grid gives the same result with no listing running.
- **Rename takes the cursor's file, not the selection.** In the same selection, Rename offers `f00004`. `main` does the same. From reading the code, not run: Ctrl-click a file to deselect it, and the cursor stays on it (`directory_entry_model.cpp:661-673`), so Rename then targets a file that isn't selected. `main` has the same code.
- The handoff says the menu acts on paths taken when it opens. That holds for its label only: `delete-selection` reads the selection again when it runs (`ui/DeleteFlow.qml:127`). The confirmation is built from that second reading, so the user sees what will be moved. The two could differ if a kept selection is still arriving while the menu is open. I did not manage to set that up, so it is untested.

These need their own queue row.

## 1. From input to action

The matrix is 4 views (tiles, details, combined, grid in its own window), 2 scroll positions, 3 changes (a tick of one folder, the definitive order, a filter's reset) and 6 actions (click, double-click, Ctrl, Shift, right-click, release elsewhere): 144 cases.

- Tiles, combined and own window: 108 of 108 passed. Rows moved under the pointer in every one.
- Details: 36 of 36 passed. In 13 of them the same file was still under the pointer, because the kept row holds its line, so those prove little. My first details run failed 24 cases because the probe pressed the gap between two rows, where no file is. I corrected the probe and ran them again.

```text
tiles, combined, own window   0 failures in 108 cases
details, corrected probe      Totals: 38 passed, 0 failed, 0 skipped, 0 blacklisted, 161443ms
```

| Path | Result |
| --- | --- |
| Left and right button together, 4 orders, with and without the new order | Acts on a file one of the buttons pressed, or does nothing. Nothing opens |
| Left, right, left click | The third click is a single click on the file it pressed |
| Click, Select all, click | Opens the clicked file |
| Press, then Select all or Home, then release | Selects the pressed file |
| Press or click, another folder opens, release or click | The old file is not acted on, and nothing opens |
| Press, the grid is hidden, release | Nothing |
| Click, one real wheel notch, click | Nothing opens |
| Click, click on the scroll bar, click | The second click is a single click on its own file |
| Touch: tap, long press, tap over the new order | Selects the pressed file. No menu opens |
| Touch: double tap over the new order | Opens the file of the first tap |
| Touch: drag | Selects nothing |
| 12 random runs with ticks between events, 123 actions | 0 wrong, 0 lost. Double-clicks on folders were left out, because the probe watches a signal that only photos send |

Delete, move and copy take `deletionTargets()`, which is the selection shown, or the cursor's file if nothing is selected. Rename is described above.

## 2. The passive handler

- One click gives one `selectionChanged` and puts focus in the grid. Hover reaches the item and leaves it. The wheel scrolls (72 px for one notch). A click on the empty area under the rows leaves the selection alone.
- In one run the focus check failed. It ran straight after the cases that move the grid to its own window. It passed in the two other runs on this head. I take it as left over from those cases and did not trace it.
- The item under the press is destroyed: the release still counts once, with Ctrl and Shift, on the pressed file (reset and scrolled-order cases above, and mutation `m4`).

## 3. The merge

`git show --remerge-diff 7e4ecca` shows one conflict. PR 48's lookup by scene position is kept, and the pressed-file rule sits on top.

An earlier reviewer's probe applied without changes: tiles and details; plain, combined, own window, resized, with a header, right-to-left and rows inserted; 300 and 3 items; mouse, Menu key and Shift+F10.

```text
336 of 336 mouse menus opened on the right row, at the pointer
112 of 112 keyboard menus opened on the cursor's row
Totals: 30 passed, 0 failed, 0 skipped, 0 blacklisted, 159618ms
```

The matrix covers right-click while rows move, scrolled and not, in all four views.

## 4. Tests

**Mutations.** 16, each on my own copy: 10 caught, 6 survived. The first eight repeat the author's guards and were run against the test named for each. My own ran against all eight new test functions, except `own6`, which ran against the right-click test.

| Mutation in `ui/PhotoGrid.qml` | Result |
| --- | --- |
| `m1` the release acts on the row under the pointer | Caught |
| `m2` the double-click opens the row under the pointer | Caught |
| `m3` a release anywhere counts | Caught |
| `m4` the release of a destroyed item is dropped | Caught |
| `m5` a drag keeps the press | Caught |
| `m6` a file that has gone becomes the first row | Caught |
| `m7` another file chosen between two clicks is ignored | Caught |
| `m8` the right-click uses the row at the release | Caught |
| `own6` the right-click uses the handler's own position | Caught |
| `own8` the passive handler drops Ctrl and Shift | Caught |
| `own1` no "same file, new place" test in `stillOn` | Survived: the click would be lost, not misdirected |
| `own2` no check that the left button is still down | Survived |
| `own3` a new press keeps the old one | Survived |
| `own4` the end of a movement keeps the first click | Survived, see R6-N1 |
| `own5` a double-click with Ctrl or Shift opens | Survived |
| `own7` a handled release is not cleared, so it can run twice | Survived in these tests: Ctrl is only tested where the item was destroyed. I did not run the older suites on it |

**No fixed sleeps:** a search of `tests/perf_enum_ui_tests.cpp` for `qWait(` and `sleep` finds none.

**Time of `perf_enum_ui`, limit 800 s.** It doesn't need splitting now.

```text
hosted viewer (Windows), this head        122.66 sec   (89.55 at 5530197)
hosted linux-viewer, this head             85.14 sec   (44.88 at 5530197)
this PC, performance cores, build slot     220 s       101 passed, 0 failed, 2 skipped
author, beside other builds                393 s
```

The full gate runs alone, so the 393 s case doesn't apply to it. Even that case leaves half the limit. If the next round adds as many cases again, split it then.

**Suites on the unmodified head**

```text
perf_enum_ui   Totals: 101 passed, 0 failed, 2 skipped, 0 blacklisted, 220117ms
input_ui       Totals: 35 passed, 0 failed, 1 skipped, 0 blacklisted, 114105ms
hosted viewer        100% tests passed, 0 tests failed out of 67   (folder_grid 179.88 sec, command_handlers_ui 33.78 sec)
hosted linux-viewer  100% tests passed, 0 tests failed out of 66
```

The two local runs used my build with the probes compiled in, and named only the committed functions. `ci-ok` is green on this head.

## 5. Cost per tick

Not repeated: the gate lock was held by a full gate. The figures (about 0.6 ms at 50,000 and 95,000 rows) are the author's. The fix adds no work to a tick: its code runs on presses, releases and the start and end of a movement.

## Unverified

- Cost per tick, above.
- A double-click on a folder while rows move. It uses the same code as one on a photo (`doubleClickAt`, then `activate`).
- The menu's label against Delete while a kept selection is arriving, above.
- `folder_grid` and `command_handlers_ui` on this PC. Both passed in hosted CI on this head.
- A real mouse, touch screen, touchpad, display or GPU.
- The full Windows gate and `docker build`, which belong to the tester.

The probes are in `A1-REVIEW-R6-probes.patch`. They contain fixed waits and are not for committing as they are.
