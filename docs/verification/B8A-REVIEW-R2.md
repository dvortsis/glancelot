# B8A: second review of both parts (PR 164 and PR 165)

| Part | Head | Reviewed diff | Verdict |
|---|---|---|---|
| 1. Files open in the running window (PR 164) | `216b4db0e5aceeddd06ccfd1179b505ae8c1c901` (code `7c2ba42b100a4fa17f25554e47c9f6cc823a632d`) | from `4ab3efdfa8e28a183e058832868e93d26a83ccbe` | **CHANGES REQUIRED** (B7, one small point) |
| 2. The entry in the file manager (PR 165) | `d628d5ef6a57bb249a8654d71da3506aef876a49` (code `5e561ab775607f69a1cd3f6813aad230e989ebc0`) | from `0451b92857169c590e9d066c34021b3951686dee` | **APPROVED** for its own changes; lands after part 1 |

New reviewer, who worked on no part of the packet. By reading only: nothing was compiled, run or registered. The first review is `docs/verification/B8A-REVIEW.md` on `claude/review-b8a-r1`. The lead's decisions (the window used last, a notice for photos from other folders, `MultiSelectModel=Player`, the sentence for Linux, 10 s for a window that is starting) were not reviewed.

All blocking points of the first review are answered: B1, B2 (by the lead's decision), B3, B4 and B5. B6 is answered except for the narrow case in N14. N1 to N5, N7, N8 and N10 to N13 are answered too; N6 and N9 are in the handoff as known limits.

## Blocking

### B7 (part 1). Two new tests race with the listening thread

`src/app/instance_router.cpp`, `receive()`, the `settled` branch; `tests/single_instance_tests.cpp`, `theOthersOfAnOpeningDontWaitForTheInterface` and `withTheSettingASelectionStaysTogetherAfterTheStart`.

For a file of an opening that is already taken, `receive()` gives up the mutex, writes "taken", takes the mutex again and only then puts the files into `waiting`. `handOver()` returns as soon as the sender has read that byte. Both tests call `take()` on the next line and compare `more` at once. If the listening thread is interrupted between its write and its `push_back`, `more` is still empty and the test fails. Nothing is wrong in the app then, because `tell()` comes after the `push_back`.

It will be rare, but it is a failure by chance in a test that the serial gate runs.

Either of these fixes it:

- Keep the mutex during the write. It is one byte on a line that is otherwise empty, and it has a limit of 50 ms (`kByteMs`). Then "taken" is never said before the files are in the list for `take()`, and the `unlock`/`lock` pair goes away. I prefer this one.
- Collect `more` in the tests until it has come, with a deadline, as `filesFromOtherFoldersAreCounted` does.

The fix is mechanical, so I can confirm it.

## Not blocking

**Part 1**

- **N14. A move of the person can still go uncounted, if an older move is under way when the folder is opened.** `m_settles` ignores every `photoOpened` until the controller has settled. That includes a photo that the person opens in the same folder meanwhile. Example: a folder on a slow drive is still being listed, the person opens another folder of that drive in Explorer, and then double-clicks a photo in the grid. The late answer then replaces that photo. It is the rule behind B6, in a much narrower case: it needs an older move still under way, a slow answer and a photo opened in the same folder, all at once. The controller sends the same signal for both moves, so B8A can't tell them apart today. That is why I don't block on it. PR 159's number for each move closes it; that should be a fixed step when both are in, not an option.
- **N15. PR 159 changes when `photoOpened` is sent.** There, the photo of a tab is announced after its move has ended. `m_settles` may be false by then, and the folder from outside would lose to a move that is older than it. Git reports no conflict between the two. Run `file_opening_ui` on the joined head, and compare the number there.
- **N16. A slideshow step counts as the person's move.** If the next photo of a slideshow comes while a slow drive is being asked about a folder, the folder isn't opened and the notice says "because you went somewhere else". Only the wait of up to 1 s is exposed.
- **N17. A request that was accepted can disappear without a notice.** A folder on a slow drive is being asked about; its sender was told "taken" and has ended. If a second request comes within that second, `open()` overwrites the first, and `answered()` drops its answer (`number != m_asked`). Nobody is told, although the header and the comment in `openPhoto()` promise it. I don't block on it, because the person's own newer request wins. But fix it together with B7: when `open()` finds `m_asking && !m_opened`, it names the old path in the same notice.
- **N18. Notices replace each other.** `say()` uses `showNotice`, which overwrites a notice that is on screen, so the count can replace "wasn't opened" one second later, or a message about a failed file operation. It also goes away by itself after about 6 s, so with a dialog open the person may never see it. `keepNotice` in the same file exists for that.
- **N19. An empty name in the notice.** For the root of a drive `QFileInfo::fileName()` is empty, and the text begins with “”.
- **N20. The row "with the times of the app" passes with any number of windows,** also with a hundred. That is meant so, and the number is in the log. Put it into the evidence, or nobody will see it grow.

- **N23. With the switch on, a refusal ends the search too early.** `handOver()` stops at `Answer::No`, and `asked += there` then also marks the windows behind it, which nobody has asked. Example: `b1` has its window; the person starts Glancelot without a file, and that window is the newer entry; `b2` of the same selection comes within 700 ms. The newer window says "starting" and refuses, the window of `b1` is never asked, and `b2` gets a window of its own. No file is lost, and it needs two starts at nearly the same time. Without the condition `answer == No` in that line the loop goes on to the next window, still within the 300 ms of `until`, and nothing changes with the switch off.

**Part 2**

- **N21. An entry that can't be read, or is empty, counts as "off".** `entry()` returns the same for "not there", "no right to read" and "0 bytes", so `add()` replaces such a file of somebody else, and `remove()` deletes it. The switch never calls `remove()` in that state, but F6 will use the same function. Telling them apart by `QFileInfo::exists` would be enough.
- **N22. The note for somebody else's entry isn't measured.** `itFitsEveryWindow` looks at the notes for an old entry only. The new text wraps like they do, so I expect no problem.

**For landing**

- PR 164 is closed. GitHub closed it when its base branch `lead/integrate-19` was deleted. It needs a new pull request against `main`.
- Against `main`, part 2 on its own branch is 3,305 changed lines by `guard`, which is over its limit of 3,000. That ends once part 1 has landed. If both land together, the body needs a `Large PR:` line.
- `git merge-tree` on January 1, 2027: no conflict with PR 159; PR 166 conflicts in `app/main.cpp`, PR 144 in `ui/SettingsDialog.qml` and the translations, PR 140 in `cmake/AnimationStreamTests.cmake`. Same as in the handoff.

## The questions of the brief

1. **`receive()` with "new window" on.** No file is lost in any order that I played through, and one selection makes one window, except in N23.
   - Slow start, second opening later than 700 ms: the first window says "starting", reads the message, sees that it doesn't belong and closes the line. The sender goes on at once, finds no newer window under the lock, and opens its own. It doesn't wait 10 s, because the listening thread answers.
   - Two files of that second opening: the first one listens, and the other finds it, in its first round (newest entry first) or in its second.
   - Fast start: the window already runs when the rest of the selection comes. It says "starting" while the opening lasts, and takes them on the listening thread.
   - The opening ends between the first look and the message: refused, so a window of its own.
   - A window that started without files takes nothing from a sender with the switch on, neither while it starts nor later.
   - Limit: more than 700 ms between two processes of one selection makes a second window. Measure that (below).
2. **`take()` and the answer on the listening thread.** `opening` and the two clocks are changed only by that thread while it runs, `opened` only by the interface, all under the mutex. "Taken" without the interface is said only for an opening that the interface has accepted. What is promised and then not opened:
   - Files of the same opening: never opened, by design. Those from other folders are counted, also with a dialog open (but N18).
   - The window closes within that time: the files are dropped with the window that showed their selection. I accept that. Everything that has no answer yet keeps its sender.
   - Loading fails: the window shows the reason.
   - The person goes on, or a second request comes: notice, or none (N17).
3. **`OpenRequests`.** A photo can't lose: `open()` takes its number and opens it in the same call. Only a path that isn't called like a photo waits, normally for a few milliseconds. It loses without need in N16, and after a merge with PR 159 in N15.
4. **Names that change, lists that are too long.** The comparison is made before any window is asked, covers relative and refused paths too, and ends in `listen(true)` with all files still in `intent.files`. Two such starts at once make two windows, which is right.
5. **Looking at the stop flag.** Only reads by the listening thread from a sender that has connected look every 50 ms, for at most 1 s. The wait for the next sender has no time limit, and the sender's own waits don't look at the flag. So an idle window isn't woken. Closing waits about 50 ms at most for a silent sender. On Windows a cancelled read is still waited for before its buffer goes.
6. **15 s and 2 s.** An ordinary double-click doesn't meet either of them. The 15 s only matter while files keep coming less than 700 ms apart. The lock is free unless others start at the same moment; it is held for a listing and one connect without waiting. Only a process that is stopped while it holds the lock costs 2 s instead of 0.3 s, and then the photo opens in its own window.
7. **Somebody else's `.desktop` file.** State, note, disabled switch, `add()` and `remove()` agree, and the icon stays too. The texts are clear and name no step that can't help. N21 is the one gap.
8. **The test with a hundred processes.** Each child is this test program with a `QGuiApplication` and no window. I estimate 1 to 3 GB for all of them, which should fit into 16 GB. Time limits: 30 s for each child to say "ready", 120 s for each row, 600 s for the whole program. Neither memory nor time has been measured. In the first row 99 of them end by themselves; in the second row as many stay as there are windows. `RUN_SERIAL` keeps other tests away. Children are ended by their own handle, and if the test program dies, their input closes and they end. "No file may be lost" holds with the app's times: a sender either reads "taken", and then its file is always reported as `open` or `more`, or it keeps it.

**The boundary** is as the first review found it. The new code sits behind the check of the other process, keeps the size limit before memory is taken, and the early answer tells a sender nothing but "taken".

## Compile check by reading

No error found for GCC or MSVC in the changed lines: the comparison of `std::optional<QStringList>` with a `QStringList`, the order of the designated initializers, the move-only `Waiting`, the lambdas in `Place::tell`, `do … while` in `transfer()`, `Q_ARG` with `QVariant`, the seam in `OpenRequests`, and the headers of the tests.

`guard` on the diff of this round: no error.

## What to measure first

1. On the Windows machine, 20 and then 100 photos opened with one process each, cold and warm: the longest gap between two arrivals, against the 700 ms, and the number of windows. Everything about "one selection, one window" hangs on this number.
2. The time until the interface answers a single photo while the window shows the grid of a large folder, against the 300 ms.
3. The peak memory and the duration of `aHundredFilesAtOnce`.

## Unverified

- Everything that needs a build or a run, above all the Windows code of both parts, and the fail-before evidence, which is queued.
- Explorer, the file managers, coming to the front, Wayland.
- The look of the settings section, its keyboard route and a screen reader.

## Confirmation of the fixes

| Part | Head | Reviewed diff | Verdict |
|---|---|---|---|
| 1 (PR 164) | `aa493f103a4fff236ddc843336a663cfe38a12d6` (code `de6cdd929a30b4884f4b35a8e1680e6c06c0f1ed`) | from `216b4db0e5aceeddd06ccfd1179b505ae8c1c901` | **APPROVED** |
| 2 (PR 165) | `052ffa40896ed83756d028d67eb905c8eb97daeb` (code `b246ed4e297a31bb75c1963220ceea21e9cb4100`) | from `d628d5ef6a57bb249a8654d71da3506aef876a49` | **APPROVED**; lands after part 1 |

Same reviewer, again by reading only. Nothing has been compiled or run yet, so both verdicts depend on the queued runs being green. They replace the verdicts at the top of this document.

- **B7: fixed.** The one-byte write now happens under the mutex, so `take()` finds the files as soon as the sender has heard "taken". The interface can wait for that mutex for 50 ms at most.
- **N16: fixed.** A step of the slideshow sends `photoOpened` while `slideshowStepFrom` is set, because the controller only applies it later, never inside `next()`. See N24 for the second half of the condition.
- **N17, N19: fixed.** `open()` names the path that lost before it overwrites it, once, and not if the same path comes again. The root of a drive is named by its path.
- **N18: fixed.** See N25 for what follows from it.
- **N21: fixed** for empty, unreadable and dead-link files, in `state()`, `add()` and `remove()`. A failed `add()` still cleans up after itself.
- **N22: fixed.** The note for somebody else's entry is measured in all four layouts.
- **N23: fixed, and the limit holds.** One `until` of 300 ms covers the whole round. It is checked after each window, and each window gets at most 300 ms of its own, so a round ends after about 600 ms at the latest, however many windows there are. The exception is as before: one window that says "starting" and then hangs can take its 10 s, and the round ends after it. The new test fails without the change.
- **N14, N15** stand in the handoff as steps of the join with PR 159, as agreed.
- **The merge** of part 1 into part 2: the one conflict is the two `#include` lines, and both are kept. Nothing else was resolved by hand.

No compile error found in the changed lines. `guard` passes for part 1 against `main`. Part 2 is over the limit against `main` only as long as part 1 hasn't landed.

Not blocking:

- **N24. `slideshowLanding` isn't needed in `slideshowSteps()`, and hides a move.** It is set only after the step's `photoOpened` has been sent. While it is set (until the new photo shows), a photo that the person clicks in the filmstrip counts as the slideshow's, and a late answer about a folder replaces it. `slideshowStepFrom` alone is enough.
- **N25. Notices now pile up.** Each different count stays until the person closes it, so someone who often opens search results gets one after another. `joinNotice`, or replacing the previous count, would keep it to one.
- **N26.** The dead link of N21 has no test row; the empty and the unreadable file have one.
