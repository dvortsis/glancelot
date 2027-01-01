# D1B review, round 3 (PR 130)

**Verdict: APPROVED, by reading only.** N1 and L1 to L4 are closed. I found nothing that blocks. The test runs are still missing and have to be green before the merge; they are listed at the end.

- Reviewed head: `bf57a400441a3063aac8f0350cc1b6ed2491625f` (`claude/d1b`)
- Scope: `git diff 9eb4c86a8364afda5bcc36063ab9b21ca7de3c8c bf57a400441a3063aac8f0350cc1b6ed2491625f`, 14 files, with the code around it
- Second review: `D1B-REVIEW-R2.md` on `claude/review-d1b-r2`
- Reviewer: fresh context, no part in the packet. Nothing was built or run.
- One finding was sent to the lead. It doesn't block, and is not described here.

## The points of the second review

| Point | State | Where |
| --- | --- | --- |
| N1 a large progressive JPEG refused beside a small job | Closed | `src/app/io_job_lease.hpp:21-24`, used in `decode_client.cpp:248` and `viewer_controller.cpp:1772`. The check of free memory still gets the full need (`decode_client.cpp:245`, `viewer_controller.cpp:1774`) |
| N1 a decoder for each small job that ends | Closed | `viewer_controller.cpp:1507-1520`: full detail starts only when its booking has room. A first step that waits does the same (`:858`) |
| L1 no memory for the viewer's own copy | Closed | `animation_stream.hpp:214-215` |
| L2 a jump to a page can't be left | Closed | `animation_stream.hpp:187-191`, `:702-707`. The process keeps the pages it has found, and the next request follows a complete answer |
| L3 a neighbour asked again at each visit | Closed | `viewer_controller.cpp:901-905`, `:908`, `:914-927`. See "What is remembered" |
| L4 two slow rows | Closed | `decoderFails` sets the limit through the hook only. The default stays at 15 seconds. See T1 |
| B3 evidence that the tests can fail | Open for the lead | The handoff now names function, row and message for each fault. 40 of 127 rows say "Not run yet" |

## Booking and waiting

Checked by following each path:

- **Two large photos.** Each books 240 MiB, so they never run together. The second one waits, and starts when the first one's process has ended.
- **A large photo and endless thumbnails.** Small jobs book 512 KiB at most: two background jobs of up to 256 KiB. That always fits beside 240 MiB.
- **Wake-ups.** `wait` sets what is waiting before it stops its own decoder, and that stop ends in another look for room (`viewer_controller.cpp:1709-1713`, `:861-868`). So a job that ends in between isn't missed. Full detail listens first and looks afterwards (`:1516-1519`).
- **Leaving while it waits.** `cancel()` drops the wait and its timer (`:882`). `decode()` checks the generation and the path first (`:1639`).
- **Closing the window while it waits.** The timer and the connections belong to the controller. Nothing is waited for.
- **Shares are given back** when a job finishes, is postponed, is stopped, fails, or its process dies (`thumbnail_service.cpp:84-106`, `:123-166`; `decode_client.cpp:114-139`). If a process is slow to end, its share stays booked until it has ended.
- **The interface thread** waits for nothing new. `tryAdmit` is called without a lock held, and its signal is sent after the lock is released.
- **Thumbnails of large photos** come after the others, one at a time. Each thing that can hold one back wakes the queue again: the pause by its timer, a photo and a full pool by `admissionAvailable`, another large one when it finishes.

## Doesn't block

### F1. A photo that waits can be overtaken by a large thumbnail (low)

`src/app/viewer_controller.cpp:1709-1713`, `src/app/thumbnail_service.cpp:149-166`.

While a photo waits for room, it has no lease, so `aloneMayStart` doesn't see it. Two ways lead there, and both need a stopped process that is slow to end:

- A large thumbnail was stopped for the photo, and its process takes longer than the pause of half a second. `1e192da3` starts the pause again at the end of the process, but the first pause is over before that. The next large thumbnail then starts if both bookings fit, which they do for about 64 to 128 MiB each.
- The photo waits for a stopped read-ahead. No large thumbnail was running, so there is no pause at all.

The photo then finds no room when the slow process ends. It asks for none again, so nothing gives way. After 5 seconds the message about memory appears, which isn't true. The photo is tried again 2 seconds later, and then the thumbnail gives way.

Smallest fix: hold a lease of 0 bytes with the priority of a photo while `afterEnding` is set. Take it in `wait`, and drop it in `stopWaiting` and `endWaiting`. Then no large thumbnail and no read-ahead starts meanwhile, and the booked bytes stay the same. `aLargePhotoGivesWay` uses a thumbnail that books 240 MiB, so it can't show this; a test needs two of 100 MB and a process that ends late.

### F2. An old wake-up could end a newer one (very low)

`src/app/viewer_controller.cpp:1510-1518`. `detailWake` is one connection for all photos. A call that was queued for the photo before would disconnect whatever is in it. In the order I followed, the decoder of the new photo's first step ends well before its full detail is refused, which clears the old connection. So I found no real way to it. One line makes it certain: disconnect `detailWake` in `cancel()`.

### F3. Full detail of a pinned photo can take long (low)

`src/app/viewer_controller.cpp:1444-1449`, `:622-625`. If it is refused, it tries again after 2 seconds, then less often. Each refusal stops a large thumbnail, but the pause is over before the next try. In a folder with many such photos, full detail can come only after their thumbnails. The pinned photo stays visible, scaled, and nothing wrong is said.

### T1. Two short limits include the start of a process (low)

`tests/animation_stream_tests.cpp`, `decoderFails`, rows "says nothing" and "answers something else": 3 seconds for an answer, with the start of the process in it. `longDocumentOnASlowDrive` has 5. On a busy Windows machine a slow start would look like a failure. If one of them flakes, raise it to 5 or 10 seconds; the time limit of the program has room for that.

## A photo over 240 MiB of pixels

Who is affected, by the code:

| Pixels | Refused at once by |
| --- | --- |
| 240 to 255.5 MiB (63 to 67.0 megapixels) | Only another large job, such as a large thumbnail that is already being stopped |
| Over 255.5 MiB (67.0 to 67.1 megapixels, such as 8192 x 8192) | Also ordinary thumbnails and reads of tags |

**Would the same quiet wait cover it?** For the first row, yes: remove `besideSmallJobs()` from the condition at `viewer_controller.cpp:1725`. For the second row, not always. A thumbnail that is done starts the next one in the same call (`thumbnail_service.cpp:124-136`), before the photo hears that there is room. In a large folder the wait can therefore pass without any room, and the untrue message comes 5 seconds later.

**The smallest change that covers both** is in `bookedBytes`, and leaves the 16 MiB free in every case:

`booked = min(bytes + held, limit - 16 MiB)`, and for a limit of 16 MiB or less `bytes + held`, as some tests set one of 4 KiB.

- Up to 240 MiB of pixels nothing changes.
- Above that, a photo opens beside small jobs at once, without a message. Beside a large job it waits quietly, as the others do. `besideSmallJobs` is then always true and can go.
- Two large photos still never run together. The check of free memory still gets the full need.
- The price: up to 16 MiB more than the 256 MiB can be in use.
- `theLargestPhotoWaitsForAThumbnail` in `tests/failed_open_ui_tests.cpp` expects the message. It would have to expect the photo instead. The contract's line about admission changes too.

This is how `main` behaves as well, so it doesn't block. I recommend it together with F1, as a small follow-up.

## What is remembered

- **One neighbour**, by path, size and time of change (`refusedAhead`). So it can't grow.
- A change of the file makes a new stamp, and the neighbour is asked again. If memory was the reason, the present memory is compared with what it needs. A refusal by the scheduler, a file that changed and a file that couldn't be read aren't remembered.

## What it costs

| Case | Extra |
| --- | --- |
| Step to the next photo | No process, read or wait |
| Reading ahead into the next folder | One look at the neighbour's size and time, on a background thread |
| Thumbnail of a JPEG up to 8 megapixels, or of another format | Nothing |
| Thumbnail of a larger JPEG | A few small reads of its markers, which the codec has just read too |
| Thumbnail of a large progressive photo, from about 22 megapixels with the usual colours or 11 with full colour | One more request, with its header read twice. No extra process |
| The same on a hard disk or a network drive | It has the only background place, for up to 24 or 9 seconds |
| An animation or document that waits | A short look ten times a second, and none while it reads or after its process has ended |

## Tests

- I followed each new assertion to the code that it guards. Each can fail, as far as reading shows. The runs of the faults have to confirm it.
- No fixed sleep without a reason. Each "nothing may start" is a bounded wait with its `sleep-ok`. Deadlines of the tests are 20 seconds.
- Not covered: a stopped process that needs longer than the pause (F1). The handoff says so.
- **Times, estimated:** `animation_stream` about 90 to 110 seconds after 133. `decode_tier` about 160 to 175 after 146, so it comes close to 200.
- `tests/distinct_names_tests.cpp` and `tests/long_paths_tests.cpp` only pass the size on, and check the size of the file in addition. The comparison of the displayed size now checks what the test itself passed in. That is harmless, because other tests check the size that the decoder says.

## Windows

By reading, I found nothing that the compiler would refuse, and no handle that stays open. The diff adds no branch for Windows.

## Documents

The contract and the handoff agree with the code. The handoff names what hasn't run.

## Open for the lead

1. The full list on Linux at `1e192da3`, whose code is that of the reviewed head.
2. The 127 deliberate faults at the same commit, and the new tests on `9eb4c86a`.
3. The first compile and run on Windows, with the points under "What Windows has to show" in the handoff, and the times of `animation_stream` and `decode_tier`.
4. The decision about photos over 240 MiB, and whether F1 goes in with it.
5. PR 118 lands first or together with this one.
