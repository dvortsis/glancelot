# B1-FOLLOWUP review, round 3: CHANGES REQUIRED

For the lead and the implementer. Fresh reviewer (Claude Opus); implemented none of this and reviewed no earlier round.

- **PR:** [#59](https://github.com/dvortsis/glancelot/pull/59)
- **Fix diff:** `bc387c50b1ddd0342f9f83772ff00ef1ac5728f3..b51b6c1` (six files)
- **PR head reviewed:** `2fd7a5244f03b2d2541340f74633e62fd5940fa9`. It adds only the handoff and `fail-before.txt` (checked).

The round 2 cases are fixed with one tab open. **With two or more tabs, three things go wrong in the Both view.** The preview's name and the file a command takes stay the same, except with ticked files (see Not blocking). The fault is that the view goes to the wrong item, and commands go with it.

## Must fix

All three are in `ui/Main.qml`.

### 1. With two tabs, saving the open photo elsewhere, or F5, moves the grid's cursor

`onTabsChanged` (line 195) sets `tabMoved`, which is meant to say that the tabs changed. But with two or more tabs the controller sends `tabsChanged` after every state change (`src/app/viewer_controller.cpp:479`). So `tabMoved` is true each time `noteOpened()` runs, and a reload counts as opening the photo.

Steps: open `p2.png`, open a second tab, choose `notes.txt` in the grid. Another program saves `p2.png`. The cursor and the preview jump to `p2.png`, and Ctrl+X, which doesn't ask, now cuts `p2.png` instead of `notes.txt`.

```text
                                       cursor before  after      Ctrl+X cuts
head      one tab   photo saved        notes.txt      notes.txt  notes.txt
head      two tabs  photo saved        notes.txt      p2.png     p2.png
head      two tabs  F5                 notes.txt      p2.png     p2.png
bc387c5   two tabs  photo saved        notes.txt      notes.txt  notes.txt
```

This is new in this round. It also contradicts the handoff ("A reload of the same photo doesn't move the cursor"). The two reload rows in the author's table run with one tab.

### 2. With two tabs, entering a folder from the grid skips its subfolders

Same cause: `gridEnters` (line 141) needs `!tabMoved`, so it is never true. Press Enter on folder `b`, which holds the folder `album` and photos. The cursor lands on `q1.png`, not on `album`, the first item.

```text
head      one tab    album
head      two tabs   q1.png
bc387c5   two tabs   album
```

The handoff says that entering a folder from the grid counts as moving the cursor by hand.

### 3. Switching to a tab in the folder above sometimes shows a folder, not the tab's photo

Tab 1 has `b/q2.png` open and tab 2 a photo in `b/album`. With the grid focused, run "Previous tab". The viewer opens `q2.png`, but the preview shows the folder `album`, and Ctrl+X takes `album`. It stays that way.

This happened in 5 of 13 switches. It is the round 2 case with a tab in another folder. The author's table has no tab in a parent folder.

By reading: `cursorMaybeMoved()` (line 158) skips its first block while the grid still has to place its cursor (`placeCursor`), and goes on to treat the grid's own cursor, set on the folder just left, as a move by hand. That also clears `cursorDue`.

### Suggested fix

1. Set `tabMoved` only when the active tab or the number of tabs really changes, as `slideshowObserve()` does.
2. While `cursorDue` is set and the grid still has to place its cursor, do nothing in `cursorMaybeMoved()`, and look again once it has.

I tried part 1 alone. Items 1 and 2 were gone, and the 13 tab switches that failed 5 times on the head were all right. But `aPhotoTheFilterHidesIsStillShownAndTaken(other folder)` then failed once (`notes.txt` shown instead of `p2.png`). It passed in all six runs on the head. So part 1 alone isn't enough. Part 2 is untested: its run was still waiting for a build slot when a full gate was queued, and I dropped it.

**Tests to add:** the two reload rows and entering a folder, each with two tabs; and a tab switch to the parent folder with the grid focused, repeated or with the listing held, because it is a race.

## Not blocking

- **One ticked file that isn't under the cursor.** With only `p1.png` ticked and `p2.png` opened by a tab switch, the preview names `p2.png` and a cut from the grid takes `p1.png`. That follows the lead's rule. But the "N selected" label appears only from two files (`ui/PhotoGrid.qml:459`), so only the tile's own mark says so.
- **Rename with several ticked files** takes the file under the cursor, while delete and cut take the ticked files. Older behaviour, and the rename dialog names the file.
- **`theTreeGivesUpTheCommands(hidden by focus mode)`** has no failing run. It doesn't matter: `currentSelectedFolder()` returns nothing once the hidden list loses the keys, so the worst result is a command that does nothing. By reading.
- **Changes that no test catches,** listed under Mutations.

## What held up

| Case | Result |
| --- | --- |
| Left, Right, tab switches and Ctrl+X in fast sequence, also with a tab switch between press and release; 194 cuts | the name shown when the command ran was the file cut, every time |
| A folder still loading, then a photo dropped (same folder, other folder; either pane) | the dropped photo is shown and taken |
| From a subfolder to the folder above by tree, drop, path bar and closing a tab; either pane | the opened photo is shown (one run each) |
| Filter hides the open photo, which is then renamed outside | new name shown and taken from the preview; the grid takes nothing |
| The same, then deleted outside | the next photo is shown and taken |
| Ticked files, delete by key | the question lists the ticked files |
| Detached grid, then the main window made active without a click | commands take the main window's photo |
| Detached tree, away to another window and back to the photo | commands take the photo |
| Right pressed again while a large photo still loads | the cursor isn't pulled back, with one tab or two. By reading, item 1's cause could still do it when the folder takes longer to list; fixing item 1 removes that |

- **The three ways not driven.** A tree click calls `viewer.openFolder`, the slideshow's timer calls `slideshowStep()`, and the file dialog calls `viewer.open`. The new code reacts to the viewer's photo, not to the caller, so calling these functions is enough.
- **`tests/grid_ui_tests.cpp`:** the one changed assertion only reflects the lead's decision.
- **Scope:** the files outside the grant are the five that the handoff names. No fixed sleeps. `pr_guard.py` run on the head: 0 errors, and a notice about 2,016 changed lines.

## Mutations

Each changes one thing in `ui/Main.qml`, runs matching tests, and is put back. The same tests pass unchanged (23 passed).

| Change | Result |
| --- | --- |
| The main window never gets the keys back from a detached pane | caught |
| An opened photo that the filter hides is forgotten | caught, 2 failures |
| Every opened folder counts as entered from the grid | caught, 2 failures |
| The cursor is placed before the grid has placed its own | caught |
| A cursor change counts as by hand without the grid's focus | **survives**, also in the target table |
| `keysHost` ignored for a detached preview | **survives**, also in the target table |
| `!tabMoved` removed from `gridEnters` | **survives**, on the one row run |
| The wheel doesn't call `photoOpened()` | **survives**; `noteOpened()` covers it once the photo changes |
| Next and previous don't call `photoOpened()` | **survives**, same reason |

## Merging with PR 55

Checked with `git merge-tree` against `220d62c370a0107c6b478fdff5c86e08a7f11434`. The handoff is right: two conflicts, both in `ui/Main.qml`, and Git doesn't flag that `changedNotice` is missing from the list that sets `keysHost = ""`. The described resolution keeps both behaviours, by reading. Not built. Check it again after the fix.

## Test runs

Windows 11, MSVC 2022, Qt 6.8.3, offscreen, software renderer, performance cores, in a build slot, at the PR head:

```text
b1_followup_targets_ui ........   Passed   78.14 sec   38 passed
b1_followup_opened_ui .........   Passed   24.77 sec   14 passed, 58 skipped
b1_followup_opened_grid_ui ....   Passed   56.27 sec   31 passed
b1_followup_opened_preview_ui .   Passed   53.12 sec   31 passed
```

All are under 200 seconds. Together they add about 3.5 minutes to every gate.

Hosted CI: every job passed on `b51b6c1`. The PR head has no check runs, so it needs a run before it can merge.

## Unverified

- A real window manager, a second monitor, the native file dialog.
- Linux: read only.
- `b1_followup_ui` and the other UI suites weren't run here.
