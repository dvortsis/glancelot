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

**Smallest fix:** take `waitingPlace` in `refineWhenAdmitted` too, and let it go in `resume` after the decode has started, and in `cancel()` through `stopWaiting()`. `fullDetailStartsNoDecoderUntilThereIsRoom` then has to expect one more job. This isn't the case that the handoff decides under F3: there the pinned photo tries again after pauses of up to a minute, here the wait ends with one large job.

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

### N5. Two notes on speed (no change needed)

- Full detail starts 150 ms after the scaled picture. In that gap a large thumbnail can start, which is then stopped for it. So in a folder with many such thumbnails, full detail costs one more start of a decoder. N1's place doesn't cover the gap, unless it is taken when the scaled picture is shown.
- A very large PNG, TIFF or WebP thumbnail books its pixels now. On a 4K screen the first picture of a photo can need more than what is left beside it. Then it waits until the thumbnail's process is stopped, and starts its decoder a second time. Before, both ran at once, without the memory being counted.

## Admission

Followed through each way in and out:

| Case | Result |
| --- | --- |
| Booking | `min(bytes + held, 240 MiB)`. The client, the viewer's own check of room and the thumbnails all use `bookedBytes`. Two large ones never fit together |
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

## A late answer or wake-up

- All three places that raise the generation call `cancel()` next, so the wake-up for full detail is always disconnected with its photo.
- A call that is already on its way finds another generation, and returns before it touches the connection of the present photo.
- With the same photo loaded again, such a call finds a decode running. It ends the connection then, which is right, because that decode makes its own if it is refused.
- No test covers this order, as the handoff says. I accept that: the fix is two lines, and a test would have to hold an event of the queue back.

## The worker's answers

- `held` of a thumbnail has to be 1 byte to 1.25 GiB, and may be said once. Anything else ends the worker and fails that job. The sum with the pixels can't overflow.
- Width, height and number of bytes are checked against the size that was asked for, before the pixels are taken.
- For photos nothing changed: sides, bytes, tier and `held` are checked before anything is booked.
- `memoryAllowance` moved into the header unchanged. Its hook for tests depends on a macro, and no program mixes files built with and without it.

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
