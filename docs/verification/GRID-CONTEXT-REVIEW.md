# GRID-CONTEXT review (PR 48)

**Verdict: APPROVED, from the code.** No blocking findings. The reviewer's own test runs were still waiting for the machine when the lead asked for the verdict; a supplement follows.

- Reviewed: `git diff origin/main...696083b2f36888004f0dbca1451a8f505e371d69`, base `abf09e97fcd4c36e165b79c866474310cc86c216`, December 22, 2026.
- Reviewer: a fresh session that wrote none of it.

## Cause

As stated. Qt parents what is declared inside a Flickable to its `contentItem` (Qt's Flickable page says so for items; it does not mention handlers). The old code added `contentX` and `contentY` to a position that already held them. The PR's results without the fix (row 27 instead of 21, and no row further down) fit an offset counted twice.

## Mapping, by reading `ui/PhotoGrid.qml:717-722`

`indexAt` takes content coordinates, and `contentItem.mapFromItem(null, scene)` gives exactly those. No step uses `contentY`, `originY` or the pane's place.

| Case | Reasoning |
| --- | --- |
| Tiles, details, after a resize | Same call; `indexAt` uses the current cell size |
| Combined view | The pane's place is part of the scene mapping |
| Detached window | `scenePosition` and `mapFromItem(null, ...)` both use the scene of the window that holds the grid |
| `originY` not 0 | Content coordinates include the origin. The grid has no header or sections, but `originY` is often not 0: see the supplement |
| Display scaling | All values are device-independent pixels |
| Gap between items | `indexAt` counts the gap as part of the cell to its left and above, as before |
| Empty area | -1. `gridMenuNamesItsTargetAndOpensFromTheKeyboard` covers it, unscrolled |
| Menu's place | The scene point mapped to the panel, the item `gridMenu.popup` uses. The menu's margins may shift it to stay in the window |
| Menu key, Shift+F10 | `contextAtCursor` is unchanged and does not use the handler. It subtracts `contentY - originY`, which is right, and clamps to the view |

## The same mistake elsewhere in `ui/`

None found. Every use of a pointer position, `contentX`, `contentY`, `indexAt` and `itemAt` was read.

- Handlers declared directly in a Flickable or view: the wheel handlers of the grid, the filmstrip and the tab strip. They use the wheel delta only.
- `ui/FolderTree.qml` (tree rows and favorites): the handlers sit on the row and map from the row.
- Path field, canvas, navigator, split handle, pane arrangement: not inside a scrolled item, or mapped with `mapToItem`.
- The drop area uses no position.

## Test

It checks the row, the selection, the name in the delete row and the menu's place, at three offsets in two layouts. It has no fixed sleep, and its explicit deadlines are 10 s and 15 s. `pr_guard.py` reports 0 errors.

## Non-blocking

1. `tests/input_ui_tests.cpp:1128`: after the switch to details, `keepAnchor` runs once more through `Qt.callLater` (`ui/PhotoGrid.qml:74`). If the cell height changes at once, the wait does not spin the event loop, and that late call could scroll between the lookup and the click. The PR's three passes speak against it. Not reproduced.
2. No committed test covers a detached window, the combined view or a non-zero `originY`.
3. The plain `QTRY_*` waits use the 5 s default, like the rest of the file.

## Unverified

- **No test was run by the reviewer before this verdict.** The build finished, but another session's full gate held the machine. The results with the fix (3 passes, suite 35 passed, 1 skipped) and without it are the lead's, from the PR text.
- The detached, combined, `originY`, resize and scaled cases above are reasoning, not runs. Probes for them are written.
- A physical mouse.
- Hosted CI on this head: `guard` and `core (windows-2022)` passed; `core (ubuntu-24.04)`, `viewer` and `linux-viewer` pending when last read.

## Supplement: the reviewer's own runs

Run after the verdict, on December 22, 2026: Windows, offscreen, performance cores, inside a build slot. **The verdict stands, and no case hit a wrong target.** This section replaces the first two points under "Unverified". Two details above were corrected: the line in note 1 and the remark on `originY`.

| Run | Head | Result |
| --- | --- | --- |
| The PR's test, both rows, 5 times | `696083b` | 5 of 5 passed |
| Its "details" row, 20 times | `24d698e` (batch 3) | 20 of 20 passed. The late `keepAnchor` of note 1 never showed |
| Probes at scale 1 | `24d698e` | 28 of 28 cases: 336 right clicks and 112 keyboard openings, 0 wrong |
| Probes at scale 1.5 | `24d698e` | The same counts, 0 wrong |
| The PR's test with the old handler put back | `24d698e` | Both rows fail, with the values in the PR text |

```text
FAIL!  : ...WhenScrolled(tiles) Compared values are not the same
   Actual   (menu->property("row").toInt()): 27
   Expected (index)                        : 21
FAIL!  : ...WhenScrolled(details) Compared values are not the same
   Actual   (menu->property("row").toInt()): -1
   Expected (index)                        : 8
```

**The probes (not committed).** Tiles and details; 4 and 301 items; plain, combined view, detached window, after a window resize, with a 137-pixel header added, mirrored for right-to-left, and after 40 folders were inserted above. Each case clicked four spots at three scroll offsets: the middle, a gap between items, the bottom corner and the top left. The expected row came from the cells' own positions. 105 clicks at scale 1 and 100 at scale 1.5 hit the empty area and gave -1. Each check also required the menu to touch the pointer. The Menu key and Shift+F10 were pressed with the view at the top and at the end, and always gave the cursor item.

**`originY`.** It was not 0 in ordinary use too, without a header or an insertion: -4643 in a detached window, -3933 after a resize, 7711.5 in the combined details view. So these cases were tested for real.

Still unverified: a physical mouse, and two displays with different scaling. Hosted CI on `696083b` has since passed in full.
