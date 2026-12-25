# FAILED-OPEN-RACE review, round 2

**Verdict: APPROVED**

| | |
| --- | --- |
| PR | 84, `claude/failed-open-race` |
| Reviewed head | `6c9791ee451224d496dfea71cc72b4ebcc931349` |
| Scope | `git diff 0a04d830 6c9791ee`, read in the context of the whole PR |
| Round 1 | `0a04d830ca5447488c00631fd754f241432e6004`, `docs/verification/FAILED-OPEN-RACE-REVIEW.md` on `claude/review-failed-open-race` |
| Compared with | the merge base, `ae63f0558cf7a29762f4fbb64b61e964b8cfbe45`; batch 10 at `0b3bdfe5`; PR 69 at `827a882f` |
| Reviewer | A fresh session that worked on neither the packet nor round 1 |

All five points of round 1 are closed. A photo now waits for memory, not for every stopped decoder. The case that took 7.1 s in round 1 opens in 0.4 s without a message; the merge base needs 2.3 s and shows the error. Nothing blocks. One rare case got slower (note 1), and one correct line has no test (note 2).

Line numbers are those of the reviewed head.

## Round 1's points

| Point | State |
| --- | --- |
| 1, waits for every stopped decoder | Closed. `viewer_controller.cpp:681`, `:693` and `:1018` compare the photo's size with what is really held. Measured below |
| 2, a stopped prefetch | Closed. `aPhotoWaitsForTheNeighbourThatWasStopped` fails without the count |
| 3, the 5 s after a wait that ended well | Closed. "it ends" fails without the stop |
| 4, the refused decoder is stopped | Closed. "it ends" and "another photo" fail without the stop |
| 5, the 5 s after a change of photo | Closed. "another photo" checks it itself |

## Notes, none blocking

1. **Nobody wakes a photo of about 67 MP if a thumbnail takes the last bit of memory during the wait.** `viewer_controller.cpp:693` looks for room only when a stopped decoder ends. If a thumbnail starts after the refusal and still runs at the last of those ends, there is no room, and the thumbnail's own end isn't noticed. The photo then waits the full 5 s, shows the error, and opens at the retry: 7341 ms, against 2294 ms on the merge base. This is new in this round. Thumbnails hold at most 2 x 256 KiB, so only photos above about 66.98 MP are affected (the limit is 67.1 MP), and the thumbnail has to start within the few milliseconds that a decoder needs to end. How often that happens was not measured: the timed steps below never met the race. Fix, when somebody is in this code again: also look when `IoScheduler::admissionAvailable` is sent. It fits OPEN-BEFORE-THUMBNAILS.
2. **`afterEnding={}` in `cancel()` (`:710`) has no test.** Round 1 saw no harm without it. There is some: when the watcher's first look comes during the wait, the same photo is read again with the same generation, so the check in `decode()` lets the old wait start a second decoder over the running one. A probe with the line removed showed that. The shipped line is right; a test for a late first look during the wait would keep it so.
3. **One share isn't counted.** `decode_client.cpp:174-178` takes the lease before it creates the transfer memory, and sets `admittedBytes` after it. If that memory can't be created, `admitted()` is 0 although the lease holds the photo's size. The next large photo may then be refused at once, as on `main`. The budget itself stays right. By reading only.
4. **`admittedBytes` isn't cleared when a decoder ends by itself** (`decode_client.cpp:95-96`). It does no harm here, because `cancel()` comes before every start. No start with an old value was seen in any run.

## The questions of the brief

**1. The accounting.** The lease is given back exactly once (`Retirement::disposed`), and `endingBytes` is lowered once in the queued call after it. Between the two, `endingBytes` is too high for one turn of the event loop. At worst a photo waits that should have been told, which ends as in note 1. A probe changed photos, folders and tabs 150 times per run, with decoders that ended, crashed at two points, were killed, seemed to hang, refused, or prefetched the next folder. In four seeded runs: 1112 decoders, 79 prefetches, 100 refusals. The most held was 268435456 bytes, the limit. At the end nothing was held, `endingBytes` was 0, no process was alive, and no decoder was started over a running one. Decoders that never start hold a lease of 0 bytes, by reading. The slideshow doesn't step while a photo loads (`Main.qml:704`), so it waits as well, by reading.

**2. Something newer during the wait.** Another photo, a second read of the same photo, and closing the viewer all end the wait. For 6 s after the photo had opened, no error took its place. After closing, nothing was held and no process was left.

**3. Speed.** The hanging small decoder, once each (from opening the photo again). The base ran under the gate lock and this PR beside other builds, which only works against the PR:

| | Opened after | Message |
| --- | --- | --- |
| merge base | 2314 ms | the memory error |
| this PR | 398 ms | none |

Fast steps through 8 large photos with the real decoder, 4 runs each in the order PR, base, base, PR, twice, under the gate lock. Median of one step:

| | merge base | this PR |
| --- | --- | --- |
| 48 MP, next when it shows | 347 ms | 357 ms |
| 48 MP, next halfway | 355 ms | 359 ms |
| 60 MP, next halfway | 420 ms | 421 ms |
| 67 MP, next halfway | 452 ms | 457 ms |

The runs of one build differ by more than that (2738 to 2882 ms for the first row on the base), so I see no real difference, although the PR is the slower one in all four rows. Its build also carried the probes' switches and the base did not. These steps show the ordinary path, not the wait: no step was refused in either build. An earlier set of 3 runs, always with the base first, had the PR 1 to 29 ms slower per step; in the balanced order 1 to 10 ms were left, which is within the noise.

**4. A photo that can't fit** is told at once: "no room, because of a thumbnail" passes without the 5 s running out, and fails if the check before waiting is removed. A photo above the 67 MP limit never reaches this code.

**5. The protections, removed one at a time**

| | Removed | Result |
| --- | --- | --- |
| 1 | the look for room at an end | 4 failures |
| 2 | waits for every stopped decoder again | 1 failure, the new small-decoder test |
| 3 | the check before waiting | 1 failure, the new thumbnail row |
| 4 | counting a stopped prefetch | 1 failure, the new prefetch test |
| 5 | the timer's stop when the wait ends well | 2 failures |
| 6 | the timer's stop in `cancel()` | 1 failure |
| 7 | stopping the refused decoder | 2 failures |
| 8 | clearing the wait in `cancel()` | **none**, note 2 |
| 9 | the wait itself | 5 failures |
| 10 | starting the 5 s | 4 failures |
| 11 | lowering `endingBytes` | 1 failure |

No fixed sleep was added.

**6. PR 69 and batch 10.** Batch 10 merges cleanly, and its new `photoOpened` signal only sets `previewSource` in `Main.qml`; it doesn't open or cancel anything. PR 69 conflicts in `viewer_controller.cpp`; `admitted()` merges into one. PR 69 must respect:

- Every stop of `decodeClient`, `fullClient`, `heldClient` and `prefetchClient` goes through `retire()`. A plain `cancel()` isn't counted, and the needless error is back.
- `probedBytes` belongs to the photo that waits. Another client's `fits` must not overwrite it, so it is better kept with `afterEnding`.
- `afterEnding` holds one decode, and must carry its `step`. Two refused decodes of one photo need two places, or one of them is lost.
- Every way to a new decode clears the wait, also one that keeps the generation (note 2).
- A waiting decode counts as busy in `idle()`, or a held photo starts into the share it waits for.
- `cancel()` or `retire()` comes before every `start()`, because `admitted()` keeps its last value after a normal end (note 4).
- For a refinement, `refineWhenAdmitted()` and `endRefinement()` come first. When the 5 s run out, `fail()` would take away the Fit on screen.

## Output

Unchanged build of the head, Windows, offscreen, on the performance cores:

```
failed_open_ui_tests   Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted, 192535ms
decode_client_tests    Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 1876ms
io_scheduler_tests     Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 142ms
the race tests + largePhotosOpenReloadAndFollowEachOther, 8 runs, the first 4 beside 16 busy processes:
  11 passed, 0 failed each time; 52 to 90 s under load, 20 to 29 s without
```

Probes, the merge base and then this PR:

```
probeSmallOneHangs()  R2 refused after 103 ms, opened after 2314 ms, told: open-failed
probeSmallOneHangs()  R2 refused after 115 ms, opened after 398 ms, told:
probeThumbnailDuringTheWait(48 MP, thumbnail)     base 2176 ms, open-failed    PR 288 ms, nothing told
probeThumbnailDuringTheWait(67 MP, no thumbnail)  base 2242 ms, open-failed    PR 419 ms, nothing told
probeThumbnailDuringTheWait(67 MP, thumbnail)     base 2294 ms, open-failed    PR 7341 ms, open-failed
```

Hosted, on this head (run 51492294384). `linux-viewer` is green, and nothing needed its second try:

```
71/81 Test #71: decode_client ....................   Passed    0.97 sec
74/81 Test #74: failed_open_ui ...................   Passed  155.61 sec
100% tests passed, 0 tests failed out of 81
```

## Unverified

- **Linux under load.** The WSL distribution has no Qt, and nothing may be installed. One green hosted run says little about a failure that came in 4 of 9 runs. The new tests hold a decoder's end back, so they meet the race every time; that is the better evidence.
- That those hosted failures were this race.
- A drive that really hangs. The probes only hold back the notice that a process has ended.
- The hosted Windows `viewer` job: it was still running when this was written.
- Current `main`. The timings compare with the merge base.
- The merge with batch 10 was read, not built.
