# C2A review, third round

**Verdict: CHANGES REQUIRED** (two blocking points, both small)

| | |
|---|---|
| Pull request | 134, `claude/c2a` |
| Reviewed head | `296b6c05d250e83f1fc0ef3327d126b82718eef2` |
| Scope | `git diff 903546d4 296b6c05`: 15 files, +827 −478. The controller was read in full, and `SidecarService` where the controller depends on it |
| Earlier reviews | `C2A-REVIEW.md` at `710584af`, `C2A-REVIEW-R2.md` at `903546d4` |
| Method | Reading only, with the source of Qt 6.8.3 and Microsoft's pages on `WM_QUERYENDSESSION`, `WM_ENDSESSION`, `ShutdownBlockReasonCreate` and the shutdown changes since Vista. Nothing was built, run or measured |

The blocking point of the second review is solved: after a no, Qt never learns of the question, so nothing switches the mouse and the keys off. The portions are sound.

## Blocking

### 1. Stars and then P, pressed quickly, write zero stars on a photo that is rejected on the inside

`mark()`, `src/app/culling_controller.cpp:1145` and `1152-1154`. For a pick, or for U, on a photo whose only rejection is inside the file, the controller adds "0 stars", so that the rejection doesn't show through. It decides that by `photo.hasStars`, which changes only when a write has ended. Stars that still wait aren't looked at.

Scenario: a JPEG has Rating −1 inside and no sidecar. The person presses 3, then P. The 3 is still waiting: for a fraction of a second normally, and for minutes behind a large selection. `overrules` is true, so the second edit is "pick, 0 stars". `combined()` lets the 0 win, in the controller and in the service, and the sidecar gets a pick with 0 stars. The stars disappear from the bar, but nothing says so. If the 3 is through before the P, all is well.

It has a second effect, new in this diff. If the 3 **failed**, the P that is saved has the stars bit in `Sent::fields` because of the added 0. `makeUpFor()` then takes the 3 stars off the notice, although they were never saved.

The first part was there at `903546d4` already, and the second review missed it.

Needed:

- Add the 0 only when no stars are waiting for the photo (`pendingEdit(photo.path)`). One case then needs a look: the waiting 3 fails in a write of its own, and the P is saved without stars. The rejection inside the photo must not come back in the grid then.
- Don't count the added 0 as a mark of the person's in `fields`.
- A test for each: 3 and P without an event in between gives 3 stars and a pick in the file; and a lost 3 stays in the notice after a saved P.

### 2. A mark that fails while Windows shows its sign-out screen can be lost without the person hearing of it

When the last write ends with a failure, `reportFailures()` tells it, and `followSaving()` then sets `saving` to false and removes the block reason (`culling_controller.cpp:879-887`, `934-939`). From then on `holdSessionEnd()` says yes. The notice is in Glancelot's window, behind Windows' full screen.

Scenario: 1,500 photos are being marked, and the person signs out and waits at "Saving your marks…", as the runbook asks. One sidecar is write-protected, or the network drive goes away. The reason disappears. If Windows then goes on by itself, the session ends. If it waits, the person sees that Glancelot has nothing left to save and signs out. Either way the marks are gone and nobody was told. At the next start nothing says it either.

Closing the window handles the same case on purpose: after a failure it stays open, and only the next close goes through (`wentWrong` in `ui/SavingMarks.qml`). The handoff doesn't name the gap at sign-out as a limit.

What Windows does once the reason is gone isn't documented, so how often this happens is unknown. That it can happen follows from the code.

Needed: if marks failed after a question was answered with no, keep the answer no, with a reason that says it, such as "Some marks couldn't be saved", until the person has closed the notice or the marks were made up for. A sign-out with nothing open, or with a notice from before the sign-out, must still not be held. If the lead decides otherwise, the handoff has to name it under "What can't be reached". A test can do it with `systemIsToldNo()` and the fault hook.

## Not blocking

1. **A notice can name a photo that needs nothing more.** `makeUpFor()` compares the kind of mark and the photo's own path.
   - A rejection fails, then 3 stars are saved. Stars end a rejection, but the notice still says that the mark wasn't saved.
   - 3 stars fail for a RAW file and its JPEG, then one of the two is marked again. Both share the sidecar, so both have the stars, and the notice still names the other one.

   Both err on the safe side.
2. **The window can stay open without a reason.** The person closes it, a failure is told, and a later mark makes up for it. The notice goes, but `wentWrong` stays true, so the window neither closes nor says why. The next close works.
3. **`probe()` should list the folder as the helper does.** It uses the plain path (`culling_controller.cpp:773`), while the helper goes through `systemPath()`. For a folder with a very long path, or whose name ends in a dot or a space, the check can fail although the helper can list it. Then a portion of unreadable sidecars ends the whole command. The person is told.
4. **While the check runs, marks for other folders wait too.** `probing` holds everything back, and the check shares two threads with the reading of headers. On a network drive that hangs, marks for a healthy drive wait with it. Nothing is lost without a word: after 60 s the dialog says that the drive isn't answering.
5. **`culling_large_ui` and time.**
   - `longestWait()` allows 360 s, but CTest ends the program after 300 s, so a slow run ends without the test's own message.
   - The program makes and deletes about 39,000 files and writes 600 sidecars. At the 79 ms of C1B's handoff the writes alone take about 47 s. New UI programs should stay under about 200 s.
   - The limits of 5 s are wall-clock times. They are wide, but they do depend on the machine.

   Put the real time on the Windows machine into the handoff, and use fewer files if it is too long.
6. **The branch for `ENDSESSION_CRITICAL` has no test.** One more call in `systemIsToldNo()` with that bit, expecting that the filter lets it through, would hold it.
7. **The handoff says too much about "anyway".** It lists "'Anyway' comes as a question with `ENDSESSION_CRITICAL`" under what Microsoft documents. The pages say only that this flag means a forced shutdown. It belongs under "Not documented".
8. **Runbook, check 9.** A person who isn't a developer can follow it, with two gaps:
   - On current Windows 11, "Sign out" can be behind the "…" button after selecting the name.
   - Only step 9 says that a fast computer may be done first. The same can happen at steps 4 and 6, where the person is then signed out without seeing the screen and would record a fail. Say there that it's fine, and to repeat the check with more photos.

## The questions of this round

### 1. The end of a session

- **Where the filter sits.** Qt calls the application's native filters before its own handling of `WM_QUERYENDSESSION` (`qwindowscontext.cpp`, `windowsProc()`). With a no, `setActive()` and `blocksInteraction()` never run.
- **Query, then end FALSE.** Qt only clears what was never set. The window works all the time.
- **Query, then end TRUE.** Qt sends `aboutToQuit`, and the service writes for up to five seconds.
- **Critical.** The filter leaves it to Qt, which says yes.
- **Two queries, or a query without an end.** Each is answered by itself, and nothing stays behind. After a yes, Qt's own rule applies: a program that said yes gets `WM_ENDSESSION`, as Microsoft documents.
- **Several windows.** The answer doesn't depend on the window, so Qt's hidden ones say the same. If the last mark is saved between two windows' questions, the second one goes to Qt as a yes. By the documentation `WM_ENDSESSION` then follows.
- **The window with the reason.** It is the main window. Detached panes and the reference window have it as their transient parent and are passed over. Nothing was found that destroys the main window's handle while marks are open and the app goes on. The reason text is far below Windows' limit, and the calls come from the thread that owns the window.
- **Other filters.** The one in `system_contrast.hpp` always returns false. This filter is a member of the controller's private part, and its destructor takes it out of the dispatcher.
- **Nothing open.** Then a sign-out isn't held. `saving` can outlast the last write by about a quarter of a second, until a failure is told. See blocking point 2 for what comes after that.

### 2. Portions

- **Order and loss.** First in, first out. The same selection again changes what waits, and what has gone follows once more. Apart from blocking point 1, no way was found to lose, double or overtake a mark, or to show one as saved that isn't.
- **RAW and JPEG.** Photos with one stem stand together, and a portion is made longer rather than cut between them. The one exception is named in the handoff.
- **The check of a folder.** It runs on a worker. A late answer does nothing once the controller is gone. If the folder is back by then, the command goes on and only the portions that failed are told.
- **Numbers.** 20 photos first, then between 10 and 200, at most doubled each time. At up to three seconds a photo, something ends within 60 s. If a fast drive becomes slow in the middle of 200 photos, the text can show until that portion ends, and then it goes.

### 3. The notice

Apart from blocking point 1 and point 1 above, a notice names the photos that are still not saved, and goes with the last one. `restateNotice()` changes only the group that it is given. Kept notices, those with a button and other joined ones stay as they are. When a notice goes that has the keyboard, the keyboard returns to the photos through the existing `onVisibleChanged`.

### 4. The tests

- The split lost nothing: the helpers moved unchanged, and the old large test is there with its checks. `aDriveThatDoesntAnswerDoesntTrapTheWindow` went with the code that it tested, and `theEndOfTheSessionIsPutOff` has the close during a sign-out.
- The sizes expected by `portionsFollowTheSpeed` were worked out by hand for both rows. They follow from the order of events and not from the clock.
- Each new test can fail for the reason in the handoff's table. The two in `culling_large_ui` mainly measure.
- There are no fixed sleeps, and the deadlines are 15 s or more.

### 5. The runbook

See point 8.

No compile error was found, also not in the code for Windows, and nothing is left of the names that were removed. `git merge-tree` shows no conflict with `main`.

## Unverified

- Everything on Windows: compiling, what its screen shows, whether it goes on once the reason is gone, and how it asks after "Sign out anyway".
- The queued runs of this head, the joined fault patch, and all times.
- The end of a session under a Linux desktop.

# The fixes, `296b6c05..4c7e80f3`

**Verdict: CHANGES REQUIRED** (one blocking point, small)

| | |
|---|---|
| Reviewed head | `4c7e80f3ca21393c2fa7eb9b5b3ef2ea5cea661d` |
| Scope | `git diff 296b6c05 4c7e80f3`: 12 files, +354 −92. By the same reader, reading only |

Both blocking points from above are solved for a single photo. The first one is still open for a RAW file and its JPEG.

## Blocking

### A pick or U on one half of a pair can overwrite the stars that are waiting for the other half

`mark()`, `src/app/culling_controller.cpp:1208-1212`. The stars that go along come from `pendingEdit(photo.path)`, which knows only this photo's own marks. A RAW file and its JPEG share `IMG.xmp`, so what waits for the other half goes to the same file.

- **Scenario 1.** `IMG.CR2` has no sidecar, and `IMG.jpg` has Rating −1 inside. The person presses 3 on the RAW file, goes to the JPEG and presses P, or selects both and presses P, before the 3 is written and the JPEG has been read again. Nothing waits for the JPEG itself, so its pick brings a 0. The RAW file's 3 is written first and the 0 over it. Both photos end with a pick and 0 stars, and nothing says so.
- **Scenario 2, new with this fix.** 3 on the JPEG, 5 on the RAW file, P on the JPEG, all of them waiting. The pick brings the JPEG's older 3, and it lands over the 5.

It needs a JPEG that is rejected on the inside, its RAW file without a sidecar, and quick keys, so it is rare. Behind a large selection "quick" can be minutes.

Needed: for such a photo, look at what waits for every photo that shares its stem (`listing->stems`), and take the stars that were asked for last. A test with a pair for each scenario. With the writes held, the file must end with the stars that were pressed last, and the pick.

## Not blocking

1. **The window can still stay open without a reason, for a pair.** The window waits to close, a mark for both halves fails, and a later one is saved for one half only. The other half is made up for when its sidecars have been read, a moment after saving has ended. `SavingMarks` decides before that, so the window stays open and the notice then goes. The next close works.
2. **A lost "0" stays in the notice.** If 0 fails on its own and the pick that carried it is saved, the file says 0 and the notice still names the photo. It errs on the safe side.
3. **Changing the reason.** `giveReason()` calls `ShutdownBlockReasonCreate` again on the same window, and takes the old reason away only if that fails. Microsoft's page doesn't say whether a second call replaces the text. Always removing the old one first would settle it. Otherwise step 7 of the runbook has to show it.

## What was looked for

- **Single photos and selections, any order of 0 to 5, P, X, U and labels.** Followed through the controller's queue, the service's joining and the edit of the file, for photos with and without a rejection inside. 3 P, 3 X P, 3 U, 3 X U, P 3, X 3, 3 0 P and 3 P 5 end as the last keys say, whether they are joined or written one by one. Labels don't touch the rest. A selection whose photos wait for different stars becomes one command for each number, and the order between commands stays.
- **Kinds.** What a command asks for is what the notice names when it fails. What it makes up for is right in each pair of marks: stars, a pick and U make up for a lost rejection, a rejection makes up for a lost pick or U and not for stars, and the added 0 makes up for no stars. Only an older mark is made up for.
- **The other half of a pair.** It is made up for only if it has been read after the write and all of its sidecars were in that write. A newer mark that was lost stays.
- **A sign-out that stays held up.** No way was found. `putOff` ends with the closing of the notice, with the last lost mark that is made up for, when saving ends without a loss, and when the app quits. A notice that goes because nothing is left needs no callback, because `makeUpFor()` has looked already. One that is joined, restated or covered by a short text keeps its callback. A change of tab or folder touches neither the notice nor the list. A loss from before the question holds nothing up.
- **The callback.** It comes once for each closing by the person, after the notice has gone, with the last id that the notice has. Notices of other kinds and those of `RenameFlow` have none and behave as before.
- **A notice that vanishes too early.** None was found.
- **Closing.** Apart from point 1, the condition in `SavingMarks.qml` is right. If the person closes the notice while the window waits, the window closes when saving ends.
- **The tests.** Each row of `whatMakesUpForALostMark`, `aPickKeepsTheStarsThatWait` and `lostMarksAreToldBeforeTheSessionEnds` tests what it names. In "the other half has a sidecar of its own too" the wait can end with an earlier answer, so that row could pass too early, but it can't fail wrongly. Waits are 15 s or more, and there are no fixed sleeps. `culling_large_ui` now stays below CTest's limit with its own waits.
- **The other points from above** are done, in the code, the handoff and the runbook.

No compile error was found, and `git merge-tree` shows no conflict with `main`. Unverified as before: everything on Windows, and all runs of this head.
