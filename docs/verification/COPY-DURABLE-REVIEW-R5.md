# COPY-DURABLE review, rounds 5 and 6

**Verdict: CHANGES REQUIRED, by reading only.** The lead has the blocking finding and some related ones, which aren't described here. The six findings below are low and don't block.

| | |
| --- | --- |
| PR, branch | 126, `claude/copy-durable` |
| Reviewed | `git diff e95a04f3ffaa9c5b27fdb2ee812544fdb93b066f 80f9ff88d50bc1079e3d6dd6a08706e869c25550` |
| Earlier rounds | `COPY-DURABLE-REVIEW.md`, `-R2.md` to `-R4.md`; not repeated here |
| Reviewer | Fresh context, implemented nothing here, reviewed no earlier round |
| Built, run or measured by me | **Nothing** |
| Log of the queued Linux run at 80f9ff88 | Still empty when I finished, so it counts neither for nor against |

## What I read

| Part | By reading |
| --- | --- |
| Folder errors during a transfer | Each of the four places named in the handoff reports the error and ends the move. Items that weren't tried get `FolderNotSaved`, and copies go on. A drive that can't answer for the folder above doesn't stop anything. Windows asks nothing for folders |
| Destination through a link, folder without files | Both are asked for |
| Recovery | The result is with the lead |
| The notice that stays | It keeps its place until closed and doesn't cover Pause or Cancel. Tab and Shift+Tab go photo, notice, divider, grid, and back. When it closes, the keyboard goes back to the photos. A second notice of the same kind is announced again. Findings 1 and 2 |
| New folder | A late failure waits until no dialog is open. The waiting state has no gap. Progress and failure are announced |
| GUI thread | I found no flush of a drive on it |
| Windows compiler | I found nothing that MSVC should refuse, in the program or in the tests. Only a build proves it |
| Speed in tests | I found no new test that depends on it. Every wait has a condition and a deadline of 10 s or more |

## Findings, none blocking

### 1. Low: Escape on the notice's close button does something else

`ui/DeleteFlow.qml:535-545`

**Scenario:** the keyboard is on "Close this message" and the person presses Escape. The button doesn't handle it, so the window does: in the grid it opens the photo view, in full screen it leaves full screen. The notice stays. `ui/ChangedPhotoNotice.qml` handles Escape itself. **Fix:** let Escape close the notice while its button has the keyboard, with a test.

### 2. Low: during a transfer the notice can cover the bar at the top

`ui/DeleteFlow.qml:501-506`

Above the progress, the notice is limited by the top of the window (0) and not by the top of the free area (`area.y`). **Scenario:** 540x360 with 200 % text and a transfer that is running. The test also only asks for `top >= 0`. **Fix:** compare with `area.y` in both lines and in the test.

### 3. Low: some harmless answers stop a whole move

`src/app/copy_move_service.cpp:407-408`

Every failure to open a folder, except "no permission to read", counts as an error of the drive. That includes too many open files, too little memory, and the refusal of macOS privacy settings. Since this round it ends the whole move, also for the folder above the destination. The originals stay, so it is the safe direction, but the message blames the disk. **Fix:** treat an open that failed for such a reason like "couldn't be checked".

### 4. Low: a folder that was moved in part doesn't say why

`ui/TransferFlow.qml:187`

After a folder error in the middle of a folder, its line says only "Not everything in this folder was moved." The reason appears only on the items after it, and there may be none. **Fix:** add the reason.

### 5. Low: a message that asks for something goes away after 6 s

`ui/RenameFlow.qml:175`, `ui/Main.qml:2268`

"The new folder couldn't be removed again. It may not be saved." is shown as a short notice when its dialog has closed. **Fix:** `keepNotice`.

### 6. Note: some texts may be spoken twice

The labels have the role `AlertMessage` and are announced as well. Listen with a screen reader before changing anything.

## The prepared run with 81 changes

I read it; it hasn't run. It applies cleanly to 80f9ff88. Each change is switched on alone and is paired with a named test, and by reading each pair fits. **What it needs to count as proof:**

- The three runs without a change (`ok_*`) are green.
- Each of the 81 others is red with a `FAIL!` line in the named test, at the check it is meant for. A crash, a timeout or a program that didn't start isn't proof.
- Where a change names more than one test (M01, M04, M13, G1, N11, Q20, Q27), every one of them fails. A red run shows only that one did.

**Missing:** changes with tests for findings 1 and 2. The Windows-only rows for a copy that couldn't be checked and a copy in use need a run on Windows. The lead has some further cases.

## Not verified

- All programs of this branch on Linux at 80f9ff88, and the 81 changes.
- A build with MSVC. Nothing since a7fd96f8 has been compiled there.
- The notice on a real screen: photo, grid and Both views, 540x360, 200 % text, right-to-left. No test covers right-to-left.
- A screen reader: the notice, its close button, New folder's progress and failure.
- A real drive that reports an error, a network drive and a FUSE drive.

## Merging

Not yet. The next round needs a fresh reviewer, because the fix isn't mechanical.
