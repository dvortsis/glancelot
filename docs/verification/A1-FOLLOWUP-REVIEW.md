# A1-FOLLOWUP review: PR 71, the pressed file, older clicks and the time of perf_enum_ui

- **Verdict: APPROVED.** No blocking finding. Two follow-ups matter most. N1 is an older fault outside this diff: the grid's menu can lead to a delete question about another photo. N2 is a small loss against `main`, with a one-character fix.
- **Reviewed head:** `e6ae5aff632460e24a1c2eed82e02c0a8d3a0d29` (code tip `0f568a05076a07c24fea005d1beec5de02961fef`)
- **Reviewed diff:** `git diff 8f3525b26ebbc1a2e4bd8434e553ef1f03e9d877 e6ae5aff632460e24a1c2eed82e02c0a8d3a0d29`
- **Reviewer:** fresh context, wrote none of it. Windows 11, MSVC, Qt 6.8.3, offscreen, software backend, synthetic input, generated files.

"Base" below is the same probe program with `ui/PhotoGrid.qml` of `8f3525b`. Qt's QML disk cache was off in every run.

## The open points of round 8

| Point | Result |
| --- | --- |
| R8-N1, an older click opens on a double-click in the menu | Closed for presses in the grid's own window, also when the grid is detached and after it is docked again. Not for a press in another window, see N3. |
| R8-N2, right-click in the frame after a tick | Closed. |
| R8-N3, two parts without a test | Closed. Both mutations are caught. |
| R8-N4, time | Closed. 182 s here beside other builds. |
| R8-N5, comment | Closed. |

**R8-N2 in detail.** I pressed in the frame in which the model is new and the view is not: after a tick, the definitive order, a filter and a sort, with either button, tiles and details, at the top and scrolled. On this head all 32 cases act on the file that the item under the pointer holds. On the base 6 fail, all of them right-clicks (the raw totals at the end say 8, because my table held the sort twice):

```text
                               item under pointer   base selects   this head selects
tick, tiles, top               f02945               f02941         f02945
filter, tiles, row 600         f02393               f02394         f02393
sort, tiles, row 600           f00518               f02517         f00518
```

**Right-clicks while folders arrive.** 51 right-clicks on files, in tiles and details, with rows arriving before the release and again while the menu was open, some with two other files ticked: 0 wrong targets, both in the menu and in what the delete command would take.

**Then the choice in the menu.** With the menu open I filtered, sorted, let the definitive order come, and listed the folder again without the file, for a right-click and for the menu key. I chose "Move … to the Recycle Bin" and read the paths handed to the confirmation, then pressed Escape. Where the file was still listed, it was that file, 6 of 6. Where it had gone, no dialog opened, 4 of 4. That is the grid alone. In the combined view a dialog opens for another photo, on the base too: N1.

## Does a double-click still open?

Yes, in every ordinary case, in tiles and details:

- 60, 200 and 395 ms between the presses (the limit is 400), with 0, 2 or 4 px of movement
- right after a wheel notch, with a notch between the clicks, after a drag, after the scroll bar
- after the window became active, after a middle, right or back click, after a dialog, after a menu closed by Escape or by the click itself
- after a press whose release never came, with a tooltip open, with the pointer moving between the clicks, twice in a row
- a double-tap, also with 3 px of movement; a tap and then a mouse double-click; a pen, whether Windows or Qt makes its mouse events
- in the detached grid window, detached twice, and docked again

A press counts once for a mouse, a finger and a pen.

## Mutations

15 of my own. All 23 cases of the short list pass without a mutation.

| Mutation | Result |
| --- | --- |
| `m01` right press looked up by row | Caught |
| `m02` `fileAt` looked up by row | Caught |
| `m03` right-click takes the file at the release | Caught, 7 rows |
| `m04` click takes the file at the release | Caught, 30 rows |
| `m05` double-click opens the second press's file | Caught, 21 rows |
| `m06` press count not checked | Caught, 3 rows |
| `m07` only left presses count | Survived: Qt itself starts no double-click across a right press |
| `m08` counter under everything | Caught, 9 rows |
| `m09` one press in between is allowed | Caught, 2 rows |
| `m10` counter over the grid only | Caught, 1 row |
| `m11` releases count too | Caught, 8 rows |
| `m12` a press in the gap counts for the item beside it | Caught |
| `m13` right-click on a file that has gone opens the menu | Caught |
| `m14` counter active while the grid is hidden | Survived: hiding the grid forgets the click anyway |
| `m16` click kept in another folder | Caught |

## The shared window

**No case leans on the one before.** I ran `m03`, `m04` and `m05` over the 89 rows of `aPressDecides`, `movingRowsDoNotChangeTheFile` and `aRightClickActsOnTheFileThatWasPressed` twice: with the shared window, and with a new window for every row.

```text
        fail, shared window   fail, own window   different rows
m03     7                     7                  0
m04     30                    30                 0
m05     21                    20                 1
```

The one row is "details, flick 1, between, double". It needs the flick to have passed a line's edge, so timing decides. Alone in a fresh process it failed 4 of 4 times, as it should.

**Merged rows.** I compared the function names with a tool and counted the rows by reading: 27 went and 29 came, which gives 194 from 192. The table in the handoff is right. The rows of `aPressDecides` that took over the removed ones fail under `m03`, `m04` and `m05`: "tiles, rows 0, during, click / ctrl / shift / right / double" and "between, double".

## Not blocking

### N1. The menu names one photo and the delete dialog asks about another (older, outside this diff)

`ui/DeleteFlow.qml:150`. In the combined view, right-click photo X. While the menu is open, X leaves the folder's listing. "Move “X” to the Recycle Bin" is still there. Choosing it finds no selected file, falls back to the photo in the preview, and opens the confirmation for that one:

```text
                  menu says              dialog asks about
this head, base   Move "f02912.txt" …    p1.png
```

Nothing is deleted without the confirmation, which is about `p1.png`. The base does the same and this packet wasn't granted that file, so it doesn't block here. It concerns deleting, so it should get a task before 1.0. The delete entry could use the menu's own `targets`; I haven't tried that.

### N2. A resting finger or a held button stops the double-click

`ui/PhotoGrid.qml:346` and `:1309`. A `PointHandler` follows one point. While a finger rests in the window, or another button is held, further presses aren't counted, so the two presses of a double-click have the same number and the click is refused.

```text
                                                      base              this head
finger resting at the window's left edge, mouse       opens             selects only
finger resting at the window's left edge, pen         opens             selects only
right button held, left double-click                  opens             selects only
finger resting in the bottom left corner, double-tap  opens             doesn't open
finger resting at the left edge, tap or double-tap    nothing happens   nothing happens
finger resting on the grid: mouse, pen, double-tap    nothing happens   nothing happens
```

This is a loss against `main`. I don't block on it, because it isn't a normal double-click: it takes a second contact or button at the same time, and `main` already ignores the click in many of these positions. No wrong file is used, and the next double-click works once the finger is lifted. The lead may weigh that differently.

**Tried, works:** `first.press < pressCount - 1` instead of `!==`. It refuses only when a press in between was counted. All four cases open again, and the five committed tables on clicks and double-clicks pass.

### N3. A press in another window isn't counted

Click photo A, then press in a detached pane that lies over the grid, and press again at the same place in the grid. Qt calls that a double-click, and A opens. The base does the same. It needs the other window to go away between the two presses, as with "Re-dock" on a detached pane. The handoff and the comment say "in the window", which is right, but the general rule ends there. Forgetting the click when the window loses focus could cover it; I haven't tried that.

### N4. Until the next frame, some items already hold their next file

`ui/PhotoGrid.qml:312` says that the item "is drawn there". At the definitive order, and at a tick in scrolled tiles, the items take their new files at once and are drawn a frame later. A press in between gets the new file, the one that a press a frame later would get. The menu names it, and it stays the target. Left clicks on the base do the same. Only the comment is a little too strong.

### N5. Older behaviour, the same on the base and outside this diff

- With two files ticked, right-click the first and choose "Open": the file ticked last opens (`grid-open` uses the cursor).
- A right-click in the gap between tiles takes the tile beside it. A left click there takes none.
- After a right press whose release never came, the next right-click opens no menu.

### N6. Small test gaps

- `m02` is caught only through the right-click. No test lets a left button go in the frame after a tick.
- The removed rows checked that the pressed place held another file afterwards. The `aPressDecides` rows don't, and the handoff doesn't say so. The mutations show that they do move the rows today.

## Scope, sleeps, handoff

- The diff touches `ui/PhotoGrid.qml`, `tests/perf_enum_ui_tests.cpp`, `cmake/PerfEnumTests.cmake` and the handoff, all granted. No fixed sleep is added; the one `qWait` was there and is marked `sleep-ok`.
- The claims in the handoff that I checked are right: the time, the merged rows, the reasons for the survivors and the changed expectation of "the file has gone". I didn't rerun its 50 older mutations or the reversed run.
- `git merge-tree` with `main` (`bb02e8e`) has no conflict.

```text
perf_enum_ui, unmodified head     Totals: 194 passed, 0 failed, 2 skipped, 0 blacklisted, 182223ms
probes, frame / menu / arrivals   this head  Totals: 59 passed, 0 failed    base  Totals: 51 passed, 8 failed
```

## Unverified

- A real mouse, touch screen, pen, display or GPU, and Windows' own palm rejection.
- Hosted CI on this head: the run was still queued.
- `input_ui` and `command_handlers_ui`: the author's runs only.
- The full Windows gate, which belongs to the tester.
