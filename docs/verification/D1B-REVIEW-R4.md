# D1B review, round 4 (PR 130)

**Verdict: APPROVED, by reading only.** I found nothing that blocks. One test was corrected after the last run, so `decode_tier` has to be green before the merge, and Windows hasn't compiled anything yet.

- Reviewed head: `e4336dfccc3cd804bfb7427a0959e99f3c31660b` (`claude/d1b`)
- Scope: `git diff bf57a400 e4336dfccc3cd804bfb7427a0959e99f3c31660b`, 13 files, with the code around it
- Third review: `D1B-REVIEW-R3.md` on `claude/review-d1b-r3`
- Reviewer: fresh context, no part in the packet. Nothing was built or run.

Line numbers are those of the reviewed head.

## The open points of the third review

| Point | State | Where |
| --- | --- | --- |
| A photo over 240 MiB refused beside a small job | Closed | `src/app/io_job_lease.hpp:21-24`, `src/app/viewer_controller.cpp:1729` |
| F1 a large thumbnail overtakes a photo that waits | Closed for the first picture. Full detail still has it, see N1 | `viewer_controller.cpp:852-859`, `:1712-1717` |
| F2 an old wake-up ends a newer one | Closed | `viewer_controller.cpp:884`, `:1513` |
| F3 full detail of a pinned photo can take long | Left open, with a reason in the handoff. I agree | |
| T1 two short limits with the start of a process | Closed, 6 seconds | `tests/animation_stream_tests.cpp`, `decoderFails_data` |
| B3 evidence that the tests can fail | Closed for all but the test that was corrected last, see N2 | The table in the handoff has 139 rows |

## Findings, none of them blocks

### N1. Full detail that waits has no place, so large thumbnails can go before it (low)

`src/app/viewer_controller.cpp:1509-1524`, `src/app/thumbnail_service.cpp:150-153`, `:124-136`.

A first picture that waits holds a place of 0 bytes now. Full detail that waits in `refineWhenAdmitted` holds none. This order of events leaves it waiting:

1. Photo A shows its scaled picture. Its full detail books 240 MiB, and is refused because large thumbnail T1 runs. T1 is stopped.
2. T1's process needs longer than half a second to end, for example in a read from a slow network drive. The pause is over.
3. No photo is being decoded, so large thumbnail T2 starts, if it fits beside T1's share.
4. T1 ends. There is no room for A beside T2. A doesn't ask the scheduler again, so nothing gives way.
5. T2 ends, and `finish` starts T3 in the same call, before A hears that there is room. This goes on until no large thumbnail is left.

A stays visible, scaled, and nothing wrong is said. The approved `bf57a400` does the same, and it needs a process that is slow to end. So it doesn't block.

**Smallest fix:** take `waitingPlace` in `refineWhenAdmitted` too. `decode()` begins with `stopWaiting()`, which would drop it too early, so `resume` has to move it into a local variable first, as `endWaiting()` does. `resume` also lets it go when full detail is no longer wanted, and `cancel()` does so already. `fullDetailStartsNoDecoderUntilThereIsRoom` then has to expect one more job. This isn't the case that the handoff decides under F3: there the pinned photo tries again after pauses of up to a minute, here the wait ends with one large job.

### N2. The test that was corrected last has no run yet, and no fault of its own (low)

`tests/decode_tier_tests.cpp:1235-1275`. By reading, the two rows still prove that the step waits:

- The photo before holds exactly 240 MiB, which the test checks. The first step of the next photo is 4096 x 4096 now, 64 MiB, so it can't fit in the 256 MiB.
- The test needs a refusal by the scheduler, then `loading` without a picture and without a message. A step that gives up at once says `open-failed`, and a step that fits is never refused. Both turn the row red.
- In the row that hangs, the 5 seconds pass with the same number of decoders. So none is started in vain. In the other row that check says little, because no time passes before it.

But no row of the fault table names this test, and run 7 shows its old form red in the setup. Fault 96 wouldn't reach it, because the wait for stopped decoders (`viewer_controller.cpp:1718`) catches this case first. **Smallest fix:** one more fault that switches off both waits (`:1718` and `:1729`), against "the first step". It should fail with one `open-failed` in `told`.

### N3. A sentence in the contract is too low (documents)

`docs/contracts/DECODE-TIER.md:281`: "Reads that run at once can take up to 16 MiB more than they share." That holds for a photo of which the codec keeps nothing. With `held`, the booking stops at 240 MiB while the real use is higher: the handoff measured 785 MiB for 67 megapixels in progressive CMYK. The check of free memory asks for all of it, so the code is right. **Smallest fix:** add "and what the codec keeps beyond that, which the check of free memory counts".

### N4. The list for Windows isn't complete (documents)

Missing from "What Windows has to show" in the handoff:

- `thumbnail_service.cpp` includes `windows.h` now, through `decode_client.hpp` and `transfer_segment.hpp`. I found no name in it that the Windows macros would change.
- `fs_watch`, `largeThumbnailNeedsFreeMemory`: the real decoder with made-up memory figures.
- `failed_open_ui`, `theLargestPhotoOpensBesideAThumbnail` and `aSmallDecoderThatHangsHoldsNothingUp`.
- `decode_tier`: `aStepWaitsForTheDecoderBeforeIt`, `aPhotoWaitsForALargeJob` and `theLargestPhotoLeavesRoomForSmallJobs`.
- The time of `decode_tier`. It took 265 seconds on Linux, with two rows that ran into their limits, after 146 in run 4. Its limit is 600. `failed_open_ui` took 193 of 700.

### N5. Very large PNG, TIFF and WebP: the first picture comes later while a large thumbnail runs (low)

`src/worker/main.cpp:145-158`, `src/app/viewer_controller.cpp:1682-1687`, `:1729`.

These formats can't be scaled while they are read, so the first step is the whole photo, on any screen. A thumbnail of such a file over 33.5 megapixels books more than 128 MiB now. A photo of that size needs more than 128 MiB too, so the two never fit together. Each photo that is opened while such a thumbnail runs is refused first. Then the thumbnail is stopped, and the photo's decoder starts a second time. With `bf57a400` the thumbnail booked 256 KiB, and both ran side by side.

- **Who notices:** a folder of such files, while its thumbnails are still being made. The price is the end of one process and the start of another, for each such step. A photo of 24 megapixels still fits beside a thumbnail of up to about 43 megapixels.
- **Why it doesn't block:** the memory of both wasn't counted before, and large progressive JPEG files already work this way. In all other cases the first picture is as early as before.
- I can't say how long it takes without a run. It is worth a look on Windows, where a process takes longer to start. If it shows, the decoder could be kept waiting for its room instead of being started again. That is a change of its own.

### N6. Full detail can cost one more start of a decoder (no change needed)

Full detail starts 150 ms after the scaled picture. In that gap a large thumbnail can start, which is then stopped for it. `bf57a400` did the same. N1's place only covers the gap if it is taken when the scaled picture is shown.

## Admission

Followed through each way in and out:

| Case | Result |
| --- | --- |
| Booking | `min(bytes + held, 240 MiB)`. The client, the viewer's own check of room and the thumbnails all use `bookedBytes`. Two that book 240 MiB never run together. Smaller ones can, if the sum fits |
| Small jobs beside it | At most two background jobs, of 256 KiB at most. They always fit |
| Success, refusal, cancel | The lease goes with the process, in `finished`, in `cancel` or in `retireIoProcess`. The share of the pixels replaces the first lease of 0 bytes, so nothing is booked twice |
| The worker dies or hangs | The deadline stops it. Its share stays booked until the process has ended, and is then given back once |
| Another photo, or the window is closed | `cancel()` drops the wait, its timer, its place and the wake-up. The destructor calls `cancel()` |
| The place | Taken before the decoder is stopped. Held until the next decoder has a lease of its own. It books nothing, so it can't keep the photo itself out |
| Room comes while the wait is set up | Not missed: the end of the own decoder looks for room once more |
| Nothing frees the room | 5 seconds, then the message about memory, then tries after 2, 5 and 15 seconds |
| Started twice | `endWaiting` empties what waits before it decodes, and `decode()` ends any older wait. Full detail starts only if nothing is being decoded |
| A large thumbnail that is held back | The pause, the end of a photo, the end of another large one and any lease that is given back each wake the queue |

I looked for an order of events that leaves a first picture waiting beside free room, or that books twice, and found none. For full detail there is N1.

## Speed

- **The first picture** is as early as before, except in N5. A photo over 240 MiB is earlier: it no longer fails beside a small job.
- **Neighbours that are read ahead** are stopped when a photo opens, and none starts while it waits.
- **Small thumbnails** go before large ones, and run beside one on an SSD. On a hard disk or a network drive there is one place, so a large one that has started holds them up until it is done, as before.

## A late answer or wake-up

- All three places that raise the generation call `cancel()` next, so the wake-up for full detail is always disconnected with its photo.
- A call that is already on its way finds another generation, and returns before it touches the connection of the present photo.
- With the same photo loaded again, such a call finds a decode running. It ends the connection then, which is right, because that decode makes its own if it is refused.
- No test covers this order, as the handoff says. I accept that: the fix is two lines, and a test would have to hold an event of the queue back.

## The worker's answers

- `held` of a thumbnail has to be 1 byte to 1.25 GiB, and may be said once. Anything else ends the worker and fails that job. The sum with the pixels can't overflow.
- Width, height and number of bytes are checked against the size that was asked for, before the pixels are taken.
- For photos nothing changed: sides, bytes, tier and `held` are checked before anything is booked.
- `memoryAllowance` moved into the header unchanged. Its hook for tests depends on a macro. Each program builds the source files that use it itself, with one setting for all of them, and the two shared libraries have none of them. So no program mixes two versions.

## Tests

- **Faults.** The table has 139 rows, as it says. I compared 30 with the code and the test: 13, 57, 75, 76, 77, 80, 82, 83, 84, 85 (both), 88, 90 (both), 91 (all four), 93, 94, 95, 96, 107, 108, 109 (both), 110, 111, 112 and 113. Each message fits its aim, and the numbers in them can be worked out from the code. 90 fits `aLargePhotoThatEndsLate` only if the fault takes both pauses away.
- **Fixed sleeps.** None without a reason. The three new "nothing may start" or "it stays" are bounded waits with `sleep-ok`. New deadlines are 10 or 20 seconds.
- `longDocumentOnASlowDrive` keeps a limit of 5 seconds for one answer, with the start of the process in it, because the whole search of 6 seconds has to be longer. If it flakes on Windows, raise both numbers.

## Grant

The 13 files are in the grant, or are named in the handoff with a reason. `main` at `d3abeefe` merges into this head without a conflict.

## Before the merge

1. `decode_tier` on Linux, on the head with `main` in it. It has to be all green. Recommended with it: the fault of N2.
2. The first compile and full run on Windows, with the handoff's list and N4.
3. The merge of `main` (batch 18) isn't part of this review.

## Confirmation of the fixes

**Verdict: APPROVED, by reading only,** for head `6fbfd34c9aa6ee3f411997cec5419bc6063c55d0`. Scope: `git diff e4336dfc 6fbfd34c`, 4 files. Line numbers below are those of this head. Same reviewer, and nothing was built or run.

| Point | State |
| --- | --- |
| N1 | Closed. `src/app/viewer_controller.cpp:1510`, `:1518-1520`. While full detail waits, a photo counts as being opened, so no large thumbnail starts, also if a stopped process is slow to end |
| N2 | Closed by fault 115, once it has run. It has to switch off both waits, or the test passes |
| N3 | Closed. The sentence agrees with the code |
| N4 | Closed. All the points are in the list, with a measurement for N5 |
| N5 | Stays as it is for 1.0, as the lead decided. The cost is measured on Windows |

**The place of full detail:**

- **Lost too early?** No. `resume` keeps it while there is no room, and holds it in a local variable until the decoder has a lease of its own. Any other decode of the same photo drops it and takes its own lease in the same call.
- **Kept for ever?** Not beyond the photo. It goes when full detail starts, when it is no longer wanted, and with `cancel()`, so also when the photo is left or the window is closed.
- **Held twice?** No. Each decode drops the old place before it can be refused and take a new one. The local one ends with the call.
- **A first picture that waits by then** keeps its place: `resume` ends its own connection and returns. A late answer for an earlier photo returns before it touches anything.
- **No deadlock:** the place books nothing, and nothing that full detail waits for needs it to go.

**The test and its faults.** `fullDetailStartsNoDecoderUntilThereIsRoom` counts three jobs for photos while full detail waits, still three after small jobs have ended, and one at the end. Without the place (114) the count is two at the first check. If it goes when something small ends (116), the count is two at the second check at the latest. Both can fail.

**Two small notes, none of them blocks:**

- This place has no time limit, and the contract says so. It also holds back the reading of tags in the background. So if a stopped process never ends, for example on a dead network drive, tags of the folder aren't read until the user moves on. Nothing has to change for 1.0.
- The handoff says that a test with one such start takes about 0.03 seconds on Linux. I found no output for that number.

**Before the merge:** `decode_tier` all green on Linux with `main` in it, faults 114 to 116 with their messages in the table, and the first run on Windows.
