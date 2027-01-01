# E4 review, round 3: help when something can't be opened (F061, NAV-08)

- **Pull request:** #159, `claude/e4-recovery`, on `claude/d2-capability` (`07f691a4e9c0ef6ba869a141d84db09a093d46e9`)
- **Reviewed:** `git diff 991ede511fcbef8dd4bdb9762050464c81d9e48c a334fe7887bbe9c3c060314df07d8e683479c361`, the finished design as a whole, and `git diff a334fe78 b03670636004beac4c7319afa7999fbd039364b5` (only `tests/recovery_ux_ui_tests.cpp`, apart from the handoff). The head `2ccd149e583f79dbdb40245ece7f605d73efb0e8` changes only the handoff.
- **How:** by reading, by a new reviewer, with the logs of the Linux runs that had output.
- **Verdict: APPROVED.** It counts only once the runs under "What the verdict waits for" are green.

Nothing is blocking. The six points of the first round and the four gaps of the second are closed. One record holds the newest move, `RecoveryUx::end()` is the only way to end it, and the tab's own state ends when something arrives, no longer when something begins.

## What the verdict waits for

1. `recovery_ux`, `recovery_moves`, `fs_watch` and the rest of the targeted list, green at `b0367063`. There was no output of a run at that commit when this was written.
2. `capability_ui`. Two of its tests failed at `c50240e1` and haven't run since: `theKeyboardReachesEveryLine` (a row isn't inside the view) and `aRawPhotoSaysThatItIsAPreview` (`previewState` is "" and not "folder"). By reading, this packet doesn't cause them: it doesn't touch Settings, and its two new conditions in `previewState` do nothing while no move is open. But `previewState` is a property that this packet changes, so that is no proof. Either they are green at the head of E4, or they are shown to be red at `07f691a4` too.
3. The run with the 46 faults. Its log is empty so far, so no run shows yet that the new checks can fail.

## The red test of the tree

The author's explanation is right. At `a334fe78` the row that the test clicks can't exist before the root is raised:

- `FolderTreeModel::sync()` calls `resetRoot(snapshot.root)` unless the list of all drives is on. Then the tree has that one folder and what is below it.
- Only `browseComputer()` turns the list of drives on. `app/main.cpp` and a button in `ui/FolderTree.qml` call it. The test and its harness don't.
- The test opens a photo in `c`, so the root is `c`. `b` lies beside `c`, not below it.

After `raiseRoot()` the root is the folder above, which the test waits for, and `b` is a child of it. Later visits inside keep that root (`listFolder()` and `scan()` put it back), so the second and the third click find the row as well. The next test opens a folder elsewhere, which doesn't take the raised root over. The types and the calls of the correction fit. A click that finds nothing now says what the tree holds.

So it was a fault of the test, and the app needs no change for it. In the app the tree starts with the drives; the tree's own click handler is the same there.

## The points of the earlier rounds

| Point | Now |
| --- | --- |
| R1, six points | Closed. What is on screen and what is remembered stays until the move has arrived. |
| R2, 1: a tab that hasn't arrived is forgotten | Closed. `Tab::Away` and `Tab::Unavailable` last until `reached()`. Every other end leads to `showUnavailable()`, or is followed by a newer move that does. One way around it is left, note 1. |
| R2, 2: the slideshow takes Back away | Closed. `navigating()` is true while a move is open, so the slideshow waits. |
| R2, 3: "Loading…" for good in the Both view | Closed. If the move doesn't arrive, `onStayed` starts the preview of the cursor. If it arrives, `photoOpened` makes the photo the source of the preview again and the cursor goes to it. That holds for a tab's photo too, and when the decoder or the listing is faster than the drive's answer, because all three end in `photoAnswered()`. |
| R2, 4: the click in the tree goes another way | Closed. `openFolder()` is a move like the others, with the same messages. |

## The rule in every order

Followed by hand: arrives, fails, is cancelled, is overtaken (by a step, a photo, a click, a tab, Back, Forward), never answers, and a job of the app in between.

- **Ended once.** `end()` does nothing for a move that is over. An answer counts only for the same number, the same file and the phase that asked.
- **View and history.** The history moves only in `recordVisit()` of the folder that was asked for. `a334fe78` rightly leaves out the one report that came between the arrival and the opening of the photo. `open()` sends one in the same turn.
- **Status and busy sign.** Both follow the record. A job that was dropped no longer keeps the view busy.
- **The app's own work** never begins a move. If it takes the place of the person's listing, the folder is listed again afterwards.
- **Nothing blocks or outlives.** No new question to a drive on the GUI thread. At most 8 looks for photos, 8 for the history and 3 hanging folder jobs. A thread that hangs owns copies of what it uses.
- **Speed.** A step costs a few comparisons more. A tab's photo still opens at once.

## What a person sees

The words are plain and name the folder and the next step. A photo stays when its folder is lost. The buttons can be reached with Tab and give the keys back when they go. A held key doesn't press them, messages are announced as alerts, and at 200 % in 540x360 they shrink instead of being cut off. By reading only: the pictures haven't been made yet.

## Notes, not blocking

1. **"Try again" can leave Next, Previous and Skip dead in a tab.** `retryFailed()` (`viewer_controller.cpp:1333`) begins a move by itself, without `reached()`. Take a tab whose photo fails to open while its drive still hasn't answered. "Try again" ends the tab's own move, and the tab stays `Away` with nothing open. If the photo fails again and the folder is then listed, Skip is offered, but `step()` returns at once because of `away()`. Opening any photo or folder gets out of it, and nothing is lost. It needs a slow drive and two failures, so it doesn't block. Smallest fix: `reached(true);` after `recoveryUx.begin(...)` in `retryFailed()`, and a test that holds the drive's answer for a tab with a damaged photo.
2. **In the Grid and Both views the waiting message can be missing.** The status toast leaves both to the status bar, and `gridSummary` is hidden at a width of 680 pixels or less, or with the bars. When a photo is open, a slow folder then says nothing, although Esc works. The Grid view was like that before; the Both view used to cover its preview with a loading message. Let the toast show while `waiting` in these views too.
3. **A switch between two tabs of the same folder lists that folder again.** `scan()` starts from an empty `Navigator` while the tab is away, so the known order isn't used. Only a Next right after the switch in a very large folder waits longer. `nav` could stay when its folder is the tab's.
4. The limits A, F, G and H in the handoff are described correctly and can stay.

## Where it meets other pull requests

- **PR 166 (online-only photos): breaks without a word.** The handoff doesn't list it. Git reports conflicts in `viewer_controller.cpp`, `ui/Main.qml` and the translations, but not this. There, `open()` downloads nothing while `automaticMoves` isn't 0.
  - `retryFailed()` opens the photo with an `AutomaticMove`. "This photo is only online. Press F5 to download it." counts as a failed photo, so F5 would only show that message again and never download. Set `nextWish=Wish::Now` before its `open()`.
  - `photoAnswered()` does the same for Back and Forward, which are a person's wish there today. Set the wish for a `History` move too.
  - `navigate()`: keep `result.step=true` next to `result.folderLost`.
  - `onStayed` calls `schedulePreview()`. A photo that the person picked while a move waited is then offered but not downloaded: `pickedPath` is empty while a move is open, so the pick has to be remembered until the move has ended.
  - `preview()` itself fits: it goes through `open()` and is a move like any photo.
- **PR 144 (hidden files):** as in the handoff. `noPhotos()` goes into `listFolder()`, the message for `found.hidden` into `searchFolder()`. `onCanvas` of the status toast compares with "No supported images in this folder.", so the longer text needs to be added there.

Whoever lands second has to do this, with a test that F5 downloads.

## Tests

- The table compares tabs, history, photo, path bar, tree and grid after each of 213 cases, so it finds a place that disagrees. It found the fault in the history that `a334fe78` mends.
- Waits have a condition and at least 10 seconds. The few fixed ones are marked `sleep-ok` with a fair reason: a drive that doesn't answer, nothing may happen, and the pictures.
- Linux, `a334fe78`: `recovery_moves` 213 cases in 82 s, `recovery_ux` in 126 s (68 passed, 1 failed, 1 skipped, which is the table), `fs_watch` in 78 s. All below 200 s.

## Unverified

- Everything under "What the verdict waits for", and the pictures of each state.
- Windows: nothing has been compiled or run there. I found no error by eye in the code that only Windows compiles.
- A real network share, an unplugged drive, a screen reader.

## Addendum: notes 1 and 2

**Reviewed:** `git diff 2ccd149e583f79dbdb40245ece7f605d73efb0e8 e78b65f0`, by reading. `aeebea9c30471ff0fc880f28e6a1083f858d6cf6` then merges D2's `769af827` and adds nothing of its own; `854bf46c` changes only the handoff. **Confirmed. The verdict stays APPROVED**, now for `aeebea9c`, and it still waits for the runs, whose logs were empty.

**Note 1.** Going to the tab again is better than what this review proposed. While the folder of a tab is waited for, the failed photo on screen is the one of the tab before, and `reached(true)` would have counted it as the tab's own.

- **The older move is ended.** `goToTarget()` calls `begin()`, which ends it once, as overtaken. Its listing is dropped, and a late answer has the wrong number.
- **Nothing piles up.** At most 8 looks for photos hang at a time; a further one is asked only when one of them has answered. One folder job waits, and a new one replaces it. At most 3 that hang are passed. The button does nothing while the photo is being read.
- **F5 still reads the tab's own photo again.** On the way, `goToTarget()` opens it. Once the tab has arrived, the code is the same as before. A photo that is gone leads to its folder, by the drive's answer.
- **Steps work in every order.** If the drive, the listing or the decoder answers first, each ends in `photoAnswered()`, and a remembered Next is taken once the folder is listed. If the photo fails first, the move stays open and Next is still remembered. If the photo is gone, Next is dropped and the folder opens. If that fails too, the tab says that it is unavailable, with Retry.

**Note 2.** In the Grid and Both views the message shows when the status bar is hidden, leaves the message out or cuts it short, and not otherwise. The empty state, which also holds it back, exists only in the Photo view. A renderer failure comes first and keeps its place over the preview. One rare gap, not blocking: with the status bar docked at the left or right in a low window, its text can be scrolled out of sight while it counts as shown.

**The four faults** can fail for the right reason:

| Fault | Fails at |
| --- | --- |
| U | After "Try again" no move is open. The test stops there, one step before the dead Skip itself. |
| X | After F5 nothing waits for the tab's folder any more. |
| V | Without bars there is no message at all. |
| W | In the wide grid the bar and the message say it at the same time. |
