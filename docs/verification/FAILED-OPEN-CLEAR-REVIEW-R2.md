# FAILED-OPEN-CLEAR review, round 2

**Verdict: CHANGES REQUIRED**

| | |
| --- | --- |
| PR | 55, `claude/failed-open-clear` |
| Reviewed head | `7311f1b208a4ea03d728a29af3c2f7ea71693afd` |
| Fix diff | from `9ff5ffcaf298f2aec7084810e8a0a90c2d9c7734`, without what came from `main` |
| Merge of `main` | `2e1e837`; its tree equals a clean `git merge-tree` of its two parents |
| Round 1 | `FAILED-OPEN-CLEAR-REVIEW.md` at `dd15cf2` |
| Reviewer | A fresh session that implemented none of this |

The main fix works: a changed photo that another program holds now comes back by itself, and the retries behave. The message itself still has three problems.

## Blocking

### 1. The message stays over another item (Both view)

`ui/Main.qml:1244`. The message is visible whenever the open photo is unreadable. It ignores what the preview is showing.

Steps: Both view, with the message up for `p2.png`. Move the grid's cursor to a folder or to a file that isn't a photo.

```
panel "a-folder"  "Folder"                                  | message shown true "This photo changed on disk, ..." | file "p2.png"
panel "notes.txt" "Glancelot can't preview this file type"  | message shown true "This photo changed on disk, ..." | file "p2.png"
```

The preview names the folder, and the message above it says "This photo changed on disk". This line is older than round 2; round 1 missed it.

Fix: show the message only while the preview shows that photo, for example with `previewState === ""`. Add a test for both rows.

### 2. A large photo that is saved again never comes back, and the reason is wrong

`src/app/viewer_controller.cpp`, `handlers.fits`. The check allows four times the photo's bytes plus the picture on screen, within at most 1 GiB. A reload keeps the picture, so a photo from about 54 megapixels up never fits. Glancelot says it opens photos up to about 67.

Steps: open an 8000x7000 PNG, then save a good 8000x7000 PNG over it.

```
free MiB 4216
notice true "This photo changed on disk, and the new version can't be shown. There isn't enough free memory to open this photo. Close other programs, then open it again."
healed within 45 s false
F5 1 ready false QSize(0, 0) "There isn't enough free memory to open this photo. ..."
F5 2 ready true QSize(8000, 7000)
```

Closing programs doesn't help, and by the code the retries go on every 15 seconds without a chance. The first F5 clears the picture; only the second opens the file. A plain step from a 640x480 photo to this one worked no better: it gave the same error, although the step after it succeeded.

The limit is older than this PR, and `main` has the same check. The untrue, stuck message is this PR's. The lead has a decision for the author on the limit.

### 3. In the Both view, the keyboard can't reach the message

`ui/ChangedPhotoNotice.qml` (`activeFocusOnTab`) and the canvas's `Keys.onTabPressed` in `ui/Main.qml`. At 540x360 and 200% text the end of the message has to be scrolled to. In the Both view, Tab only goes round the split handle, the grid and the canvas. 40 presses of Tab and 45 of Shift+Tab never reached the message.

In the photo view it works: 8 presses of Tab, then Down scrolls.

`theChangedMessageFits` can't see this, because it sets the focus itself. With `activeFocusOnTab: false` it still passes. The test should press the real Tab key, in both views.

## Important, to fix in the same round

### 4. Six protections of the retries have no test

The shipped code is right in all six: a review test passed on it and failed with the change. The packet's seven retry tests (10 rows) passed with each change, so a later edit could break any of these unnoticed.

| Change | What went wrong in the review test |
| --- | --- |
| A retry doesn't wait for the user's pending step | It read the old file while the step was pending |
| A minimised window counts as visible | One read while minimised |
| Low memory isn't retried | The photo never came back |
| The same reason is announced each time | Told twice |
| A decoder crash in the second read isn't handled (`\|\|rereading`) | The message said "timed out", about 15 s later |
| M5: the timer doesn't check the state | See below |

**M5 can be tested, so the handoff's reason is wrong.** Opening a folder without photos leaves the photo without going through `open()`, so the timer still fires. Without the check, a decoder started with no file, and the status changed from "No supported images in this folder." to "This photo could not be opened, because the decoder stopped."

The reasons for **M4** and **M12** hold, by reading.

## Notes

- After the message goes, the hidden message keeps the keyboard focus. Right still steps to the next photo. The scroll position also stays (29 px), so the next message can start partly scrolled. Return both to the start.
- The scroll area takes focus but has no name or role of its own for a screen reader.
- `reloadCanPass` is set and never read.
- The first read after 3 seconds also runs for a hidden window. Only the later ones wait.
- If the folder can't be listed (a dead network drive), the re-read waits for that listing, so the message comes late. By reading only.

## Round 1 findings

| Finding | State |
| --- | --- |
| 1 the message stays over a readable file | Closed, except for large photos (blocking 2) |
| 2 the settling rule has no test | Closed |
| 3 the message is cut off | Closed for the pointer and the photo view; open for the keyboard in the Both view (blocking 3) |
| 4 picture commands in the error state | Closed |
| 5 refused pastes with the check mark | Closed |

## What was checked and holds

**Retries, at the shipped pace, for 72 seconds:** gaps of 2.0, 5.2, 15.2, 15.0, 15.0 and 15.0 s. No state change, no announcement and no decoder left running. After the file was released, the new picture came with no flash.

**300 retries,** 40 times faster in the review build: at most one decoder, memory 96.3 MB at 20 reads and 95.8 MB at 300, handles 361 and 326.

- A step that takes 5 seconds: no retry in between, and the next photo opened.
- A tab change while a re-read was about to succeed: its picture never appeared in the other tab.
- Minimised: no read. After restoring, the photo came back.
- Readable and not, 40 changes with steps in between: 0 pictures under another file's name, and the right picture at the end.
- A file that grows for 11 seconds: 6 reads. The message neither appeared nor flickered, and the picture stayed until the new one came.
- Low memory: retried, and healed.
- The output gets the new picture after a retry.

**Blocked commands.** Fit on a chord (Ctrl+J, Ctrl+K), Zoom in on J, 200% on Ctrl+2, and Rotate: all worked before, none ran in the error state, and all worked on the next good photo. This holds in the photo view, the Both view with the preview focused, and a detached preview. With the grid focused they never act, as before. The command search says "No photo is shown". Holding Z while stepping onto a bad file leaves the zoom right.

**Appearance.** In light and dark at 540x360 and 200%, in both views, the message fits or shows its scroll bar. It didn't take the focus when it appeared.

**`showNotice`.** Every caller was read. Only "Moved ... to the Recycle Bin" passes "success". Refusals show "info" and failures "alert". The same is true after the merge with PR 59.

**Sleeps.** All added ones have `// sleep-ok:` and a reason.

## Merges

- **PR 59** (`b51b6c1`): one conflict, in `ui/Main.qml`. PR 59's side is empty, so keep PR 55's block. By reading, its `previewItem` and PR 55's `previewSubject` then name the same file after a failed open: the bad one. `ui/DeleteFlow.qml` merges cleanly. The fix for blocking 1 is near this code.
- **PR 58** (`7064fc9`): one conflict, two `include` lines in `CMakeLists.txt`. Keep both.
- **`main`** (`4f27758`): clean.

## Test runs

Windows, offscreen, on performance cores. The review build had a switch for the changes below, off for these runs.

```
failed_open_ui    75 passed, 0 failed, 0 skipped
```

Hosted CI on the head: all checks passed, `ci-ok` included.

## Mutations

Run against the packet's own tests that cover the area.

| Change | Result |
| --- | --- |
| A timeout isn't retried | caught |
| The re-read isn't ended by a success | caught |
| Keys not blocked after a failed open | caught |
| Commands also blocked while a photo loads | caught |
| Tab can't reach the message | **survived**, blocking 3 |
| The six in finding 4 | **survived** |

## Not verified

- Five planned mutations did not run: "success" as the default notice, no "success" passed, a scroll bar that hides, no Down key, and a message that isn't reset. The author reports the reset one as caught.
- `fs_watch` and the other test programs were not run here; hosted CI ran them.
- The merged result with PR 59 or PR 58 was not built.
- Contrast was not measured again; round 1 did, and the colours are the same.
- Two Glancelot windows on the same file. By reading, each window is its own process with its own timer.
- Closing the window during a retry, by reading only.
- A real GPU, a real screen reader, network drives and physical displays.
