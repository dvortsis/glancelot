# D1B review, round 2 (PR 130)

**Verdict: CHANGES REQUIRED.** The fixes are good: nearly all points of the first review are closed, and the three merges are right. Two things are still needed. Large progressive JPEGs can now be refused for lack of memory although there is enough (N1). And the evidence that the new tests can fail is still missing (B3).

- Reviewed head: `9eb4c86a8364afda5bcc36063ab9b21ca7de3c8c` (`claude/d1b`)
- First review: `D1B-REVIEW.md` on `claude/review-d1b`, of `579cae25`
- Read: the fixes `ed50b347`, `6d7c7429`, `7f5e1d6a` and `058539bc`, and the hand resolutions of the merges `6d3882b0`, `40207f60` (PR 118) and `9eb4c86a` (`main`)
- PR 118 (`3c8781e9`) is part of this branch and still open. It is reviewed separately, and has to land first or together with this one.
- Reviewer: fresh context, no part in the packet. **By reading the code only.** Nothing was built or run. The Linux run of this head is still to come.
- 2 findings were sent to the lead. They don't block, and are not described here.

## Must be fixed

### N1. A large progressive JPEG is refused while any small job runs (medium, new with `ed50b347`)

`src/app/decode_client.cpp:248`, `src/app/viewer_controller.cpp:836-840` and `:1662-1700`, `src/app/io_scheduler.cpp:98-112`.

The admission now books the pixels and what the codec holds, in the pool of 256 MiB that all reads share. The scheduler lets a photo over the limit in only if nothing else is booked. Thumbnails (`src/app/thumbnail_service.cpp:223`) and the reads of tags for the folder list (`src/app/metadata_keys.cpp:356`) book in the same pool.

Scenario: the filmstrip is making thumbnails, and the user steps to a progressive JPEG of 45 megapixels with full colour (4:4:4). The codec holds about 270 MB of it. One thumbnail is booked, so the photo is refused. The canvas is emptied, and the status says that there isn't enough free memory and that other programs should be closed. That isn't true. The photo is tried again after 2, 5 and 15 seconds, and each try can meet the next thumbnail.

Which photos, estimated from the formula in `jpegHeld` and the size of the first step:

| Progressive JPEG | Refused from about |
| --- | --- |
| 4:4:4 | 37 to 43 megapixels |
| 4:2:2 | 56 to 64 megapixels |
| 4:2:0 | 75 to 86 megapixels |

The behaviour itself is known: `theLargestPhotoWaitsForAThumbnail` in `tests/failed_open_ui_tests.cpp` expects it for a photo of exactly 67 megapixels, the largest one. What is new is that it reaches ordinary photos, which opened before this commit. No test covers it with `held`.

Full detail has the same cause from about 27 megapixels (4:4:4) or 38 (4:2:0). There it only waits, without a message. But `refineWhenAdmitted` (`viewer_controller.cpp:1471`) starts a new decoder process each time a small job ends, until one gets in.

Simplest fix: limit only the held part of what is booked, so that a little room stays for small jobs:

`booked = bytes + min(held, max(0, limit - 16 MiB - bytes))`

- Use the same number in the admission and in `probedBytes`, so that `roomForProbed` agrees with it.
- The check of free memory (`fits`) goes on with the full need. So a PC that really has too little memory still says so.
- Two large decodes still can't run together. So the admission still counts what the codec holds, as the lead decided.
- Nothing changes for a photo without `held`, so the test above stays as it is.

Test: hold a booking of 256 KB while a photo opens whose `held` is over the limit. It is shown, without a message.

### B3. Still no evidence that the new tests can fail

`docs/handoff/D1B-HANDOFF.md` hasn't changed since the first review. It says that the present head hasn't been compiled or run (line 3), and that none of the deliberate faults has been tried (line 103). It names a function that has another name now (`jpegIsBuffered`), and doesn't mention the new tests, `held`, or the measured memory.

Needed before the merge:

- For each deliberate fault: the test function, the data row and the message of the failure. One fault for each limit, not one for several. The new ones belong to it too: the search for pages in steps, the turned pages, `held` and its range, a picture without memory, and the two limits of a thumbnail.
- The Linux result of the exact head.
- The handoff brought up to that head, with the measured memory in place of the estimates.

## The points of the first review

| Point | State | Where |
| --- | --- | --- |
| B1 pages on a slow drive | Closed | `src/worker/animation_reader.hpp:189-194`, `:213-229`, `:236-247`; `src/app/animation_stream.hpp:179-183`. `open` looks for two pages and goes on for 50 ms at most. Then `count` and `read` go on in short steps. Tests: `findsPages`, `looksForPagesInSteps`, `longDocumentOnASlowDrive` |
| B2 memory of the codec | Partly | `src/worker/main.cpp:91-141`, `src/app/decode_client.cpp:220-230` and `:248`. It is said, checked and counted, and the formula agrees with the measurement (0.4 to 1.2 GB at 134 megapixels). How it is booked leads to N1 |
| B3 finer faults | **Open** | See above |
| S1 turned pages | Closed | `src/worker/animation_reader.hpp:149`. The test compares page 1 with the photo in all 8 orientations |
| S2 size of a page before memory is taken | Closed | `src/worker/animation_reader.hpp:80-104`, `src/worker/picture_reader.hpp:210` |
| S3 no memory said as damage | Closed | `src/app/animation_stream.hpp:189`, with its own problem "memory". See L1 for a small rest |
| S4 number of pictures | Closed | It stays with the photo in the cache (`src/app/decode_cache.hpp:24`) |
| S5 very long delays | Closed | `src/app/animation_stream.hpp:107` and `:201` |
| T1 animated WebP | Closed | Rows for 1 and 3 pictures |
| T2 colours in separate scans | Closed | Row "colours apart" |
| T3 short deadlines | Closed | 10 seconds |
| T4 time and memory of `largestPictures` on Windows | **Open** | Needs the first Windows run. Doesn't block this review |

## Doesn't block

- **L1** (`src/app/animation_stream.hpp:205`). If the viewer itself has no memory for its copy of a picture, the picture counts as damaged. Check the copy for null and use the problem "memory".
- **L2** (`src/worker/animation_reader.hpp:236-247`, `src/app/animation_stream.hpp:179-183`). A jump to a page that isn't found yet searches until it is there, even if the user goes back to page 1 meanwhile. Closing the document stops it at once.
- **L3** (`src/app/io_scheduler.cpp`, the part for prefetch). The next photo is never read ahead if its booking is over the limit, but a process is started for it each time. The fix of N1 helps here too.
- **L4** (`tests/animation_stream_tests.cpp`, `decoderFails`). The rows "says nothing" and "a line without end" wait for the deadline of 10 seconds three times each, and the slow document takes 12 seconds or more. I estimate 130 to 140 seconds for the program on Linux. The limit is 240 seconds, and the rule is about 200. Look at the time of the first Windows run.

## The merges

No fault found.

- `6d3882b0`: the functions that read pictures moved to `src/worker` with everything that `main` had changed in them. The checks of sizes went with them.
- `40207f60`: the hooks and helpers of the tests of PR 118 are put together rightly.
- `9eb4c86a`: the helpers for long paths of PR 114 reach every path that goes to the decoder process: photos, thumbnails, and animations (`src/app/animation_stream.hpp:141`). The worker opens all files with the shared read of `main`. Both added lines in `CMakeLists.txt` are kept.
- The step without a folder listing (PR 123) and the thumbnails are the code of `main`. The resolutions didn't touch them.

Files outside the queue row: the handoff names them, with the lead's grants for part 3.

## What the viewer still reads itself

No picture data. No Qt image reader is left in the viewer process. It still reads:

- tags in the first 256 KiB of the photo, with the app's own parser. For RAW files based on TIFF that includes the size
- tags in the first 64 KiB of the files in a list, for sorting and ratings (`src/app/metadata_keys.cpp`, from `main`)
- the colour profile of the monitor
- the answers of the decoder process, and its finished pixels

## Also checked, by reading

- **Answers.** Version, id, kind, number, sides and bytes are checked before memory is taken for a picture, and so are `held`, `pictures`, `format` and `orientation`. Late answers and answers for an older photo are dropped.
- **Processes.** A process that hangs is stopped after 15 seconds, or at once if the file is closed. That also holds while pages are counted. Nothing waits on the interface thread.
- **Speed.** A photo needs as many processes as before. The probe of a JPEG also walks its markers, a few small reads. An animation or document needs one process more, and one question and one copy more for each picture that is shown. A page is opened directly now, and not by walking over all pages before it.
- **Picture.** Animations and pages get the same colour conversion as photos. Delays are kept up to the longest one that a GIF can ask for.
- **Windows.** I found nothing that the compiler would refuse, and no handle that is left open.
- **Tests.** No fixed sleep without a reason. Deadlines are 10 seconds or more. All files are in temporary folders of their own.

## Not verified

- This head hasn't been compiled or run, as far as the branch shows. On Windows, no commit of the packet has.
- N1 comes from the code. It was not seen in a run.
- The times of the tests, and the memory of `largestPictures`, on Windows.
- Real network drives, and a drive that goes away while a document is open.

**To approve:** the fix of N1 with its test, the list of faults with results, a green Linux run of the exact head, and the handoff brought up to date. The next review only needs to read that difference.
