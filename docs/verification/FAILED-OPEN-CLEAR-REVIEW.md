# FAILED-OPEN-CLEAR review

**Verdict: CHANGES REQUIRED**

| | |
| --- | --- |
| PR | 55, `claude/failed-open-clear` |
| Reviewed head | `9ff5ffcaf298f2aec7084810e8a0a90c2d9c7734` |
| Merge base | `2eb79604e17dd156d4c83b06ec3031d0cbc85c71` |
| `main` during the review | `ff56b6c70baecf38e1e3cf628b42af2d7331dc24`; it now contains batch 4 |
| Reviewer | A fresh session that implemented none of this |

The failed open works as decided: the picture goes, the file is named, and the reason is plain. The failed reload does not: the message can stay for good over a file that can be read again (finding 1).

## Blocking

### 1. The "new version can't be shown" message stays after the file becomes readable

`src/app/viewer_controller.cpp:791` (`fail`) and `:806` (`reportReloadFailure`).

Decision: the message shows only if the new version still can't be read. The code does not check that. When the 3-second timer fires, `reportReloadFailure()` publishes the old failure without reading the file again. It relies on the watcher to start another read, but the watcher reports changes to the file, and a program letting go of a file is not a change.

Steps (Windows, real decoder and watcher):

1. Show a photo.
2. Another program replaces it with a good picture and keeps it open without sharing. In the "writer" rows, that program is the writer itself; in the "scanner" rows, a second program opens the file just after the write.
3. The automatic read fails. The other program closes the file 0.8, 2 or 5 seconds later.
4. The test opens the file itself, which succeeds, then waits 20 seconds.

The new picture never appears and the message stays, in all six rows. Two rows closed the file within the 3 seconds, before any message was due.

```
scanner-800   healed false after ms 20003  ready=0 img=64x48 notice=1
scanner-2000  healed false after ms 20008  ready=0 img=64x48 notice=1
scanner-5000  healed false after ms 20010  ready=0 img=64x48 notice=1
writer-800    healed false after ms 20013  ready=0 img=64x48 notice=1
writer-2000   healed false after ms 20013  ready=0 img=64x48 notice=1
writer-5000   healed false after ms 20019  ready=0 img=64x48 notice=1
"This photo changed on disk, and the new version can't be shown. Glancelot can't read this file. Check that you
have permission to open it and that no other program is using it."
```

F5 is the only way out, and nothing on screen says so. By reading, `main` does not retry either, but it does not make this claim.

Fix: when the timer fires, read once more as a reload, and show the message only if that read fails too. After that, keep retrying at a bounded, slowing pace while the reason is one that can pass (can't read, changed while decoding, memory, timeout). Add a test that holds the file as above.

## Important, to fix in the same round

### 2. The settling rule has no test

With the timer set to 0 ms, so that the message shows at once on every half-written save, all tests selected for that rule still pass (mutant M11). `savedInTwoHalvesNeverShowsTheError` looks for the message only at the end, when it has already gone. It should record whether `changedPhotoNotice` was ever visible.

### 3. The changed-photo message is cut off in a small window with large text

`ui/ChangedPhotoNotice.qml:13` and `ui/Main.qml:1232`. The height has no limit. At 540x360 and 200% text:

- Photo view: the message is 173 px tall from y=176, and the bottom bar starts at about y=312. The last line is hidden.
- Both view: it is 421 px tall from y=64, in a window 360 px high. More than half is hidden, and it covers the whole photo.

The error state handles this size; the message does not, and the size matrix does not test it.

### 4. Picture commands still run in the error state

The queue row says zoom, fit and rotate are disabled, and the handoff says "as buttons and as commands". Only `scopeAllows` (`ui/Main.qml:544`) checks. `routeAllows` (`:554`), which `invoke()` and the command search in Settings use, does not, so Fit, Actual size, Zoom and Rotate are offered there as runnable. `pictureCommands` (`:83`) also omits `zoom-50`, `zoom-200`, `zoom-400` and `hold-actual`, so a key bound to one of them stays live.

The effect is small: they do nothing, and the next photo opened at normal zoom and rotation. Check `openFailed` in `routeAllows`, complete the list, and give `routeBlockedReason` a sentence; it would now say "Not in grid view".

### 5. After the merge with `main`, refused pastes get the success check mark

Not a defect in this head. `git merge-tree` reports no conflict, but `main` now has `TransferFlow`, whose notices reach `deleteFlow.showNotice(text)` with no kind (line 2050 of the merged `ui/Main.qml`). "Wait for the current copy or move to finish.", "That list is out of date. Paste again." and "It's already in this folder." would all get the check mark, which this packet's acceptance forbids. `main` also holds code this head lacks, so it must be merged in before the gate anyway. Pass "info" at that line in the merge.

## Minor, not blocking

- **Output after two bad files in a row** (`viewer_controller.cpp:797`): `displayManager.updateImage` is skipped when the picture is already gone, so the output still holds the first bad file's path (`a2.png` while `a3.png` is on screen). No picture is shown wrongly.
- **Pinning a kept picture** says "Open a photo first to pin it as a reference." while a photo is on screen.
- **Renaming inside Glancelot** counts as an open (`reconcileRenamedPath`), so a kept picture is cleared and the error shows. A rename by another program keeps it. Both name the right file.
- **The pill says "Opening p2.png…"** between a failed reload and the message, although nothing is loading.
- **`fs_watch_tests.cpp`:** see below.

## What was checked

**Races.** 160 random steps, opens and F5 presses over 14 files, a third of them bad: 0 cases of a picture under another file's name, or of an error over a good file. A late failure after a newer photo, a cached photo whose file turned bad, six quick F5 presses on a bad file, and repeated tab switches between a bad and a good file all ended correctly. A bad file that was deleted and came back good opened by itself. Generation checks hold.

**Both view.** With the preview following the grid's cursor, a failed reload kept the picture and showed the message. The relisting did not turn it into an open.

**What acts on which file, in the error state.** Window title, file name, copy path and the delete dialog all used `p2.png`, the file on screen. The delete was planned, not confirmed. When the bad file goes away, the next photo opens. The tab remembers the bad file. Copy image refuses. By reading: rename, cut and copy use the file on screen, and the position saved for a restart changes only after a successful open, so a restart returns to the last photo that opened.

**Appearance.** Screenshots looked at: 540x360, 800x600 and 1180x780, at 100%, 150% and 200%, in light, dark and high contrast, in both views. Names with Hebrew letters, `&amp;` and `%1 %2` are shown literally. (Offscreen, Hebrew letters are drawn as boxes, because the test font lacks them.) Lowest contrast over all 40 families, light and dark: reason 5.9:1, name 12.1:1, message text 13.0:1, alert icon 7.8:1. The error panel is an alert for screen readers, with the name and the reason. Focus stays on the canvas, or on the grid in the Both view.

**File name under Settings at 540x360 with 200% text:** seen here too. This packet does not change that label. `main` was not run to compare.

**The changed `fs_watch` tests.** Both now expect the right result: `previous()` goes to a photo that is not on screen, so it is a failed open. The deadline row still proves the timeout. `malformedRevisionReply` proves less than before: seven kinds of failure share the new sentence, so it no longer shows that the revision check was the one that refused. The `revisions == 1` check limits this. Asserting the trace line `failure detail:` would restore it.

**Sleeps.** None added without a condition.

**Overlap.** `git merge-tree` is clean against `main` (`ff56b6c`), batch 4 (`ca62962`, now in `main`) and PR 7 (`07b660c`). PR 7 touches only the grid's count label in `ui/Main.qml`. For batch 4, see finding 5.

**Hosted CI on this head:** all checks passed, `ci-ok` included.

## Test runs

Windows, offscreen, performance cores. The build had a switch for the mutations, off for these runs.

```
failed_open_ui   58 passed, 0 failed, 0 skipped
fs_watch         82 passed, 0 failed, 0 skipped
```

## Mutations

Each ran against the tests in `failed_open_ui` chosen for it, not the whole suite.

| Change | Result |
| --- | --- |
| M2 a failed reload is treated as an open | caught |
| M3 F5 counts as an automatic reload | caught |
| M8 a failed open does not clear | caught |
| M9 "no longer there" never used | caught |
| M10 "empty" never used | caught |
| M13 the reload message is never shown | caught |
| M14 the output is not told | caught |
| Q3 the pill repeats the error | caught |
| Q4 keys not blocked in the error state | caught |
| Q6 a later note replaces the reason | caught |
| Q8 every notice has the check mark | caught |
| **M11 the message shows at once** | **survived**, finding 2 |
| M4 `open()` does not stop the timer | survived |
| M5 `reportReloadFailure` without its guard | survived |
| M6 a renamed photo is not recorded as shown | survived |
| M7 a passing failure in a background re-read counts as a failure | survived |
| Q1 `openFailed` does not compare the file | survived |
| Q2 the message is not reset when the photo is good again | survived |
| Q7 no error if the open failed before the window loaded | survived |
| M1, M12 one of the two "is this the photo on screen" checks removed | survived; each covers for the other |

M4 and M5 guard the same timer as finding 1, so the fix should bring tests for them. For Q7, `failedBeforeTheWindowLoaded` passes without the line it is there to protect.

## Not verified

- A real GPU, a real screen reader, network drives, physical displays and Linux (hosted CI only).
- A restart after a failed open, a late first look at the file, and a background re-read that fails: by reading only.
