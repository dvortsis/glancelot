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
| `originY` not 0 | Content coordinates include the origin. The grid has no header or sections; `originY` can move after an insertion |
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

1. `tests/input_ui_tests.cpp:1127`: after the switch to details, `keepAnchor` runs once more through `Qt.callLater` (`ui/PhotoGrid.qml:74`). If the cell height changes at once, the wait does not spin the event loop, and that late call could scroll between the lookup and the click. The PR's three passes speak against it. Not reproduced.
2. No committed test covers a detached window, the combined view or a non-zero `originY`.
3. The plain `QTRY_*` waits use the 5 s default, like the rest of the file.

## Unverified

- **No test was run by the reviewer before this verdict.** The build finished, but another session's full gate held the machine. The results with the fix (3 passes, suite 35 passed, 1 skipped) and without it are the lead's, from the PR text.
- The detached, combined, `originY`, resize and scaled cases above are reasoning, not runs. Probes for them are written.
- A physical mouse.
- Hosted CI on this head: `guard` and `core (windows-2022)` passed; `core (ubuntu-24.04)`, `viewer` and `linux-viewer` pending when last read.
