# B1-FOLLOWUP review, round 4: CHANGES REQUIRED

For the lead and the implementer. Fresh reviewer (Claude Opus); implemented none of this and reviewed no earlier round.

- **PR:** [#59](https://github.com/dvortsis/glancelot/pull/59)
- **Fix diff:** `2fd7a5244f03b2d2541340f74633e62fd5940fa9..e59c4b14aa0f2e95e1452f7a55b87100de416411`
- **PR head reviewed:** `e59c4b14aa0f2e95e1452f7a55b87100de416411`
- **Merge of `main`:** `98a1244`, only its conflict resolution in `ui/PhotoGrid.qml`

The new design works. Round 3's three findings are closed, and so is the case that PR 55's reviewer found. One gap is left: **while a folder is still being listed, cut can take the folder just left, although the preview names a photo.**

## Must fix

### 1. With the grid focused, a command takes the folder just left while the parent folder is still listed

Steps: Both view, keys in the grid. One tab has `b/q2.png` open, the other a photo in `b/album`. Switch to the first tab, and press Ctrl+X while `b` is still being listed. The preview shows `q2.png`, but **the whole folder `album` is cut**. Cut doesn't ask.

Real Ctrl+X, with the listing held after its first row:

```text
to the parent by   preview names   selected in the grid   Ctrl+X cuts
tab switch         q2.png          album                  album
closing the tab    q2.png          album                  album
drop               q2.png          album                  album
open               q2.png          album                  album
folder tree        q1.png          album                  album
```

With the preview focused, all five cut the photo. Once the listing ends, both panes are right.

It also happens with the shipped thresholds. Folder of about 600 files, a source that needs a few ms per file, as a network drive may:

```text
per file   wrong from .. to       folder listed after
3 ms       1015 .. 1978 ms        2003 ms
5 ms       1025 .. 3148 ms        3183 ms
10 ms      1036 .. 6179 ms        6196 ms
```

On a local disk with 12,000 files it was wrong for only one look per switch, in 4 of 4 switches.

- **Cause.** `DirectoryEntryModel::setDirectory()` (`src/app/directory_entry_model.cpp:624`) selects the folder just left. `goToPhoto()` (`ui/PhotoGrid.qml:147`) can't move the cursor until the photo has a row. Until then `deletionTargets()` (`ui/PhotoGrid.qml:115`) returns that folder, which the user never chose. Rename and delete use the same target; their dialogs name it.
- **New in this round.** With the `ui` folder of `2fd7a52`, the preview names `album` too in the held case, and the 5 and 10 ms runs show no difference. With `main`'s there is none in any of the three runs. Batch 6 shows rows while they arrive; the new design shows the photo before its row is there.
- **Why the tests miss it.** `HeldListing` lists in reverse order, so `album` comes last. And the table's check skips every moment when the grid doesn't list the photo (`ownItem`, `tests/b1_followup_opened_ui_tests.cpp:246`). The handoff names this as a decision ("the grid acts on its own item"). It contradicts the lead's rule.

**A fix that worked here,** as the first line of `deletionTargets()`:

```qml
if (placeCursor && goTo.length && selectedPath !== goTo) return [] // the grid still has to go to the opened photo
```

With it, the five cases take nothing until the photo is listed, the three slow runs show no difference, and the author's stand-alone tests pass (34 passed). The four tables weren't run with it. Compare the paths as `pathKey()` does.

**Test to add:** the tab switch to the parent with the folder's row first, held, with the grid focused.

## Round 3's findings and the extra case

| Item | Result |
| --- | --- |
| 1. A save or F5 moves the cursor | Closed. 16 cases: in place, temporary file and rename, delete and rename, another file; one tab and two; four saves each |
| 2. Entering a folder skips its subfolders | Closed, one tab and two (author's test; it fails when the entered folder is forgotten) |
| 3. A tab in the folder above shows a folder | Closed for what is shown. What is taken meanwhile is the finding above |
| PR 55's case: a photo opened again in a visited folder | **Fixed.** 72 combinations of 8 reopenings each: open or drop; folder left by open, path or tree; 1 and 3 tabs; normal and slow listing; either pane. All ended on the right photo, with the cursor on it. With `main`'s `ui` folder the preview ended on another item |

## The signals

Every caller of `open()` and every navigation result was read. `photoOpened` came once per opening, after the new photo was set, and never for a reload, a sort, a wider root, or a photo or folder renamed outside.

```text
open while a folder loads      p4.png
two folders at once            p1.png/auto
three steps at once            p2.png p3.png p4.png
folder, then a step at once    q1.png/auto q2.png
step, then F5                  q3.png
two tab switches back at once  q1.png p1.png q1.png
missing, cancelled or empty folder   none
```

`cursorMoved` is sent from every key, click and type-ahead path. It is not sent where the grid places the cursor.

## Random sequences

Three runs of 60 seconds: 822 actions in 20 fresh windows with 1 to 4 tabs, compared about 1.3 million times. Steps, tabs, drops, folders, filters, sorting, ticks, saves, renames and deletes from outside, detached panes, slow listings, focus changes. After 435 waits for quiet, shown and taken differed only for the known reasons below. While things were under way:

| Kind | Verdict |
| --- | --- |
| Ticked files | known |
| The filter hides the open photo, grid focused | the grid takes its own item, see below |
| Listing under way | the finding above. After a rename, the grid still has the same file's old name for a moment |
| The photo's row has just arrived | one turn of the event loop, same cause as the finding |

One case of the filter kind came just after a click on `notes.txt`: the open photo had been deleted from outside, the next photo opened by itself, and the filter hid it. The preview named `p4.png`, a command would have taken `notes.txt`.

**A fault in this probe:** a fourth run, with the trial fix, went up out of its test folder into the PC's temporary folder. There it deleted one real file, a cached notification icon of another program, and may have overwritten it before. No other file still there has a change time from these runs, but another deletion can't be ruled out. The probe was withdrawn and that run isn't counted.

## The merge and the monitor test

- **Conflict resolution: right, by reading.** Against `main`'s version nothing of A1's press, release, double-click, arrival or scroll code is missing. The additions are this PR's. The clicked file is still found by its path. The author's click test passes.
- **`tests/monitor_customization_ui_tests.cpp`: justified.** It changed the model directly. In `ui/` and `src/`, only the grid's own functions choose a row, so no user action is hidden.

## Not blocking

- **A filter hides the open photo, grid focused.** The preview names `p2.png`, and a command takes the grid's own item. The author's test `aPhotoTheFilterHidesIsStillShownAndTaken` expects this, and round 3 accepted it. The lead's "always" doesn't fit it, so the lead should confirm it.
- **A wrong comment,** `ui/Main.qml:148`. Another photo can open by itself in the entered folder without a new navigation: enter `b`, step into `b/album`, move the cursor, then `album` is deleted. `b`'s first photo opens and the preview stays on the cursor's item. Shown and taken agree.
- **Grid view, then Both.** After a folder opened by path in Grid view, the cursor is on `album`, and Both moves it to `q1.png`. The handoff says that the preview shows the cursor's item.
- **A step right after a cursor move** (up to 60 ms) starts from the photo still open, not from the one just chosen. The right name is shown.

## Mutations

The author's stand-alone tests, 34 passed unchanged.

| Change | Result |
| --- | --- |
| Arriving rows don't look for the opened photo | caught |
| Ticks change when the cursor goes to the photo | caught |
| The placement doesn't look for the opened photo | caught |
| The entered folder is noted before the navigation clears it | caught, 3 failures |
| An opening doesn't move the grid's cursor | caught, 5 failures |
| The grid goes to the photo outside the Both view too | **survives**; only the cursor's place in Grid view changes |
| Changing to Both doesn't start the preview's timer | **survives**; by reading, the grid's listing starts it as well |

Five more were planned and dropped when a full gate needed the PC.

## Merging with other branches

`git merge-tree` at the head: `main` (`bb02e8e`) and PR 71 (`e6ae5af`) merge cleanly. PR 55 (`58d84b7`) has the two conflicts that the handoff describes, and the third edit (`changedNotice` in the list that sets `keysHost`) is needed. PR 55's re-reads don't send the new signal, by reading. Not built.

## Other checks

- `pr_guard.py`: 0 errors, a notice about 2,450 changed lines. The two sleeps in the PR's tests are marked `sleep-ok`.
- Scope: the files outside the grant are the ones the handoff names.
- Hosted CI on the head: every job passed, `viewer` and `linux-viewer` included.
- Probe build: Windows 11, MSVC 2022, Qt 6.8.3, offscreen, software renderer, performance cores. It held the review probes and switches for C++ changes, all off.

## Unverified

- A real network drive, a real window manager, a second monitor.
- `perf_enum_ui`, the four tables, `b1_followup_targets_ui` and `monitor_customization_ui` weren't run here; hosted CI ran them.
- Linux: hosted CI only.
