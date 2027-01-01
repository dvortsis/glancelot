# D1B review (PR 130)

**Verdict: CHANGES REQUIRED.** The boundary itself holds: no Qt image reader is left in the viewer process, and the viewer checks what the decoder process answers. Three things block: long documents on a slow drive lose their pages, the memory of a large progressive JPEG isn't counted, and there is no evidence yet that the new tests can fail.

- Reviewed head: `579cae259d7e799cc341cf921efd7fcfda12f15b` (`claude/d1b`)
- Base: `8b65c5b31c3ef60282bf62e127d667d5dd177b16` (PR 118, reviewed separately)
- Reviewer: fresh context, no part in the packet. By reading the code, plus the lead's Linux run of the head and one Linux run of my own with extra tests.
- 2 findings were sent to the lead. They are not described here.

## Must be fixed

### B1. Pages of a long document are lost on a slow drive (medium, new in this packet)

`src/worker/animation_reader.hpp:168`, `src/app/animation_stream.hpp:239` and `:616`.

`open` counts all pages of a TIFF file before it answers, and that takes some reads for each page. The base did the same count without a time limit. Now the answer has to come within 15 seconds, or the process is stopped.

Scenario: a scanned document with 1,000 pages on a network drive where the count takes 20 ms a page. After 15 seconds `begin()` makes it a still picture. The status says that the decoder stopped and the file may be damaged. Opening it again does the same. The figure of 20 ms is an example, not a measurement.

Simplest fix: `open` looks only for a second page (`hasSecondPage` is there already) and answers with count 0. `count` then goes on in short steps, as for GIF. Test: a document whose count takes longer than the deadline still shows its pages.

### B2. The memory of a large progressive JPEG isn't counted (medium; there before, doubled here)

`src/worker/main.cpp:201` and `:355`, `handlers.fits` in `src/app/viewer_controller.cpp`, `src/app/decode_client.cpp:244-250`.

The viewer admits a decode by the size of its result. For a JPEG that the codec has to keep whole, the comment in the code itself says up to 8 bytes for each pixel of the source. A progressive photo of 134 megapixels in a window of 1,024 pixels is admitted as about 16 MiB (4 MiB, four times), and the process can take about 1 GiB. The limit was 67 megapixels before.

Scenario: a PC with little free memory opens such a photo. The check that should say "There isn't enough free memory" passes. The codec then fails, and the status calls the photo damaged; or other programs are pushed out of memory.

Simplest fix: `probe` also says what the codec will hold (0 unless `jpegIsBuffered`), the viewer checks the range of that number, and `fits` and the admission add it. The contract wants the hard cap set by a measurement. That one is queued and has no result yet: put its numbers into the handoff, and lower the two limits if they are higher than estimated.

### B3. No evidence that the new tests can fail

The handoff says so itself. Four runs with changes are queued. Each puts many changes into one build, so a red program proves little: for each row of the handoff's tables, name the test function and data row that failed, and its message. The handoff also still says that the head was never compiled; it has been, see "Checked".

## Should be fixed here

- **S1. Pages of a turned TIFF aren't turned (medium, there before).** `src/worker/animation_reader.hpp:133-139` never calls `setAutoTransform(true)`; `decodePhoto` does. So for a two-page TIFF with orientation 6, the photo comes upright, and is replaced by the unturned page 1 a moment later. Info says "Rotated 90° CW". Fix: `reader.setAutoTransform(true)` in the constructor of `Reading`, with a test that compares page 1 with the photo. Shown on Linux: for a stored size of 40 x 10 with orientation 6, the photo is 10 x 40 and page 1 is 40 x 10.
- **S2. PR 118's check of sizes is needed here in two places (low).** `mostBytesOf` in `src/worker/animation_reader.hpp:80` and `emptyPicture` in `src/worker/picture_reader.hpp:200` still multiply first. A page of 2^31-1 by 2^31-1 pixels overflows; on Linux `mostBytesOf` gave -17,179,869,180. The viewer limits the number it gets, and Qt refuses the picture, so only the bookkeeping of held memory is wrong. Both functions have moved, so a merge with `c081427a` can lose the fix without a sign. Take over `mostHeldForPage` and the change in `endPatience()` too.
- **S3. The wrong reason when memory is short (low).** `src/app/animation_stream.hpp:178`: if the segment can't be created, the status says that the decoder stopped and the file may be damaged.
- **S4. No message for an animation from the cache (low).** `src/app/viewer_controller.cpp:670`: such a photo has `shownPictures` 0, so if its decoder fails, nothing is said. Fix: keep `pictures` in `DecodeFacts` beside the other facts of the file. The set `singles` isn't needed then.
- **S5. A delay isn't limited (low).** `src/app/animation_stream.hpp:187` takes any positive number. At speed 0.1, `interval()` turns a very large one into an `int` that can't hold it. Limit it to what GIF allows, 655,350 ms.

## Tests

- **T1.** `theProbeSaysWhetherThereAreMorePictures` has no animated WebP. If the probe said 1 for it, such files would never play, and no test of the probe would see it. Add a row. The answer is right today: `oneOrSeveral` gave 2 for one in my run.
- **T2.** No row has a JPEG with its colours in separate scans, which the limit names.
- **T3.** `decoderFails` gives each answer 3 seconds, and the first one includes the start of the process. On a busy Windows machine that can be too short, and the row then fails for another reason. Take 10 seconds; only two rows wait for it.
- **T4.** `largestPictures` handles 64 pictures of 256 MiB. Look at its time and memory in the first Windows run (limit of the program: 240 seconds, 71 on Linux).
- I found no new test that is skipped silently, and no fixed sleep.

## Checked, no finding

- **Readers left in the viewer:** none, in `app`, `src/app`, `src/core`, `src/render`, `include` and `ui`. QML images come from resources or from the thumbnail service, which gets checked pixels from its process. The clipboard is only written. RAW previews are taken out in the decoder process. `QColorSpace::fromIccProfile` reads the monitor's profile only.
- **What the viewer still parses itself:** the tags in the first 256 KiB of each photo, with the app's own parser (`readMetadata`). The contract allows it. So "never in the viewer" is true for pictures, not for tags.
- **Answers of the animation process:** version, id, kind, number, sides, and bytes against the segment and 256 MiB are checked before use. A late answer to an earlier request is dropped. Text goes no further than fixed keywords.
- **Answers of the photo process:** the new fields are limited: `pictures` 0 to 2, `orientation` 1 to 8, `format` 8 characters.
- **Hangs and number of processes:** one animation process for each window, stopped within a wait of 10 ms, and never waited for on the interface thread. At most four threads are left behind.
- **Process starts:** none more for a photo with one picture, also from the cache.
- **Very large photos:** no Full is started, not beside its Fit, not after it, and not for a pinned photo. Prefetch still asks for Full, so it starts a process that is refused.
- **Linux, by the lead:** at the reviewed head 19 of 20 programs passed. `failed_open_ui` failed in `aChangeThatStaysUnreadableKeepsThePicture`, which is a known fault of that test, fixed on `main` in `58c35b71`.

## Unverified

- Windows: not compiled and not run. By reading I found nothing that MSVC would refuse.
- The memory measurement and the four runs with changes: no results when this was written.
- B1, B2, S3, S4 and S5 are from the code; no run has shown them.
- Smoothness of large animations, and a network drive that goes away.
