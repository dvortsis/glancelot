# C2A review, second round

**Verdict: CHANGES REQUIRED** (one blocking point)

| | |
|---|---|
| Pull request | 134, `claude/c2a` |
| Reviewed head | `903546d4bbd74c4de15cd895ccdd3fbaa4be6280` |
| Scope | `git diff 710584af 903546d4`: 11 files, +923 −148. The controller and `SidecarService` were read in full, to follow a mark from the key to the file |
| First review | `C2A-REVIEW.md` on `claude/review-c2a` (`ff9ba0eb`), at `710584af` |
| Method | reading only, with Qt 6.8.3's source and Microsoft's documentation for the end of a session. Nothing was built, run or measured |

The three blocking points of the first review are solved, and the portions are sound: no way was found to lose a mark without a word, to let an older one win, or to have a write end half-applied. What is left is the end of a Windows session.

## Blocking

### 1. After a sign-out that the person cancels, the window takes no input and doesn't answer a close until every mark is written

The handoff says that the app "still waits, with a window that can be used", and that it can be closed. Two things in the code contradict that.

**Mouse and keys are switched off.** `finishForSessionEnd()` runs its event loop inside `commitDataRequest` (`src/app/culling_controller.cpp:867-911`). Qt's documentation of that signal says that no user interaction is possible unless the session manager is asked for it. On Windows, Qt calls `blocksInteraction()` before the signal. From then on it drops mouse, wheel, key and menu messages for all windows of the app, until `allowsInteraction()` is called or `WM_ENDSESSION` arrives (`qwindowscontext.cpp`, `qwindowssessionmanager.cpp`). The connection drops the `QSessionManager&`, and nothing in the app calls `allowsInteraction()`. The system can't be relied on to end this: the app hasn't answered `WM_QUERYENDSESSION` yet, and Microsoft describes `WM_ENDSESSION` as what follows that answer.

**A close does nothing while the drive works.** `ask()` in `ui/SavingMarks.qml:44` returns when `sessionEnding && !stalled`. `sessionEnding` stays true until all marks are written, and each portion takes `stalled` back. The close isn't forgotten either: `waiting` stays true, so every later close is silent too (`mayClose()`, line 24), and when the last mark is written the window closes by itself, many minutes after the person gave up on it.

Scenario: 20,000 selected photos get 3 stars. At the 79 ms for one write in C1B's handoff, that is up to 26 minutes. The person signs out, reads "Saving your marks…" on Windows' screen and cancels. Glancelot is back on the screen, and for the rest of that time no key, click or wheel does anything. The system's close button gets through, because it arrives as a close event, but the window neither closes nor says why. Alt+F4 doesn't work, and neither does the app's own close button, in frameless mode or full screen. If the drive does stall, the dialog opens, and its two buttons can't be pressed.

`710584af` had the same gap, and the first review missed it. This change says that the case is solved, and takes away the limit that ended the wait for a stalled drive. The tests can't show it: they run offscreen, call `close()` directly, and `theEndOfTheSessionWaitsWithoutAsking` expects the silence.

Needed:

- On Windows, ask the manager for interaction before the loop begins.
- A close that the person asks for gets the dialog within its usual second, also while `sessionEnding` is true. A close from before the session began to end can stay silent, but the next one has to bring the dialog although `waiting` is true already. Removing the early return in `ask()` isn't enough for that.
- A test for the second one. The first one needs a look on the Windows machine: mark many photos, sign out, cancel, then use the window.

**Look at a second sign-out with the same fix.** While the first wait runs, Qt answers another `WM_QUERYENDSESSION` by itself with "yes", without the signal (`isActive()`), and `finishForSessionEnd()` would return at once anyway (`sessionEnding`). If Windows accepts that answer, the marks that still wait get the five seconds of `finishQueue()` and the rest is lost, although the handoff promises that only the person ends the wait. Whether the registered reason still holds Windows up then can't be told from reading. If it can't be solved simply, the handoff has to name it as a limit.

## Not blocking

1. **60 s is 300 ms for each photo of a portion.** The earlier formula gave about 120 s for 200 photos. A healthy network drive that is slower than that is called "very slow or isn't answering" in every portion, with "Close anyway" as the main button, and a second close goes through. That is the kind of drive this change is for. Smaller portions, or 60 s plus some time for each photo of the largest one that is open, would solve it.
2. **A folder that can't be read isn't a reason to give up** (`culling_controller.cpp:703`: only `WorkerFailed` and `Unrecorded`). If a network folder is gone and each listing fails after some seconds, 20,000 photos are 100 such waits, and each counts as progress, so the dialog never says that the drive is gone. Before, it was one listing. A folder that couldn't be listed could end the command too. `Unreadable` alone must not: single photos get it as well, as when the stars of an online-only photo can't be read for a rejection, and the photos behind them may be fine.
3. **The app's own rename, move or delete while a mark waits.** Nothing tells the controller. The photo's old path comes back as `Missing`, so a renamed photo loses its mark and a deleted one leaves a notice that stays. Only if another photo takes the old name in the meantime does that one get the mark. All of this was so when the service held the whole selection. Now the controller holds most of it, so it could drop or move what waits when the viewer hears of the change. C2B makes it likelier: reject many, then delete them.
4. **A RAW file and its JPEG in different portions**, as always when sorted by type. Rejecting both keeps the stars that are only inside one of them if the service sees both in one write. In two, the RAW file's rejection is written without stars, and the JPEG's portion then finds nothing to change. Rare; keeping photos with one sidecar together would avoid it.
5. **The journal's history in the handoff is out of date.** It says that the last 200 operations are kept and that a mark on more than 40,000 photos pushes out all older ones. The code keeps 1,000 sidecar writes, counted apart (`operation_journal.cpp:283`, `kSidecarWritesPerOther`). The same goes for PR 148 and PR 154. Please correct it, because someone may plan with it.
6. **Each portion that ends has the restart report read the journal again** (`app/main.cpp:286`). That is off the UI thread and joined when one waits, but it was once for a selection and is now once for 200 photos. Measure it together with PR 148.
7. **`twentyThousandSelectedPhotos` doesn't measure what its comment says.** Without a journal the first portion gives up the rest, so it sees three portions and one large walk, not about 100 that succeed with the grid on screen. `culling_ui` may also take 420 s now, where a new UI program should stay under about 200 s. Please put its real time into the handoff. If it is over that, the 20,000 files are the first thing to move out.
8. **A notice can be out of date.** When 3 stars fail and the 4 that was pressed after it is saved, "The mark for … wasn't saved" still stands. With portions, that can be up to 600 photos.

## The questions of this round

- **Order and loss.** The controller's queue is first in, first out, and the service never has more than three portions or 600 single marks. The same selection again changes a waiting portion only when nothing newer is behind it. What had gone already follows once more at the end, and a RAW file and a JPEG in different portions end with the newer mark. Marks go by path, so a change of folder, tab or order doesn't move them. What waits stays known when the folder is left.
- **Shown and saved.** `saving` and the number in the dialog include what waits in the controller. A portion that fails shows what the photos had before, and is named in the notice. Nothing else in the window claims that a mark is saved.
- **Another program's change** to a sidecar that still waits is read just before the write, as before: other fields stay, and the mark itself wins.
- **Closing.** "Close anyway" gives the service its five seconds. What waits in the controller isn't handed over then. At 79 ms for each photo that changes nothing, and the dialog has said how many may be lost. A second close works. No way was found for the process to stay without a window: closing the last window ends the nested loop as well. Without open marks a sign-out isn't held.
- **A critical shutdown, or "go on anyway"**, waits for nothing, as the handoff says. What isn't written is lost, and the next start settles the write that was running. This wasn't seen running.
- **Photos that are only online** aren't fetched. A rejection that would need their stars is refused with its own advice.
- **100,000 photos.** One command takes at most 50,000 and refuses more as a whole, with a notice. The 100,000 are for what waits in the controller, and a command that finds no room is refused as a whole too.
- **Nothing finished for 60 s.** Each write that ends resets it, except one where the helper gave up on every photo. A mark that is added doesn't reset it. Timers and deadlines use the monotonic clock, so a change of the time has no effect. After the computer slept, the text can be there until the next write ends.
- **Giving up the rest.** Only that command's waiting portions are taken back. Each photo counts once and the notices join. Portions that the service has already each fail by themselves, and the next mark goes in behind them.
- **Cost on the UI thread.** Each command and each portion is walked once, with one `marksChanged` for each. Repeated searches go over portions, not photos. No signal goes out for each photo.
- **The journal's history.** A mark on 50,000 photos makes 250 operations. They push out neither copies, moves and deletions nor interrupted operations and those that hold a file. The report and the window for kept files read all operations, not only the last 200.
- **Removed tests.** `aMarkThatFindsRoomForSomePhotosSaysWhich` is replaced by the refusal as a whole. Of `aLargeSelectionDoesntHideADriveThatIsGone`, the limit that grew with the selection is gone on purpose, and the new portion tests hold the rest. That the end of a session stops waiting for a stalled drive is also gone on purpose.

## The first review's blocking points

1. **Keys in the folder tree: solved.** `scopeAllows()` keeps the marks and "next unreviewed" out of the tree and the favorites. The test has rows for both, for the address and for the name filter, beside the photo and the grid.
2. **`theNextUnreviewed` on Windows: solved** with `QFileInfo::fileName()`.
3. **Several lost marks: solved.** The notice stays, later failures join it, and each photo counts once. After it is closed the count begins again.

Also read, and nothing found: the two sign buttons and where the keyboard goes when one disappears, and `reconcileObservation()`. The photo's two revisions there come from the same probe, so a mark alone doesn't reopen the photo.

No compile error was found. New deadlines are 15 s or more, and there are no fixed sleeps. `git merge-tree` shows no conflict with `main`, PR 148 or PR 154.

## Unverified

- Everything on Windows: compiling, the end of a session, and whether `WM_ENDSESSION` can reach a window that is still inside `WM_QUERYENDSESSION`. Point 1 rests on Qt's source and the documentation.
- The queued runs of this head, the joined fault patch, and all times, above all with 20,000 photos.
- The end of a session under a Linux desktop.
