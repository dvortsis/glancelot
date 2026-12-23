# B1-FOLLOWUP review, round 2: CHANGES REQUIRED

For the lead and the implementer. Fresh reviewer (Claude Opus); implemented none of this and wasn't the round 1 reviewer.

- **PR:** [#59](https://github.com/dvortsis/glancelot/pull/59)
- **Fix diff:** `1da99763e26f9ea638f88c2cffa1f24bf2eb16c6..2d197625d820b46c4e1e687ff20666df39880cbb`
- **PR head reviewed:** `bc387c50b1ddd0342f9f83772ff00ef1ac5728f3` (adds only the handoff and evidence; checked)

One thing must change. In the Both view, after a tab switch or while the slideshow runs, a command still takes a different photo from the open one. Cut does it without asking. Round 1's other two findings are closed.

| Round 1 finding | Now |
| --- | --- |
| 1. Wrong target in the Both view | The reported cases are fixed. **A new case is open**, below |
| 2. Two closing protections without a test | Closed. I broke the second-close check and four tests failed. The Recycle Bin test now counts the files asked for; the author's evidence shows it failing, and I didn't repeat that run |
| 3. Destructive row at large text | Closed |

## Must fix

### 1. Both view: after a tab switch or a slideshow step, commands take the grid's photo, not the open one

`ui/Main.qml:72` and `:77`. While `previewFollowsCursor` is true, `previewItem` is the item under the grid's cursor. The flag stays true when the viewer opens another photo by itself. A tab switch opens the tab's photo directly, and `slideshowStep()` calls `viewer.next()` directly. Neither clears the flag.

Steps:

1. In the Both view, choose `p2.png` in the grid. Open a new tab and choose `p4.png` in the grid.
2. Focus the preview and run "Previous tab". The viewer opens `p2.png`: the grid marks it "Viewing".
3. Press Ctrl+X. **`p4.png` is cut.** Ctrl+Delete asks about `p4.png`.

The slideshow does the same: with the grid's cursor on `p1.png` and the slideshow on `p2.png`, Ctrl+X cuts `p1.png`.

Output of my probe (temporary test, not committed), with real key presses, 1.5 seconds after the switch and 0.5 seconds after the slideshow step:

```text
                              state    viewer.filePath  grid cursor  Ctrl+X cuts
head bc387c5   tab switch     loading  p2.png (ready)   p4.png       p4.png
head bc387c5   slideshow      loading  p2.png (ready)   p1.png       p1.png
round 1 UI     tab switch     loading  p2.png (ready)   p4.png       p2.png
round 1 UI     slideshow      loading  p2.png (ready)   p1.png       p2.png
```

- **The target is new in this fix.** Round 1's code took the open photo here.
- **The display is older.** The preview keeps a dimmed picture under "Loading p4.png…", and that never ends. The canvas draws `viewer.image`, so by reading the picture is `p2.png` (the test renderer doesn't draw photos). The caption does name the file that is taken, but the picture and the "Viewing" mark name another. Correcting the state fixes both.
- **A tab in another folder** should do the same, by reading: the grid puts its cursor on the first item while the tab opens its own photo. Not run (see Unverified).

**Fix:** stop following the cursor when the viewer opens a photo that the preview's own timer didn't ask for. That covers tabs, the slideshow and any later route, better than clearing the flag at each caller. Add tests: a tab switch in the same folder, a tab switch to another folder, and a slideshow step. Each should check that the preview state is empty and that the target is the open photo.

## Notes, not blocking

- **Changes that no test catches.** The product code is right in each case:
  - `focusWithin(metadataPanel)` removed from `onInputFocusItemChanged`.
  - `treePanel.visible` removed from `actionTarget()`.
  - `combinedMode` removed from `previewSubject`.
  - `lastFocus` in `currentSelectedFolder()` ignored. The dialog gives the tree its focus back before the command runs, so this argument may not be needed at all.
- **Handoff, filmstrip in the Both view.** The handoff says its target was read, not tested. It can't happen: the filmstrip is never shown in the Both view (`shown.filmstrip` needs `!gridOn`; my probe confirms it). The gap doesn't matter, but the sentence should be corrected.
- **`fail-before.txt`** describes `menu-width-fixed` against a line that `2d19762` removed. The same change on the head would be `return widest` to `return 368`.

## What held up

| Case | Target of cut |
| --- | --- |
| Everything selected, then a filter that leaves `p3.png`; grid focused | `p3.png` only |
| The same, preview focused ("Nothing selected") | nothing |
| `p1.png` selected, then a filter that hides it; either pane | nothing |
| Wheel over the preview while the grid has the keys | the grid's selected photo |
| The same, then preview focused | the photo stepped to |
| Tree used, then the divider focused | nothing |
| Photo view, then a folder without photos | nothing |

- The author's table covers grid, details, Both, detached panes, a folder, an unsupported file, a failed photo, a photo not opened yet, and an item removed meanwhile. It passes here.
- **Text fields and menus** (by reading): a text field keeps its own Ctrl+X and Delete, and a menu doesn't change which pane counts as focused.
- There is no compare view with its own selection.

**Closing during a copy, move or Recycle Bin batch:** the question stays through a second close, closing while it stops is refused, the waiting files aren't touched, and a stopped transfer leaves no partial file and an intact original.

**Destructive row**, with a 60-character file name and a 40-character folder name, at 150% and 200%, in windows of 1180 x 780 and 540 x 360 (the smallest allowed), in English and `en_XA`: verb and destination are whole in all 16 cases, on one or two lines, inside the window. The tightest:

```text
en     200% 540x360 canvas | Move “aaaaa…d.png” to the Recycle Bin   | 2 lines, text 275 of 314 wide, 68 high, row 76 | not cut off
en_XA  200% 540x360 canvas | the same row in the pseudo-language     | 2 lines, text 284 of 314 wide, 68 high, row 76 | not cut off
```

**No fixed sleeps** without `// sleep-ok:`. **Scope:** the files outside the grant are the three that the handoff names and justifies. `pr_guard.py` reports 0 errors.

## Mutations

Each changes one thing in `ui/`, runs the matching tests, and is put back.

| Change | Result |
| --- | --- |
| A second close goes through while the question is open (round 1) | caught, 4 failures |
| The open photo taken when the preview shows nothing (round 1's fallback) | caught, 4 failures |
| Closing allowed as soon as stopping starts (new) | caught, 2 failures |
| Metadata panel no longer ends the tree's claim (new) | **survives** |
| Hidden tree still counts as the focused pane (new) | **survives** |
| Preview follows the grid's cursor outside the Both view (new) | **survives** |
| Last focus in the tree ignored, in the function and in the call (new, two runs) | **survives** |

## Merging with PR 55

Checked with `git merge-tree` against `7311f1b208a4ea03d728a29af3c2f7ea71693afd`:

- One conflict, in `ui/Main.qml`, as the handoff describes. `ui/DeleteFlow.qml` merges by itself, because the notice kind now defaults to "info".
- The described resolution keeps both behaviours, by reading: PR 55's block is added whole, and `previewSubject` and `previewItem` follow it. A failed photo in Photo view gets the state "failed", which still gives the open file as the target.
- I didn't build or run the merged tree. The fix for item 1 touches the same lines, so check the merge again after it.

## Test runs

Windows 11, MSVC 2022, Qt 6.8.3, offscreen, software renderer, performance cores, in a build slot, at the PR head:

```text
b1_followup_targets_ui_tests  38 passed, 0 failed, 0 skipped, 111780ms
b1_followup_ui_tests          28 passed, 0 failed, 0 skipped, 64896ms
```

Hosted CI on the head was still running when this was written: `guard`, `linux-viewer` and both `core` jobs were green; `viewer` and `fuzz-smoke` hadn't finished.

## Unverified

- Three runs that waited behind full gates and were dropped: the tab in another folder, and repeats of `trash-not-stopped` and `menu-width-fixed`. The finding doesn't depend on them.
- A real window manager, a real minimized window, a real drive that stops answering, the real Recycle Bin.
- Linux: read only.
- The other UI suites weren't run here.
- The menu in a detached tree window.
