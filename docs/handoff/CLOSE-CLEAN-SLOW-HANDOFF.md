# CLOSE-CLEAN-SLOW handoff

- **Branch:** `claude/close-clean-slow`, PR [#151](https://github.com/dvortsis/glancelot/pull/151). The tip is the head of the PR.
- **Base:** `main` at `f4e12ffd` (batch 18 and its evidence).
- **State:** the code is written and read twice. Nothing is built yet: the Linux runs are queued, and their output goes into "Test output" below.

## Cause

Two ways lead to a normal close that reads as a crash. Both are in the code; which one batch 4's gate met can't be told from its log.

1. **Closing waited one second.** Up to three writes can be due: the one that runs, the last position, and the mark of a normal close. Each flushes two files (`settings.json.bak` and `settings.json`). After the second the window gave its slot back, and the rest of the save was refused, because the slot was no longer its own.
2. **The save gave up after about 0.4 s** while another window, or this window's own preferences, was writing. A position that had been given up earlier was not tried again at the close, and then the session could not be marked as ended either.

What fits the gate: in run 51122775430 two functions of `tabs_recovery` had the right positions on disk and only the state was "dirty". The program took 84 s there, against 64 to 68 s in the gates around it, and a hosted run of the same commit passed.

On `main` no screen shows the "crash" yet: only tests read `priorDirty`. What a person could lose today is the last position or tab.

## What the change does

- Closing waits for the last save up to ten seconds, and not longer than the save takes. The window is gone by then. The wait comes last, so stopping the decoders and the folder scans runs at the same time.
- While it waits, the save goes on trying for as long as another window writes. This holds for a window whose session has begun. One whose session could not begin, because another window was writing at that moment too, still gets 0.4 s, as on `main`. Its last position can be lost, but nothing marks it as a crash, because it never wrote that it was open.
- A position that could not be saved while the window was open is tried once more.
- A write that fails, as on a full disk, is tried for a second instead of 0.4 s, and then closing ends. From the tenth attempt on, a try that would probably end after the wait, going by the length of the one before, isn't started. The first nine are made in any case; one that ends too late is refused, because the slot is given back by then.
- As before, a session is marked as ended only after its newest position is on disk. A write that hangs past the ten seconds, or a process that is killed, still reads as a crash.

## Decisions taken

- **Ten seconds.** Three writes of two seconds each, as the row asks, need six. Five seconds would fail that, and a wait without an end would keep the process of a dead network drive forever. Alternative: one write for the last position and the mark together. That needs a change in the shared header `recovery_checkpoint.hpp`.
- **Nothing waits in `aboutToQuit`**, because the window is still there.
- **Sign-out:** Windows ends a program that takes too long, normally after about five seconds. On a disk that slow the session then reads as a crash, as today.
- **A quick restart** while the old process still saves gets the second window slot, so it doesn't show the last position. That was so before, for up to a second; on a slow disk it now lasts as long as the save. The lead accepted this for 1.0, and `recovery_checkpoint.hpp` stays as it is.
- **`tabs_recovery_slow` runs four functions**, about a minute, not the whole file, which takes about eight minutes that way. The whole file runs once as evidence. `GLANCELOT_TEST_WRITE_DELAY_MS=2000` does it by hand.
- **The deadlines in `tabs_recovery_tests.cpp`** for a save are now 30 s, so they no longer depend on the disk.

## Grant check

| File | Granted |
| --- | --- |
| `src/app/recovery_session.hpp`, `.cpp` | yes |
| `src/app/viewer_controller.cpp` (the final close) | yes |
| `tests/tabs_recovery_tests.cpp` | yes |
| `cmake/TabsRecoveryTests.cmake` | no: registers `tabs_recovery_slow` |
| `tests/close_clean_slow_tests.cpp`, `cmake/CloseCleanSlowTests.cmake`, one line in `CMakeLists.txt` | no: new tests in files of their own |
| `docs/WORK-QUEUE.yaml` (own row), this file | |

## Failure cases covered

Slow writes, another window's lock, a position refused earlier, a write that hangs and comes back after the slot was given back, writes that always fail.

## Test output

Queued, not run yet.

## Not verified

- Nothing ran on Windows.
- A very small gap, left as it is: if closing begins after a save gave up, but before its result is noted, the position isn't tried again. The close then reads as a crash, as on `main`. `failingWritesAreGivenUpBeforeTheLimit` would count nine attempts then and fail.
- A real slow disk, and a sign-out during a save. The tests delay the write inside the program.

## Open questions for the lead

None. The second slot after a quick restart is answered under "Decisions taken".
