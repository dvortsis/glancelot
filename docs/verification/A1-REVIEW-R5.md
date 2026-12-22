# A1 fifth review: PR 7 at 5530197

- **Verdict: CHANGES REQUIRED.** One blocking finding, with a small fix
- **Reviewed:** `5530197c2599a78593fb1d68b3a0a3476f58ffb5` (`claude/a1-perf-enum`): commits `8429e98`, `bf9ee3b`, `86ffe14`, the documents after them, and the code they depend on
- **Reviewer:** fresh context, wrote none of it. Windows 11, MSVC, Qt 6.8.3, offscreen, software backend
- **Round 4's findings are fixed.** The kept row stays in place

## The stop rule: can what remains make the user act on the wrong file?

| Remaining fault | Wrong file? | Result |
| --- | --- | --- |
| R5-B1: double-click, or press and release, while rows move | **Yes: opens or selects another file** | **Blocks** |
| R5-N1: letting go of the scroll bar after the listing has ended jumps | No. The pointer is on the scroll bar and nothing is selected | A1-DRIFT-FIX |
| R5-N2: the view jumps while the grid is dragged | No. Letting go selected nothing | A1-DRIFT-FIX |

The row-drift code itself causes no wrong-file action that I could find. R5-B1 comes from rows changing place under a still pointer, which A1 introduced by showing rows before the listing is complete.

## Blocking

### R5-B1. A click can act on a file the user did not choose

`ui/PhotoGrid.qml:905-906`. Both handlers use `cell.index`, which is whatever file is under the item when the handler runs.

**a) Double-click opens the wrong file.** One tick between the two clicks is enough, if its folder count is not a multiple of the columns. The line keeps its height, but the files move sideways. The second click lands on a neighbour and opens it. Probe `zDoubleClickAcross`, 6 columns, one tick of 64 rows:

```text
folders in the tick  first click  opened (at the top)   first click  opened (scrolled)
1                    f02945       f02944                f02393       f02392
2                    f02945       f02943                f02393       f02391
3                    f02945       f02942                f02393       f02390
5                    f02945       f02946                f02393       f02394
6 (fills the line)   f02945       f02945                f02393       f02393
10                   f02945       f02947                f02393       f02395
definitive order     f02945       f02938                f01841       f01834
```

**b) Press and release selects the wrong file.** The definitive order keeps the item and puts another file in it. At the top of the view, pressing `f02945.txt` and releasing after the order landed selected `f00010.txt`. Ordinary ticks are safe here: the pressed file was selected in all 12 cases.

**Why it blocks.** It meets the lead's rule: the user can open or select the wrong file. On `main` a folder's first listing appears in one step, so neither case arises from it. The risk grows with the length of the listing, so slow shares are the worst case. I did not measure how often it happens in real use.

**Fix.** Remember the file's path at the press and at the first click, and act on that path. `A1-REVIEW-R5-trial-fix.patch` does this in 7 added lines. With it, all 16 press and 16 double-click cases passed. That run also contained a trial fix for the right-click fault described below; the patch on its own was not run.

**Change one thing before using the patch.** `Math.max(0, fileGrid.rowOf(...))` falls back to the first row if the clicked file has gone, which would open another wrong file. When the row is negative, do nothing. Also commit tests for both cases; `zPressHeldAcross` and `zDoubleClickAcross` can serve.

## Not blocking, for A1-DRIFT-FIX

- **R5-N1. Scroll bar held as the listing ends** (`:363`, `:699-704`). Reproduced; the author's reading was right. `arrivalAnchor` is cleared when the listing ends, so the release handler has nothing to return to. The view stays within 1.3 lines until the button is released, then jumps:

  ```text
  pressed at row 60:  467 lines    row 600: 116 lines    row 900: 80 lines the other way
  ```

  The result is the same with 0, 1, 5 or 20 separate ticks under the press. It needs one listing to end during one press.
- **R5-N2. Dragging the grid during a listing.** With ticks of 10 folders, a 180 px drag moved the row +231 px, against -150 px with no ticks: about two lines, in the opposite direction. Mouse and touch gave identical figures. If the listing ends during a drag, the next movement of the pointer throws the view about 224 lines. After the drag the row is kept to within 0.5 px.
- **R5-N3. Test gaps.** Ten of my 15 mutations survived; see below. The most useful tests to add are a drag, and clicking an item and then checking that later ticks still keep the row (`m12`).

## A separate fault on `main`, not caused by this PR

A right-click in a scrolled grid acted on the wrong file every time, with no listing running. Scrolled by one line, right-clicking `dir00115` selected `dir00175` and made it the target of "Move to the Recycle Bin". `main`'s own `PhotoGrid.qml` and `Main.qml` gave the same result as this head. The handler adds `contentY` to a position that already includes it. The lead has this fix in PR 48. This branch needs `main` merged after that lands.

## What was checked

**Drift.** 48 combinations: 1, 3, 4, 6 and 10 columns; 1, 7, 10, 23 and varying folders a tick; cursor showing or not; name, size and modified order; a text filter; window resized during the listing. Each had 29 ticks.

- Worst movement of the kept row on any tick: **0.5 px**.
- With no cursor showing, the definitive order moved it by 0.5 px at most.
- With a cursor showing, the definitive order brings the cursor into view, but not at the same height, as the handoff says. In one combination the resize had already pushed the cursor out of view, so it was not brought back. That is expected.

**Other input**

| Check | Result |
| --- | --- |
| 24 arrow and Page keys, one tick before each | Every arrow key moved from the right file; the cursor always ended in view and survived the definitive order |
| Context menu open through 15 ticks and the end | Selection, cursor and menu target stay on the same file (checked with the right-click fix in place) |
| Lists of 3, 9, 20 and 40 rows | Never scrolled outside the rows; selection and cursor kept |
| Listing ends during a flick | The view stays put and the flick ends, as the handoff says |
| Wheel, Page Down, flick, thumb drag, tile size | The committed tests, which pass |

A click handled after a tick but before the frame that draws it can also hit the newly arrived row. That is a row moving just before the press, within one frame, and the lead has accepted that kind of movement.

**The merge.** `git show --remerge-diff 2df3733` is empty.

**Suites,** on the unmodified head, on the performance cores:

```text
1/6 Test  #7: viewer_acceptance ................   Passed   10.45 sec
2/6 Test #16: directory_model ..................   Passed   28.52 sec
3/6 Test #26: fs_watch_ui ......................   Passed    4.72 sec
4/6 Test #51: command_handlers_ui ..............   Passed   60.98 sec
5/6 Test #52: perf_enum ........................   Passed   50.10 sec
6/6 Test #53: perf_enum_ui .....................   Passed  110.64 sec
100% tests passed out of 6
Total Test time (real) = 265.80 sec
```

`directory_model` took 28.5 s of its 120 s limit. That fits the efficiency-core explanation for the author's timeout, but does not prove it. `perf_enum` and `directory_model` ran in a build slot, not under the gate lock.

**Hosted CI on this head:** `ci-ok`, `guard`, both `core` jobs, `viewer` and `linux-viewer` all succeeded.

**Mutations.** 15 that the handoff does not list, each run against 17 of the committed `perf_enum_ui` test functions. 5 caught, 10 survived.

| Mutation in `ui/PhotoGrid.qml` | Result |
| --- | --- |
| `m03` no `forceLayout` in `returnToAnchor` | Caught |
| `m04` a tick's second insert chooses again | Caught |
| `m05` the cursor is never the kept row | Caught |
| `m14` row 0 is kept instead of the top line | Caught |
| `m15` the press's `contentY` is not noted | Caught |
| `m01` a drag is not exempt | Survived: no committed test drags the grid |
| `m02` no `forceLayout` in `holdArrivalAnchor` | Survived |
| `m06` waiting placement is not exempt | Survived |
| `m07` the row is kept after the listing ends | Survived |
| `m08` the row is kept over a reset | Survived |
| `m09` `arriving` is read late in `restoreAfterReset` | Survived |
| `m10` 50 px of slack on release instead of 2 | Survived |
| `m11` the release ignores `contentY` | Survived |
| `m12` a press is never cleared | Survived |
| `m13` the cursor's row is read from the model | Survived |

I did not work out which survivors are equivalent code and which are real gaps, apart from `m01`.

## Unverified

- **The cost per tick at 5,000, 50,000 and 95,000 rows.** I did not run it: it needs the gate lock with nothing queued, and gates were queued. The handoff's figures (about 0.6 to 1.3 ms median, 5 to 15 ms worst) are the author's alone.
- How often R5-B1 happens on a real folder or a slow share.
- A real mouse, touch screen, touchpad, display or GPU. All input here was synthetic.
- The trial fix on its own, and any suite with it applied.
- The full suite on Windows and `docker build`, which belong to the gate.

The probes are in `A1-REVIEW-R5-scratch-tests.patch`; their names start with `z`. They include fixed waits and are not for committing as they are. Both patches apply to `5530197`.
