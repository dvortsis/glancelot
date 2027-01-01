# ANIMATION-STREAM review, second round

**Verdict: CHANGES REQUIRED.** Findings 1 and 2 are the reason, and each rests on a run that was made. Some planned runs are still open. They are listed at the end, and they can add findings.

- **PR:** [dvortsis/glancelot#118](https://github.com/dvortsis/glancelot/pull/118)
- **Reviewed:** `19346a6d4de26d4b53a9211ab5bd40bed1f1694b`. Main part `git diff f750ca2f 19346a6d`, the rest of the packet with `git diff e252d4f1...19346a6d`.
- **Reviewer:** fresh context, implemented nothing here, not the reviewer of the first round. Windows 11, Qt 6.8.3, MSVC 2022, Release.
- **Runs:** work on the Windows PC was stopped partway, at the user's request. Everything after that is by reading.

All findings of the first review are fixed. The threads hold up in reading and in the runs that were made.

## Findings that need a change

### 1. Medium: after a short read error while the pictures are counted, the animation can stay cut short

`src/app/animation_stream.hpp:179` (`GifPictureCount::step`), `:551` to `:556` (`count`)

A failed read gives `step` an empty part, and it takes that for the end of the file: `m_done` becomes true. `count()` marks the file as broken, but the counter keeps `m_done`. When the user goes on and the file can be read again, `count()` does one more step of 256 KB and finds the counter done. It then publishes what it has as the whole number.

`m_done` is only cleared by chance, when that one step comes to the start of another picture. A picture of more than 256 KB prevents that, and those are the files that take long to count.

The counter and the file class together, used as `count()` uses them, with a GIF of 20 dense pictures of 1920 x 1080. The file is renamed away after the first step and back again:

```text
r2CountAfterAnError() 27291121 bytes
r2CountAfterAnError() after the error: done 1, count 1
FAIL!  : Actual (count.count()): 1   Expected (20): 20
```

With pictures of about 100 KB the same test passes, because of that chance.

**What the user gets, by reading:** a share drops out for a moment while a long GIF is counted. Playback stops, the user presses play, and the animation loops over its first pictures with a wrong total until the photo is opened again. The packet promises that a read error isn't the end of the file. I haven't shown this through the controller. My one run there put the error before the first part of the counting, where the counter recovers, and the total was right.

**Fix:** a failed read must not end the count. For example, `count()` keeps a copy of the counter and puts it back if the file failed. Add a test with pictures of more than 256 KB, and one in which a file that was broken plays on.

### 2. Medium: some tests fail on a slow PC although the code is right

`tests/animation_stream_tests.cpp`

The brief rules out tests that depend on the machine's speed.

- **`keepsTheRestOfTheTime`, line 605.** It wants at least 250 of 300 ms. A picture that is shown late counts from when it was due, so any delay in front of it is missing from the rest. The same test with a reader that is held for 400 ms after the first picture:

  ```text
  FAIL!  : 'rest >= 250' returned FALSE. (83)
  FAIL!  : 'rest >= 250' returned FALSE. (85)
  ```

- **`patience` is 1000 ms for every test, line 300.** On an overloaded PC a healthy read can take longer. Its thread is then left behind, two threads read at once, and `cleanup()` fails at line 307. `s_left` is static, so it also reaches the next tests. With reads of 1.3 s that aren't stuck:

  ```text
  left behind 3, two at once 3 times
  FAIL!  : Actual (int(Reads::together)): 3   Expected (0): 0
  ```

  This could explain the 14 failures that the author saw once. It isn't proven. `endsWhileReading` (line 893) fails for the same reason.

By reading only, less likely:

- `largeAnimation`, line 1115: fewer than 5 pictures may be read when the first message arrives, and nothing holds the reader.
- `stalledReadWhileStepping`, line 682: more than 10 files must be opened within about a second.
- `standsStillUnseen`, line 579: a read must be over after 300 ms.

**Fix:** a long patience in `init()`, for example the deadline of the tests, and a short one only in the tests of stuck reads. Compare the rest with the time that was really left. Hold the reader in `largeAnimation`.

## Smaller findings

**3. Low: memory of readers that were left behind.** The section "The most memory" in the handoff doesn't count it. The details went to the lead.

**4. Low: `loaded` can be missing** (`src/app/animation_stream.hpp:497`). If the animation is hidden while its last picture is read, nothing is left to do when it is seen again, so the worker never says that it is done. A test waited 10 seconds for it. Only tests use `loaded`, and playback isn't affected.

**5. Note: a folder can't be renamed on Windows while one of its files is being read.** The file itself can be renamed and deleted, also with a stuck read. An animation that doesn't fit into memory is read nearly all the time while it plays, so for that long its folder can't be renamed or moved. Before the packet that lasted only until 64 pictures were read. The handoff should say so.

## The findings of the first review

| First review | State | Evidence |
| --- | --- | --- |
| 1. 512 MB per window | Settled by the lead's decision | The token is gone, and the handoff says up to 1 GB for two windows |
| 2. Many tiny pictures, sum of delays | Fixed | At most 1024 pictures, delays added in 64 bits up to 250 ms. `manyTinyPictures` and `longestDelays` pass |
| 3. A stalled read holds up everything | Fixed | The four tests of stuck reads pass. The controller ended after 1001 to 1015 ms with a stuck read |
| 4. Decoding while nobody looks | Fixed | `visible` and its binding. `standsStillUnseen` and `animation_visibility_ui` pass |
| 5. Five changes that no test noticed | Tests added, token gone | By reading. I haven't repeated the author's changes |
| 6. Waiting for exactly 20 pictures | Fixed | `>= 20`, line 416 |
| 7. The real upper limit | Named, except for finding 3 | Handoff, "The most memory" |
| 8. First picture stays 260 to 320 ms | A note, unchanged | Nothing to do |

## Checked and right

By reading, unless a run is named:

- **Late readers:** a job owns all it uses. After `cancel()` no message is sent, because it is taken away under the same mutex. A picture that comes too late is dropped, and its memory isn't counted.
- **Change of thread:** a stream moves only if no thread has begun with it, and what waits in the old thread does nothing. A test of mine for this passed: a stream was moved, stayed open and played on after the stuck read returned.
- **End of the program:** 13 runs in which the stuck read returned while the program's static objects were being destroyed. All ended with code 0.
- **Interface thread:** no file access, no decoding and no wait except in the destructor. Switching photos and tabs only hands work over.
- **Kept pictures:** sizes are 64-bit, and the number is checked before anything is multiplied. Old pictures are freed before the first new one is read.
- **Reading again after an error, when the number is known:** playback went on with the next picture.
- **`visible`:** the photo canvas is the only place that shows the animation's pictures. The reference and presentation windows show still photos.
- **Meeting with other work:** `git merge-tree` has no conflicts with `main` (`e252d4f1`) or `lead/integrate-16` (`456c1878`). The source list of the UI test matches that of `command_routing` there. The merged code wasn't compiled.

## Runs

Windows, offscreen, performance cores, at the reviewed head:

```text
animation_stream_tests          Totals: 75 passed, 0 failed, 0 skipped, 0 blacklisted, 50700ms
animation_visibility_ui_tests   Totals: 3 passed, 0 failed, 0 skipped, 0 blacklisted, 6629ms
animation_tests                 Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 1423ms
gif_clear_pixels_tests          Totals: 113 passed, 0 failed, 0 skipped, 0 blacklisted, 7986ms
```

Linux, run by the lead and not by me: all 101 test programs passed at `4b329256`. The reviewed head differs from it only in one test and the handoff.

## Open runs

None of these was made. No change that breaks the code has been tried in this round, so I can't yet say how well the tests guard the threads.

**One broken thing at a time,** then all of `animation_stream_tests`:

| Change | What it checks |
| --- | --- |
| `moveTo` without `++m_turn` | The old thread also runs a stream that was moved |
| `moveTo` ignores `m_entered` | A stream that a thread has begun with is moved |
| `cancel()` keeps `m_notify` | Messages after the end |
| `run` ignores `m_stop` | Reading goes on after the file is closed |
| `run` doesn't free the leftovers | Pictures of two animations at once |
| `endPatience` doesn't free them with the new thread | Memory after a stuck read, with no file open |
| `endPatience` doesn't wait again for the last file | A second stuck read |
| No further wait when four are left behind | The next file never comes |
| The destructor never waits | Reads after their controller |
| No second `dropPictures()` in `read` | One picture larger than the others |
| No limit for `m_run` in `dropFar` | Gaps in what is read ahead |
| `m_run` grows without a look after a step back | The same |
| The last range in `dropFar` starts one earlier | Which pictures are kept over the loop |
| `chooseWhole` without the limit of 1024 | Many tiny pictures |
| `focus` ignores `retry` | Going on after a read error |
| `count` doesn't mark a file as broken | An error while counting |
| `hiddenAt` from the clock, not from `time()` | Hidden more than once |
| `setVisible(true)` without `update()` | Something became ready while hidden |

**Others:**

- Finding 1 through the controller: the error comes in the second part of the counting, with 40 pictures of 1920 x 1080 (`r2ErrorWhileCounting`).
- `animation_stream_tests` on one core that 10 busy programs share with it. I stopped this run in `manyTinyPictures`. No test had failed up to there, but `keepsTheRestOfTheTime` and the tests of stuck reads come after it.
- The end of the program during a stuck read, on Linux.
- `animation_stream_tests` and `animation_visibility_ui_tests` built from the merge with `lead/integrate-16`.

Also not verified: a real network share, a real window on a screen, memory with very large pictures, and the author's own list of changes and measurements.
