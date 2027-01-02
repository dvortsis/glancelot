# CLOSE-CLEAN-SLOW review: PR 151

**Verdict: APPROVED** at `635a33ae3435e254ff73931a4b4e1ceb926f99ae` (second round, at the end). The first round, at `eb3287f0`, was CHANGES REQUIRED: one blocking point, in the registration of a test. The change to the app itself is sound.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this packet.
- **Reviewed:** `git diff f4e12ffd eb3287f07916de647e3817769dfde0f19b5f1a7e` on `claude/close-clean-slow`.
- **How:** by reading. Nothing was built or run, and the packet's own runs are still queued. I only called one function of `scripts/ci/ctest_report.py` with the two command lines.

## Blocking

1. **`tabs_recovery_slow` makes every full run fail, even when it passes** (`cmake/TabsRecoveryTests.cmake:22`). It is registered with `-o -,txt` only. `scripts/ci/ctest_report.py` wants a QTest result file from each test that passed and isn't in `NO_QTEST`; otherwise the run ends with "tabs_recovery_slow has no QTest result file". For this command line `result_file` returns nothing. `scripts/build.ps1 -Test` and both hosted viewer jobs go through that script.
   Fix: add `-o "${CMAKE_CURRENT_BINARY_DIR}/tabs_recovery_slow-results.txt,txt"` before `-o -,txt`. The file needs this name of its own, so that it doesn't overwrite the one of `tabs_recovery`.

The fix is mechanical, so I can confirm it.

## What I checked

| Question | Result |
| --- | --- |
| Are the two causes in the code? | Yes, both, in the base. The close waited `close(1000)`, then the slot was given back, and `validate` refuses a write after that. And a save gave up after eight retries of 50 ms, was not tried again on closing, and a session whose newest position isn't saved is never marked as ended. Which of the two the gate met stays unproven, as the handoff says |
| Threads and lifetime | The worker owns its state by value through a shared pointer and sends no signals. The waiting thread holds nothing that the worker needs. The limit is read and written under the mutex. A worker that outlives the wait is refused, because the claim is no longer active |
| Is the window really gone? | Yes. The QML engine ends before the viewer, and closing the main window closes detached panes and the presentation first |
| Can every close become slow? | Not on a healthy disk: the wait ends with the last write. A folder that is gone or can't be read ends at once (`Unreadable`). Writes that fail, as on a full disk, cost about a second. Only another window that holds the lock, or a write that hangs, takes up to ten |
| Can a process stay without a window? | Only for a limited time. After ten seconds with a hanging write, giving the slot back can wait three more, and preferences that still wait four more |
| Several windows | Each is its own process. The worker never waits while it holds a lock; it tries again every 50 ms |
| Sign-out | As before: the wait comes after the event loop, and nothing new blocks `aboutToQuit`. A disk that slow still reads as a crash then |
| Updates and installers | The repository has none that waits for the process. The program file stays in use for as long as the save takes |
| Can a real crash be recorded as a clean close? | No new way. The mark still needs the same claim, the newest accepted position on disk and its revision. The position that is tried again is always the newest accepted one |
| Existing tests | The ones that hold a lock while a viewer exists release it before a viewer with a claim closes, so none gets slower. `recovery_tests` expects nothing about the number of attempts |
| Can the new tests fail? | By reading, the first three in `close_clean_slow_tests.cpp` fail on the base: 1 s is shorter than one slow write, 0.4 s shorter than the other window's, and nothing tried again. The fourth guards against an endless wait and a late clean mark. The sleeps are marked and stand for the slow disk |
| Grant | The files outside the row are listed in the handoff with reasons |

## Notes, none blocking

1. **"No attempt starts that would end after the wait" is too strong** (`src/app/recovery_session.cpp:102-107`, and the handoff). The check applies only from the tenth attempt on. Nothing goes wrong, because a late write is refused once the slot is given back. Change the sentence, or check earlier.
2. **A very small gap.** If closing begins after a save gave up but before its result is noted, the position isn't kept for the second try (`:154`). The close then reads as a crash, as today. It also makes `failingWritesAreGivenUpBeforeTheLimit` count nine attempts instead of more. Very unlikely.
3. **A window whose session couldn't begin** because another window was writing still gets only 0.4 s on closing (`!state->snapshot.begun`), so its position can be lost. That is no false crash, and as on `main`. A word in the handoff on why it is left out would help.

## Not verified

- Compiling, and every test result. I found no compile error by reading.
- The row's acceptance: all of `tabs_recovery_tests` with each write two seconds slower. CTest runs four functions that way. The handoff promises one run of the whole file; its output, and the fail-before evidence, have to be there before the merge.
- A real slow disk, a sign-out during a save, and anything on Windows.

Accepted by the lead and not a finding: an app started again during a slow save gets another slot and doesn't show the last position.

## Second round

**Verdict: APPROVED.** Reviewed `git diff eb3287f07916de647e3817769dfde0f19b5f1a7e 635a33ae3435e254ff73931a4b4e1ceb926f99ae`, by reading.

- **The blocking point is fixed.** `tabs_recovery_slow` writes `tabs_recovery_slow-results.txt`, a name of its own, and still prints to the console.
- **Notes 1 to 3** are answered in the handoff, correctly. "From the tenth attempt on" is right; I had written ninth, and corrected it above.
- `src/app/recovery_session.cpp` changes in one comment only. No program code changed.
- **Still needed before the merge:** what "Not verified" lists, above all the run of the whole file with slow writes.
