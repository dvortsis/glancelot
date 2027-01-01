# E4 review: structured recovery (F061, NAV-08)

- **Pull request:** #159, `claude/e4-recovery`
- **Reviewed:** `git diff 07f691a4e9c0ef6ba869a141d84db09a093d46e9 8db99fd4b98640c4a8cd4c4e7622992d1a437f60`
- **How:** by reading only, by a fresh reviewer. Nothing was compiled or run. The base (D2) is not part of this review.
- **Verdict: CHANGES REQUIRED**

The design holds: one thread for each question to a drive, a late folder job that is recognised by its run number, facts in C++ and words in QML. The six points below are about what happens around it. Each fix is small.

## Blocking

### 1. After a Back that doesn't arrive, the history stands in the wrong folder

`src/app/folder_history.cpp:73` (`arrive()`) and `:169` (`recordVisit()`); `app/main.cpp:295` (the `navigationRequested` handler); `src/app/viewer_controller.cpp:343` (`noteUserMove()`).

`arrive()` moves the history at once and keeps the old order in `before`. Only a visit of a *third* folder brings that order back. `recordVisit()` of the folder that is still shown updates `before` and returns. So the history stays at the target when

- the folder can't be opened after all,
- the person cancels it (Esc in the path field), or
- the person goes on with Next, or with a photo of the same folder, while `look()` is still waiting: `noteUserMove()` calls `recovery.forget()`, and nobody tells the history.

Example: visits B, then C, with C on screen. Back to B fails: its share doesn't answer within the second, and then the listing fails. Now `backStack` is empty, so Back is disabled and B can't be tried again. Forward is enabled and "goes to" C, which is on screen, at the photo that was open when Back was pressed. With A, B and C, the next Back goes to A and passes B over. The handoff says that the order goes back to where the view is; it does so only after another folder is visited.

The same gap the other way round: a question that `go()` has asked isn't dropped when the person does something newer. `recordVisit()` of the same folder returns before `stopAsking()`, and a folder that is still being listed isn't recorded at all. So Back, then Next or a click on another folder within the second, and the older Back still takes the view away.

Wanted: the history learns that a move ended without arriving (failed, cancelled or overtaken) and restores `before`; a newer move of the person ends the question. Tests with the viewer and the history joined as in `app/main.cpp`. So far no test joins them.

### 2. The photo that opens by itself takes the view from somebody who has gone on

`src/app/viewer_controller.cpp:1227`, `followFolder()`, the branch `reach==Reach::Well&&failure.lost`.

It calls `q->open(path)` without asking whether something else is under way. `reconcileObservation()`, called just before it, has that check (`navigationBusy`, `pendingNavigation`, `navigationIntents`).

Example: a photo failed because its share is away. The person clicks another folder in the tree. That folder is still being listed (`path` is still the failed photo, `loading` is false) when the watcher sees the share again. `open()` clears `directoryPending`, raises `generation` and replaces the job. The result for the clicked folder is dropped, and the old photo comes back. It is most likely when the clicked folder is on the same share, because both wait for the same moment. A queued Next is lost the same way.

Wanted: skip it while `directoryPending`, a navigation, a queued step or a question of Back is open. `failure.lost` stays set, so a later look of the watcher can still do it. A test that holds the listing of the other folder.

### 3. Back to a slow drive says nothing while a photo is on screen

`src/app/viewer_controller.cpp:1213`: `tellRecovery()` sets `askedFolder` for a pending folder only when `path.isEmpty()`. `navigateDirectory()` doesn't change `status`, and the toast shows for `viewer.loading` only. "Opening folder…" stands in the folder panel, which may be closed.

So in photo view, the usual case, Back to a drive that is slow shows nothing at all: one second in the history, 600 ms in `look()`, then the listing until the system gives up. Before, the window froze; now it looks as if the key did nothing, and each further press is counted as one more folder. The comments in `app/main.cpp` and `folder_history.cpp` and the handoff all say that the view says that it waits.

Wanted: after `kPatienceMs`, say over the photo which folder is being waited for.

### 4. Back to a drive that needs a moment loses the remembered photo

`app/main.cpp:295` and `src/app/recovery_ux.cpp:13`: when `look()` gives up after 600 ms, `go(false)` calls `navigateDirectory(directory)`. That opens the *first* photo of the folder, and `recordVisit()` then writes it over the remembered one. An external hard disk that has to spin up takes several seconds, so Back from there lands on photo 1 instead of photo 400, and the place is gone for good. Before, the window froze, but the place was right.

"No answer yet" and "the photo is gone" need different ends. `goToTarget()` has the answer already: open the photo at once, and go to the folder only when the drive has said that the photo isn't there.

### 5. A folder that may not be read is blamed on the drive, for tabs and after Retry

`folderDenied` is set only by the job in `restoreWindow()` (`src/app/viewer_controller.cpp:2318`). `navigateDirectory()` (`:2845`) knows the error (`std::errc::permission_denied`) and drops it, so `showUnavailable(QString(), false)` follows.

- A tab whose folder lost its permissions says "Reconnect the drive or network share, then retry."
- The last folder says "isn't allowed to read this folder" at the start, and after one press of Retry it says "Reconnect the drive" instead.

The handoff promises the hint about permissions for both. Wanted: take `folderDenied` from the error in `navigateDirectory()`, and a test for Retry (it can skip where the system doesn't refuse, such as for root).

### 6. At the last photo of a stick's top folder, the folder is probably called lost

`src/app/viewer_controller.cpp:2210`: `navigate()` takes `folderStamp(folder)==0&&folderStamp(parent)==0` for "can't be reached". The stamp is the time of the last change, and 0 also means that there is none. The top folder of a FAT volume has no directory entry and so no times, and the parent of `E:\` is `E:\`. So Next at the last photo in the top folder of a USB stick or card would say "Glancelot can't reach this folder. Check that its drive …", with the notice over the photo until the watcher's next look.

This was concluded from the code and from how FAT works; it was not tried. Subfolders such as `DCIM` have times and aren't affected. Wanted: ask whether the folder can be reached (an error code), not for its time. That is right whatever Windows answers here.

## Not blocking

1. **Two quick presses of Back.** If the first target has no remembered photo, its listing can land after the history has moved on to the second. `recordVisit()` takes it for a third folder: it restores the old order, adds the folder again and clears Forward.
2. **`RecoveryUx` has one place for two questions.** If Back is asked while `tabLook` is still set, the decode of the tab's photo calls `recovery.settle(true)` and so answers Back's question with "there". A photo that is gone then opens as an error instead of its folder. Clear `tabLook` when Back asks, or let `settle()` name the question.
3. **The lost folder is said twice.** Next at the end of a lost folder sets a status that isn't `directoryError`, so the toast stands beside the notice with nearly the same words. Both are alerts for a screen reader. `onCanvas` should cover it.
4. **Flicker on a tab switch.** `directoryPending` is now true on every switch until the drive or the decoder answers. The folder panel shows its "Opening folder…" line for that moment and moves the list, and the Both view can show "Loading folder…". A short delay, or a flag of its own for `tabLook`, avoids it.
5. **`skipStep()` with a filter** goes through the folder on the GUI thread at every `stateChanged` while an error shows, and makes a string of each name until one matches. In a very large folder with a narrow filter that can be felt. Keep the result until the order, the row or the filter changes.
6. **Layout test.** `fitsEveryThemeAndSize` covers the empty folder and the failed photo. The unavailable folder (title, path, two buttons, hint) and the notice about a lost folder are not measured at 540x360 with 200 percent text. They are the fullest ones.
7. **`theStartNeverWaitsForTheDrive`, the late answer.** After `hold.release()` nothing waits until the held job has come back, so the last check can pass before there is a late answer. Wait for `inside == 0` and for the event loop first.
8. **The same test, 50 ms.** The longest gap includes drawing the window in software. On a busy machine that can be over 50 ms without any drive. The acceptance asks for this limit, so treat it as a budget test, or count only the time around the restore.
9. **Space on the buttons of the empty state.** `emptyStateAction` and `emptyStateOpen` (`ui/Main.qml:1518` and `:1533`) have no `Keys.onShortcutOverride`, which the buttons in `RecoveryState.qml:44` do have. Space is bound to "Play or pause animation" on the canvas, so that shortcut may take the key from a focused Retry or "Open a photo". This follows from reading. The first button had it before; the second is new. Give both the same handler, and test Space.
10. **`folderHistoryStepsOnceOnEveryRoute`** (`tests/command_routing_tests.cpp:169`) waits 50 ms for a second request. The answer now comes from a thread, and a second press during the question is only counted, so a doubled step can arrive after the 50 ms. The test still passes for a right program, but it may miss the fault that it is there for. Check where the history stands once it has come to rest.
11. **Next while the start still waits for the last folder.** `noteUserMove()` sets `settleAny`, so a restore that then fails isn't shown as unavailable: the welcome content appears, without Retry. The saved place is kept.
12. **The rider** (an empty folder shows its name) is built, and the queue row still says that the lead hasn't decided it.

## Checked and found right

- **Drive questions on the GUI thread.** Followed: start, tab switch and close, Back and Forward, a dropped or opened path, Try again, Next and Previous, grid, folder tree, favourites, metadata, animation. What is left is the kind of storage (`isPrefetchPermitted`, `effectiveStorageType`, and the admission of a decode), which belongs to E1B. The path functions that are still called there work on text.
- **Threads.** A question owns only copies. Its answer goes to a receiver that may be gone. At most 8 hang for the photo look and 8 for the history, and 3 folder jobs are passed. They use no shared pool. Closing waits for none of the looks.
- **A passed folder job** is dropped by its run number before its result is read, and the thread count of the pool goes back. The look for the next photo in front of it is counted apart.
- **Saved places.** An unavailable last folder or tab keeps its stored place: `showUnavailable()` doesn't mark the position as changed, also at exit during a question that hangs.
- **Keyboard.** The new buttons ignore a held key. Those in `RecoveryState.qml` take Space and Return before the window's shortcuts (for the empty state, see 9 above). The keys go back to the photo when a button goes away.
- **Texts.** Plain, short, with what to do next. The pseudo-locale has the new ones.
- **Names.** The ids from `formatItemOf` match the rows of the capability model for every listed extension. No name that Windows defines as a macro was found.
- **Files outside the grant** are listed and justified in the handoff.

## Unverified

- Compilation, all tests and the fault rows, on both systems.
- `ViewerController::Private` now has a member `recovery` beside the namespace `recovery`, which the same class uses as `recovery::Session`. The language allows it, because objects are ignored in front of `::`. Build it with MSVC early.
- A real share, an unplugged drive, a sleeping hard disk, a FAT stick and a screen reader.
