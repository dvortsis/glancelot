# ANIMATION-STREAM review, third round

**Verdict: CHANGES REQUIRED.** I found no fault in the viewer's code that blocks. Finding 1 is the reason: a new test can't fail for the fix that it is meant to guard, and the handoff names it as the evidence. Findings 2 and 3 are small and belong in the same round.

- **PR:** [dvortsis/glancelot#118](https://github.com/dvortsis/glancelot/pull/118)
- **Reviewed:** `git diff 19346a6d 8b65c5b3`. The code tip is `1d0b04810e1faaeb8978be003ef9241e55b16e18`; only the handoff changed after it.
- **Reviewer:** fresh context, implemented nothing here, not a reviewer of the earlier rounds.
- **Method:** reading only, with the source of Qt 6.8.3's TIFF reader. I built and ran nothing, because both test machines are off.

## Findings

### 1. Medium, blocking: `errorWhileCountingPages` passes without its fix

`tests/animation_stream_tests.cpp:1197` to `:1208`, for `src/app/animation_stream.hpp:583`; handoff, line 82

The line `if (m_reading->file.failed()) several = false;` keeps a number of pages that is too small from being used. Without it, the test takes this path:

1. The hook cuts the file to half after `open()` has stored its full size. The counting stops at page 50 of 100, because the directory of the next page is at byte 25,708 and the file now ends at 25,704. The file is marked as failed.
2. `begin()` accepts 50 pages, and `next()` asks for page 0.
3. `read(0)` sees the failed file and calls `open()`. The file still has half its size, so it isn't the expected one, and `open()` returns false.
4. `stopReading()` sets `m_still`, because no page was read yet. The controller clears itself and sends `loaded`.

The test checks for exactly that: `loaded` once, not active, no number of pages. It also passes with the old rule for partial reads, because the read at byte 25,708 gets nothing, which was an error before, too. So neither change of this round makes it fail.

**The case that the line is for:** a share drops out while the pages of a document are counted, and is back before the first page is read. Without the line, the viewer then shows "Page 1 / 50" for a document of 100 pages until it is opened again.

**Fix:** put the whole file back, with its old time, after the counting and before page 0 is read. A hook behind the counting could do that on the worker. Then the code without the line shows 50 pages, and the code with it stays a still photo. Show both runs in the handoff.

### 2. Low: one failed test of stuck reads makes later tests fail

`tests/animation_stream_tests.cpp:319` to `:324`

`cleanup()` releases stuck reads after a failure, but only behind `QCOMPARE(int(Reads::together), 0)`. After such a failure that comparison fails, too, and returns first. The reads stay stuck, and `Reads::now` never gets back to 0. From then on every test that reads a picture counts two reads at once and fails in `cleanup()`.

This is older than this round, but it decides what the open runs are worth: with `mut-a`, `errorWhileCountingPages` would be reported as failed although it can't notice its change.

**Fix:** release the reads and reset `Reads::opened` first, then compare.

### 3. Low: the handoff doesn't describe the new limit for left-behind readers

`docs/handoff/ANIMATION-STREAM-HANDOFF.md:50`, `:37`, `:223`

Point 4 only says "Bound left-behind readers." Line 37 still gives four as the whole rule. The handoff should say:

- All of them together may hold about 512 MB.
- The reader that is stuck now counts as well, as the lead has accepted. So a single file with very large pictures can make the next animation wait until its read returns. The still photo stays visible meanwhile.
- The limit is an estimate, and how it is made for GIF, WebP and TIFF.
- Which change shows that the tests of this limit can fail. The table of open evidence doesn't list it.

### 4. Note

A further detail went to the lead. It doesn't block.

## The findings of the second review

| Second review | State | By reading |
| --- | --- | --- |
| 1. Count cut short after a read error | Fixed | `count()` puts the counter back and marks the file as broken. The next picture that is missing tries the file again, and the counting goes on from there. Tests: `errorWhileCounting`, `playsOnAfterAnError` |
| 2. Tests that depend on speed | Fixed | 20 seconds of patience except in the tests of stuck reads. `keepsTheRestOfTheTime` adds up the time seen, which a slow PC can only make longer. The reader is held in `largeAnimation`, and the other two places wait for a condition |
| 3. Memory of left-behind readers | Limited | See findings 3 and 4 |
| 4. `loaded` can be missing | Fixed | `wake()` notes the end when the animation is seen again. `hiddenDuringTheLastPicture` fails without it |
| 5. Folders on Windows | Answered | It is in the handoff under "Decisions taken" |

## Checked and right

- **`readData()` and `size()`:** `size()` is the size from when the file was first opened. A partial read is an error only if it ends before that. At the real end, behind it, and in a file that has grown, nothing counts as an error. `QFile` reads on until it has everything or gets no more, on Linux and on Windows, so a slow file gives no partial answers.
- **`bytesAt` and the counting:** a part never asks for more than the file should have. Each step gets further or ends, so a damaged, cut or shortened GIF can't make it loop. After an error there is no new attempt until a picture is wanted, so a file that stays broken doesn't keep a core busy.
- **`begin()`:** a read error leads to the still photo for GIF, WebP and TIFF. A TIFF file that was already cut off when it was opened isn't an error, and keeps the pages that it has.
- **Stale pictures:** results still go through the stream and the serial number of the current file. A file that was replaced is refused by its size and time when it is opened again.
- **Interface thread:** `mayBeLeft()` only adds up numbers and never waits for a thread.
- **Threads:** `held` belongs to the pool. Only the pool's one thread writes it, and `close()` sets it back when the file ends. A stream changes its pool only before a thread has begun with it, so the worker reads `m_pool` safely without the mutex.
- **File handles on Windows:** nothing new holds the file. It is opened with delete sharing, as before, and released when nothing is read. The new tests shorten, rename and rewrite a file that may be open, which this sharing allows.

## The two prepared patches

Both apply to the reviewed head. Each breaks several things at once, and because of finding 2 a run of the whole program proves little: whatever follows the first failure in `stalledReadsHaveALimit` can fail for that reason alone.

| Patch | Change | Expected | Proves it? |
| --- | --- | --- | --- |
| a | Counter not put back | `errorWhileCounting` fails with 2 instead of 6 | Yes, if run alone. It needs three parts of 256 KB read within 5 ms, so on a very busy PC it can miss the change |
| a | End not noted when seen again | `hiddenDuringTheLastPicture` waits in vain for `loaded` | Yes |
| a | No limit in bytes | `stalledReadsHaveALimit`, the three rows "in bytes" | Only if each row runs alone |
| a | Error while pages are counted ignored | `errorWhileCountingPages` | **No, it passes** (finding 1) |
| a | Time of hiding from the clock | `keepsTheRestOfTheTime`, second round | Yes |
| b | Broken file not tried again | `playsOnAfterAnError` | Yes, if run alone |
| b | TIFF pages not counted as held | `stalledReadsHaveALimit(in bytes, tiff)` | Yes |
| b | Partial read is no error | `shorterWhileOpen` | Yes. `errorWhileCounting` fails as well, but two changes of this patch can cause that |

## Runs that are still needed

**One change per build, one test function or row per process.** Compare the line that failed with the expected one.

On Linux:

1. The eight changes above, each alone. The one for finding 1 with the repaired test.
2. Further changes for this round:

   | Change | Should fail |
   | --- | --- |
   | `mayBeLeft()` doesn't count the reader that is stuck now | `stalledReadsHaveALimit`, rows "in bytes" |
   | `mayBeLeft()` doesn't count those left behind before | The same |
   | `mayBeLeft()` without `kMostLeft` | `stalledReadsHaveALimit(in number)` |
   | `open()` doesn't set `held` | Rows "in bytes" for GIF and WebP |
   | `close()` doesn't set `held` back | No test that I can see. It matters if the next file is stuck while it is opened |

3. The 18 changes listed in the [second review](ANIMATION-STREAM-REVIEW-R2.md), less the two that the patches cover (`focus` ignores `retry`, `hiddenAt` from the clock). By reading, "`count` doesn't mark a file as broken" will pass `errorWhileCounting`: the next attempt finds the file with another size and stops there.
4. The four test programs at the new head: `animation`, `gif_clear_pixels`, `animation_stream`, `animation_visibility_ui`.
5. `animation_stream` on one core shared with other busy programs, and the end of the program during a stuck read.

On Windows:

1. The first build of this round, with MSVC, with both include lines.
2. The same four programs, `animation_stream` three times. These tests change a file that may be open: `errorWhileCounting`, `errorWhileCountingPages`, `shorterWhileOpen`, `playsOnAfterAnError`, `fileCanBeReplaced`.
3. The full gate on the commit to be merged.

## Not verified

- Every fail-before run of this round, and everything about it on Windows.
- The Linux result (4 of 4 programs, no test skipped, at `1d0b0481`) is the author's. I haven't repeated it.
- How close the estimate of a reader's memory is to what it really takes.
- A real network share, a real window on a screen, and memory with very large pictures.
