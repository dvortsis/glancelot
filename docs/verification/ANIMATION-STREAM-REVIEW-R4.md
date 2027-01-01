# ANIMATION-STREAM review, fourth round

**Verdict: APPROVED**, for the code by reading and for its behaviour on Linux by the logs. Windows hasn't run yet and has to be green before the merge. The findings below don't block. The first asks for a correction in the handoff.

- **PR:** [dvortsis/glancelot#118](https://github.com/dvortsis/glancelot/pull/118)
- **Reviewed:** `git diff 8b65c5b3 2b56aeb30432718a2b95609f010dc0eb4e58b90d`, five files. The code tip is `5145a38c`; only the handoff changed after it.
- **Reviewer:** fresh context, implemented nothing here, not a reviewer of the earlier rounds.
- **Method:** reading, with the source of Qt 6.8.3's WebP and TIFF readers, and the author's Linux logs. I built and ran nothing.

## Findings

### 1. Low: two of the three "changes that nothing notices" are explained wrongly

`docs/handoff/ANIMATION-STREAM-HANDOFF.md:139` to `:143`, and the summary in line 12

The handoff says that something else does the same work as these three lines. The code is right, but all three lines are needed. Someone who believes the handoff could take them out, and no test would fail.

| Line in `src/app/animation_stream.hpp` | What the handoff says | What I found |
| --- | --- | --- |
| `:615`, `count()` marks the file as broken | The next attempt finds the error | **Wrong in general.** It holds in the test because the file has another size, so it isn't opened again. If the file opens as before and only one place in it can't be read, the counter goes back, `next()` asks for the counting again, and so on. Only this line keeps the worker from repeating that without a pause while the animation is seen |
| `:541`, `run()` asks whether the file is closed | Every read of a closed file fails, which ends the work | **Wrong for WebP.** Qt's reader takes the whole file into memory first and then reads from the file no more. After a jump far ahead, it would go on decoding up to that picture. For GIF and TIFF the explanation holds |
| `:336`, `cancel()` drops `m_notify` | The worker asks whether the file is closed, and the controller takes only messages of the current file | **Incomplete.** The messages at the end of `read()`, `count()` and `endAt()` don't ask. While the controller exists, its serial number is enough. After its end, only this line keeps the promise that nothing is called any more. The moment is too short for a test to hit |

**Fix:** correct the three points and line 12. For `:541` a test is possible: a WebP file with room for 10 pictures, a jump to picture 90, a read that is held at picture 10, then close the file, let the read go, and see that no further picture is read. For `:615` a test needs a hook behind the counting step, which puts the file back.

### 2. Note: the wait for a stuck read

`src/app/animation_controller.cpp:107` to `:111`

While no new thread may start, the timer looks again every second, for as long as the read is stuck. Each look costs next to nothing and ends with the read. If the read never returns, further animations in that window show only their still photo until the viewer is restarted. The lead has accepted that, and the handoff describes it from line 49 on.

One point was sent to the lead.

## The findings of the third review

| Third review | State | Where |
| --- | --- | --- |
| 1. `errorWhileCountingPages` passes without its fix | Closed | `tests/animation_stream_tests.cpp:1418`. The file is whole again, with its old time, after the counting (`animation_stream.hpp:590`). Without the line at `:591` the log shows the failure at the last comparison: the file counts as a document |
| 2. A failed test of stuck reads spoils the ones after it | Closed | `tests/animation_stream_tests.cpp:338`. `cleanup()` releases and waits before it compares. The whole program without the limit in bytes: 106 passed, 5 failed, and the tests after the failures pass |
| 3. The limit isn't described in the handoff | Closed | Lines 36 and 49 to 52, with the estimate for each format, the reader that is stuck now, and what the user sees. The table names the changes that show that its tests can fail |
| 4. Note to the lead | Closed | |

The runs that the third review asked for on Linux are there, except the program on one busy core and the end of the program during a stuck read. The handoff lists both as open.

## Checked and right

**The limit of 512 MB**

- **What counts:** `held` is set when a file is opened (`:568`) and again for each page (`:630`), before the picture is read. The limit adds up the current thread and those left behind (`:275`).
- **Release:** `close()` sets it back (`:560`). That happens at the end of a complete file, before a file is opened again, and in the job that `cancel()` leaves behind. That job also runs after a stuck read has returned and after the controller has ended. If opening a file again fails halfway, the number stays until that job, but then the thread isn't stuck, so it decides nothing.
- **Not for good:** a thread that has come back is taken off the list at the next look. The next file then plays without any action of the user.
- **Against Qt's readers:** an animated WebP file takes the file, a canvas and a frame, and the file twice if it is read again as one with alpha. That fits the estimate. For TIFF, the page and one tile or strip fit. It stays an estimate; nobody has measured it.

**Threads**

- **`endPatience()`** hands the pictures to a thread of the general pool, or to none. If none is free, the controller still has them, so nothing is freed on the interface thread. The job owns what it needs and touches neither the controller nor the stream.
- **Two threads at once** can free the same list: the first takes it out under the mutex. A picture is never freed twice or counted twice. The next file may begin while the general pool is still freeing, which is short.
- **Waiting:** nothing new waits on the interface thread. Closing the window still waits for a second at most.

**Still pictures:** the change in `src/app/image_formats.hpp` gives the same result for them as before.

**Tests**

- **Each new test can fail.** The logs have a run with one change for each, and the line that failed is the expected one. Some rows, and comparisons behind the first failure of a test, are covered only by reading. An example is the playback at the end of `movedFileIsReadOnce`. The four newest tests ran at `5145a38c`, the others at `c081427a`; only tests were added in between.
- **Time:** the deadlines are 20 seconds. The new `msleep` in `endWaitsForARead` is inside the job that the end has to wait for, and it has its reason beside it. A slow PC can't make that test fail.
- **`secondStalledRead`** needs the first read to return within 2 seconds after it is released. Only a PC that stands still for that long could upset it.

**Linux:** at `5145a38c`, 4 of 4 programs pass. That log has no counts, as the handoff says.

## Only Windows can show

1. That this round and the one before it compile with MSVC, with both include lines.
2. `errorWhileCounting` and `errorWhileCountingPages`: a file is shortened and written again while the viewer has it open, and gets its old time back. Sharing and file times work differently there.
3. `playsOnAfterAnError`, `shorterWhileOpen` and `fileCanBeReplaced`, for the same reason.
4. The tests of stuck reads with Windows' threads and timers. Run `animation_stream` three times, beside `animation`, `gif_clear_pixels` and `animation_visibility_ui`.
5. The full gate on the commit to be merged.

## Not verified

- Everything about this round on Windows.
- How close the estimate is to the memory that a reader really takes.
- The program on one busy core, and its end during a stuck read.
- A real network share and a real window on a screen.

## 5e833b94

**The code and the two tests are approved by reading. The handoff still has to be corrected:** this commit doesn't touch it, so finding 1 is only half closed.

Reviewed: `git diff 2b56aeb3 5e833b94`, two files. Nothing has run yet, neither the tests nor a version with the lines taken out.

- **`src/app/animation_stream.hpp:611`:** one more call for tests, behind the counting step. In the viewer nothing is set there, so nothing changes. This isn't a test or a document, but the second test needs it.
- **`closedWebpIsReadNoFurther`** (`tests/animation_stream_tests.cpp:1180`) covers line 541. With it, picture 10 is the last one read. Without it, the reader goes on towards picture 90, and the comparison of the last picture fails. The controller's end waits for the reader, so nothing depends on speed.
- **`unreadablePlaceIsTriedOnce`** (`:1456`) covers line 616, which was 615. With it, the counting fails once, and `loaded` comes without a number of pictures. Without it, the worker opens the file again, reads the next picture and counts a second time, and the comparison with 1 fails. The hook is taken back only after the controller has ended.
- **Rules:** no fixed sleeps, and the deadlines are 20 seconds. I see no compile error for GCC or MSVC.
- **Windows:** the second test also shortens and rewrites a file that is open, so it belongs to point 2 of "Only Windows can show".

**Still to do in the handoff:** lines 12 and 139 to 143 give the old explanations, and line 6 names the old code tip. The new tests and their runs, with and without the two lines, are missing.
