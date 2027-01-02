# A1-FOLLOWUP handoff: the pressed file, older clicks and the time of perf_enum_ui

- **Branch:** `claude/a1-followup`, PR 71 (draft, against `main`)
- **Exact base:** `8f3525b26ebbc1a2e4bd8434e553ef1f03e9d877` (`lead/integrate-6`, on `main` since as `55f646d`)
- **Code tip:** `0f568a05076a07c24fea005d1beec5de02961fef`; the commit after it adds only this document
- **Findings:** R8-N1 to R8-N5 in `docs/verification/A1-REVIEW-R8.md` (branch `claude/review-a1-r8`)

## What changed

- **R8-N2.** The right press takes its file from the item under the pointer, as the left press does. `fileAt`, which the release uses to see whether the pointer is still on the pressed file, reads the item too: it had the same gap.
- **R8-N1.** The general rule. An invisible item over the whole window counts every press and takes none. A double-click opens a file only if the first press it notes was the one just before the second. A menu entry, the press that closes a menu, and the scroll bar all count as a press elsewhere. It is all in `ui/PhotoGrid.qml`.
- **R8-N3.** `aPressBeforeTheNextFrameIsForTheFileOnScreen` presses at the end of a tick's `countChanged`, before the view has laid out the new rows, with either button. It checks that it is in that frame. `aReleaseOnThePressedFileInItsNewPlaceSelectsIt` moves the pointer along with a file that a tick moved.
- **R8-N4.** `perf_enum_ui` takes 180 s and 194 s in two runs beside other builds, 518 s before. Its limit is 600 s, 1200 s before.
- **R8-N5.** The comment about left clicks.

## How the rows share a window

`TableWindow` keeps the window for the rows of one test function and closes it at the next function or after a failed row. Each row leaves the grid, then opens a new folder with a photo of its own.

Before a row runs, `isLikeNew` compares every plain property of the grid, its view, its model, the viewer and the window with what the table's first row started from. It also checks that object properties such as the kept row or the last click are unset. A difference fails the row and is named. It found three leftovers while I built this: a text filter's "persistent" setting, the metadata panel and, in the reverse run, the open filter field. The reset now undoes them. Left out of the comparison are counters that only go up, the viewer's cache and file reads, and one flag that is up for a moment (`leftOut`).

Every test function starts a window of its own. Tests that don't use `ArrivalFixture` are unchanged.

## Merged rows

Nothing else was dropped.

| Removed | Covered by |
| --- | --- |
| `aClickSelectsTheFileThatWasPressed`, `aDoubleClickOpensTheFileOfItsFirstClick`: 22 of 24 rows | `movingRowsDoNotChangeTheFile`, the same rows in one table |
| Their "definitive order, row 0" | `aPressDecides`: "tiles, rows 0, during, click" and "tiles, rows 0, between, double" |
| `modifiersApplyToTheFileThatWasPressed`, Ctrl and Shift | `aPressDecides`: "tiles, rows 0, during, ctrl" and "shift" |
| `aRightClickActsOnTheFileThatWasPressed`, "definitive order" | `aPressDecides`: "tiles, rows 0, during, right" |

`aPressDecides` took over what the removed rows checked besides: the pointer moves by a pixel before the release, the cursor is on the file, and the menu is open.

## Two tests that were weaker than they looked

- `aRightClickActsOnTheFileThatWasPressed`, "the file has gone", expected an empty menu target. That was only true of a window whose menu had never opened. It now expects the target to be unchanged and the menu closed.
- `anItemUnderTheClickAreaIsHovered` depended on where the test before it left the pointer, because Qt drops a move to the same place. It now moves there from somewhere else.

## Test output

Windows 11, MSVC, Qt 6.8.3, offscreen, software backend, performance cores.

```text
perf_enum_ui         Totals: 194 passed, 0 failed, 2 skipped, 0 blacklisted, 180182ms
  tables reversed    Totals: 159 passed, 0 failed, 0 skipped, 0 blacklisted, 109011ms
command_handlers_ui  Totals: 35 passed, 0 failed, 0 skipped, 0 blacklisted, 70840ms
input_ui             Totals: 35 passed, 0 failed, 1 skipped, 0 blacklisted, 75589ms   (gate lock)
```

The two skips in `perf_enum_ui` are the opt-in measurements. The reversed run passed every row of every table by name, last row first. The programs were run directly, not through `ctest`, with Qt's QML disk cache off.

## Fail-before evidence

One change to the QML at a time, against the tests that should catch it. All of these tests pass without a change.

```text
the pressed path looked up by row (m2)     FAIL aPressBeforeTheNextFrameIsForTheFileOnScreen(left)
the right press looked up by row (R8-N2)   FAIL aPressBeforeTheNextFrameIsForTheFileOnScreen(right)
only the item's old place counts (m4)      FAIL aReleaseOnThePressedFileInItsNewPlaceSelectsIt()
an older click is kept (R8-N1)             FAIL aPressElsewhereForgetsTheClick(right-click menu, menu key, scroll bar)
presses counted under the popups           FAIL aPressElsewhereForgetsTheClick(menu key)
```

The row "beside the menu, which closes it" passes with and without the change. It guards that such a press still counts as a first click.

The 50 mutations of A1's earlier rounds ran again, because their tables were merged or share a window now. 46 are caught. These 4 survive:

- `r3b1-reset-layout-not-forced` survived before this packet too.
- `r7-gap-press-ignored`, `r7-kept-over-a-dialog` and `r7-cancel-ignored` were caught before. Each keeps an old click after a press between items, on a dialog, or that the system took back. The press count now refuses that click by itself, so the lines they remove are a second guard. I left them in, to keep the change to the click handlers small while B1-FOLLOWUP edits them.

The check for leftovers fails too when it should: before the reset undid them, it named `fileGrid.filterPersistent`, `viewer.metadataVisible` and `photoGrid.filterExpanded`.

## Grant check

`git diff --name-only 8f3525b..HEAD`:

```text
cmake/PerfEnumTests.cmake
docs/handoff/A1-FOLLOWUP-HANDOFF.md
tests/perf_enum_ui_tests.cpp
ui/PhotoGrid.qml
```

All granted. `tests/perf_enum_test_support.hpp` was granted and not needed.

## Decisions taken

- **Presses are counted over everything, not under it.** A handler on the window's root item was my first try. Qt stops at whatever accepts the press, so it never heard of a press on a menu or the scroll bar. Clearing the click when the grid's menu opens, as the review tried, covers only that menu.
- **The press that closes a menu can be the first of a double-click.** It goes on to the file beside the menu and selects it, so a second one there opens that file.
- **One window per table, not one for the whole program.** It would save about another 100 s, but every test would then depend on the reset, and the target is met without it.
- **600 s** is about three times the measured time.

## Open questions for the lead

None.

## Not verified

- A real mouse, touch screen or display. All input was synthetic.
- How often R8-N2 happens on a real display.
- The full Windows gate, which belongs to the tester.

## UI skills

The change is not visible: no control, text or layout changed, and no UI string. `application-interface-design` and `motion-ui` were read for the same code in A1's rounds.
