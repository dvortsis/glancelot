# D1B handoff

**The code is complete, and `main` with batch 18 is merged in** (`6da58a64`, no conflict). The fourth review approved `6fbfd34c` by reading. After that head only this merge, the time limit of `animation_stream` and this document are new.

The full list and the faults have run on Linux at `45060176` ("Results on Linux", runs 7 to 9). Two rows of `decode_tier` were red there because of an old expectation in the test. They are corrected in `41868cd3` and `566de138`. After `45060176` the app code of this packet changed in one place: full detail that waits has a place too.

Still to come: the full list on the merged head, with the faults 114 to 116, both queued on Linux. Then Windows, where nothing has been compiled yet ("What Windows has to show").

**Changes since `bf57a400`:**

| Point | Change | Test |
| --- | --- | --- |
| A photo over 240 MiB was refused while a small job ran | `bookedBytes` is `min(bytes + held, limit - 16 MiB)`, or `bytes + held` if the limit is 16 MiB or less. Every refused photo waits up to 5 seconds now, so `besideSmallJobs` is gone | `theLargestPhotoOpensBesideAThumbnail` (was `theLargestPhotoWaitsForAThumbnail`), `theLargestPhotoLeavesRoomForSmallJobs`, and the second row of `aSmallDecoderThatHangsHoldsNothingUp` |
| F1: a large thumbnail could take the room of a photo that waits | The photo keeps a place of 0 bytes (`waitingPlace`) until its decoder has one, or until it is left | `aPhotoWaitsForALargeJob`, with the new row "another photo"; `aLargePhotoThatEndsLate`, with a process that is slow to end |
| The same for full detail that waits (fourth review) | It takes the same place in `refineWhenAdmitted` and hands it to its decoder | `fullDetailStartsNoDecoderUntilThereIsRoom` |
| F2: a wake-up for full detail outlived its photo | `cancel()` disconnects `detailWake`. A call that is already on its way still arrives, so it checks the generation before it touches the connection, which can be the next photo's | None covers this order of events |
| F3: full detail of a pinned photo goes before further large thumbnails | **Left as it is**, see "Decisions taken" | |
| T1: room for the start of a process | 6 seconds instead of 3 for the two rows that wait | `decoderFails` |
| Limits for thumbnails | The memory check of reading ahead comes before a large thumbnail. Without room, that one fails without a message, and it is made when it is asked for again | `largeThumbnailNeedsFreeMemory` |
| The same, for other formats | A PNG, TIFF or WebP with more than 128 MiB of pixels (33.5 megapixels) is a large one too | `aThumbnailSaysIfTheCodecKeepsALot`, rows with 25 and 36 megapixels |

`DecodeClient::memoryAllowance` moved from `decode_client.cpp` into its header, because the thumbnail service is also built without that file. Its rule is the same.

**The fixes for the second review,** some of them changed again above:

| Point | Fix | Test |
| --- | --- | --- |
| N1: a large progressive JPEG was refused while a small job ran | `bookedBytes`: `bytes + min(held, max(0, limit - 16 MiB - bytes))`. `probedBytes` uses it too, and `fits` still asks for the full amount | `aPhotoThatKeepsALotOpensBesideASmallJob`, `twoPhotosThatKeepALotAreNotDecodedTogether`, `fullDetailStartsNoDecoderUntilThereIsRoom`, `theClientChecksWhatTheWorkerSays`, `aPhotoWaitsForALargeJob` |
| B3: this document | The table of faults names the function, the row and the real message. | |
| L1: no memory for the viewer's own copy counted as damaged | The message about memory | `noMemoryForAPicture` |
| L2: a jump couldn't be left | `read` asks after each `wait` whether the page is still wanted | `longDocumentOnASlowDrive` |
| L3: a process for each visit beside a photo that can't be read ahead | The answer is remembered for the file's size and time | `aNeighbourThatCantBeReadAheadIsAskedOnce` |
| L4: `decoderFails` waited 60 seconds for its limits | A short limit for the two rows that wait, through the hook. The limits in the assertions stay | `decoderFails` |
| Limits for work at the same time | Large thumbnails one at a time; a process that waits is looked at ten times a second, and there is no timer while none waits | `aThumbnailSaysIfTheCodecKeepsALot`, `largePhotosAreDecodedAlone`, `aLargePhotoGivesWay`, `waitingProcessIsLookedAt` |

**The viewer process no longer reads picture files with Qt's readers.** The decoder process does, for photos, animations, pages and the facts in the information panel.

**The packet has three parts that can land one after the other.** Together they are about 4,000 changed lines, of which about 800 only move the reading functions to another folder.

1. Photos: `e766ee79`. Very large photos, damaged files, and the number of pictures in the probe.
2. Animations and pages: `3871aa90`, `8ac1f116`, `0d2cfc12`. It needs part 1.
3. The information panel, the moved functions, the build lines, the contract: `403c2bbb` and `017ae123`. It needs part 2.

After that came `ad40ecf4`, which corrects three tests, and `db111871`, which takes in the two fixes of ANIMATION-STREAM for files that become shorter. Both fixes were already in the reader of the decoder process; their two tests are new here.

The fixes for the first review follow: `6d3882b0` takes in the size checks of ANIMATION-STREAM (`c081427a`), `ed50b347` holds the rest, and `6d7c7429` adds test rows. `7f5e1d6a` and `058539bc` change tests only. Then `40207f60` takes in the last tests of ANIMATION-STREAM, and `9eb4c86a` takes in `main`. The fixes for the second review are `848591ca` (animations), `901ea5bb` (photos and thumbnails), `7a4fc9a2` (contract), `c49ab8a4` (tests) and `1e192da3` (the pause of a large thumbnail). The changes after the third one are `6bc74a95` (photos), `ce3fe5de` (thumbnails), `7aa0e967` (tests), `82d0c35e` (contract), `51d90b80` (tests), `c142f7a5` (F2) `45060176` (a name in a test), `41868cd3` and `566de138` (a test).

- **Branch:** `claude/d1b`
- **PR:** [dvortsis/glancelot#130](https://github.com/dvortsis/glancelot/pull/130), draft
- **Exact base:** `34293cb9273c2c3d831a97068d61923e1ecc6b3a` (`main` with batch 18, which holds ANIMATION-STREAM), merged in with `6da58a64`. Before that it was `5bcb9bdf` (`main`) with `3c8781e9` (PR 118), and before these merges it was `c081427a50020cb5ff5b41ff6732abc13c6a773a` (merged in with `6d3882b0`)
- **Tested commit:** `45060176`, with the full list and the faults, on Linux only

## Merged by hand

`40207f60`, ANIMATION-STREAM up to `3c8781e9`:

| File | Place | Result |
| --- | --- | --- |
| `src/app/animation_stream.hpp` | The hook `beforeRead` | Its comment names -1 and the new -4. The calls with -2 and -3 don't exist here, because the process opens the file |
| The same | `count()` | The call of the hook with -4 comes after the answer of the process |
| `tests/animation_stream_tests.cpp` | `tiff()` | `tiff(pages, side, large, orientation)`, with 10 entries in each directory. `pagesFollowTheirOrientation` is the only caller with an orientation, `largePageAmongSmallOnes` the only one with a large page |
| The same | `Reads::before` | Numbers below -1 aren't reads |
| The same | The list of test functions | Those of both sides |

`9eb4c86a`, `main` at `5bcb9bdf`:

| File | Place | Result |
| --- | --- | --- |
| `CMakeLists.txt` | The includes of test files | Those of both sides |
| `src/app/animation_controller.cpp` | The includes, and the check in `load()` whether the file is there | As here: the viewer asks nothing about the file, the process does. It opens the file with `openSharedRead` |
| `src/app/metadata_parser.cpp` | `readMetadata` | As here: what the decoder said. The check that the file is there, and its size, come from `fileStamp` of `main` |
| `src/app/viewer_controller.cpp` | `processError` in `decode()` | That of `main`, with its message for a path that is too long. The condition `scaledOnly!=token` from here stays in it |
| `src/worker/main.cpp` | The includes | `shared_file_read.hpp` of `main`. The reading functions come from `src/worker` |
| The same | After the pixels are read | The check with `fileStamp` of `main`, then `toSrgb` |

Changed without a conflict, because `main` needs it:

- `src/app/animation_stream.hpp`: the path for the process comes from `name_guard::absolutePath`, as in `ViewerController::open()`. `QFileInfo` can drop a dot or a space at the end of a name.
- `tests/distinct_names_tests.cpp`, `tests/long_paths_tests.cpp`: they call `readMetadata`. Where they compared the displayed size, they give it to the function now, and check the size of the file as well.

`6da58a64`, `main` at `34293cb9` (batch 18): **nothing by hand.** Git found no conflict. Both sides had changed three files since the last merge, in different places:

- `CMakeLists.txt`: one more line, the tests of "Reveal in File Manager".
- `src/app/viewer_controller.cpp`: `revealInFileManager` and its counter `revealRequest`, as on `main`. It reads no picture.
- `translations/glancelot_en_XA.ts`: one new string.

`main` holds the animation files as they were in `3c8781e9`, which was already merged in, so the merge changes nothing in them. The new program `open_in_file_manager_ui` opens photos, and its build line already names the decoder process.

All paths that the decoder process opens now go through `openSharedRead` and `fileStamp` of `main`: photos, thumbnails, animations and pages. The preview of a RAW file is read by `raw_preview.cpp`, as on `main`.

## What Windows has to show

Nothing below can be seen on Linux.

- **Everything compiles with MSVC.**
- **Long paths, and names that end in a dot or a space:** `long_paths` (`reading`, `opening`, `openingTheLongestPath`, `driveLetterForALongFolder`) and `distinct_names` (`reading`). `opening` plays a GIF in such a folder through the decoder process. **Linux says nothing about them.** These tests, with the lines that changed here, are compiled on Windows only. On Linux `long_paths` has a single test that skips, and ctest counts it as passed. `distinct_names` has only its tests of names there. Both are in the queued full list, which shows that the rest of the two files still builds.
- **Shared memory for animations,** and that a process that is ended leaves nothing behind: `animation_stream` (`closingEndsTheProcess`, `closingDuringAHang`, `largestPictures`). Look at the time and memory of `largestPictures`, which handles 64 pictures of 256 MiB.
- **An open animation doesn't keep its file busy:** `animation_stream`, `fileCanBeReplaced`.
- **The time of `animation_stream`** against its limit, now 400 seconds. Without this packet it took 62 seconds there.
- **Large thumbnails:** `thumbnails` (`largePhotosAreDecodedAlone`, `aLargePhotoGivesWay`, `aLargePhotoThatEndsLate`), where a process is stopped and its share has to come back. These use the real figures of the PC, and need about 750 MB of free memory.
- **`src/app/thumbnail_service.cpp` includes `windows.h` now,** through `decode_client.hpp` and `transfer_segment.hpp`.
- **Free memory for a large thumbnail:** `fs_watch`, `largeThumbnailNeedsFreeMemory`, with the real decoder and made-up figures.
- **A photo beside other jobs:** `failed_open_ui` (`theLargestPhotoOpensBesideAThumbnail`, `aSmallDecoderThatHangsHoldsNothingUp`) and `decode_tier` (`aStepWaitsForTheDecoderBeforeIt`, `aPhotoWaitsForALargeJob`, `theLargestPhotoLeavesRoomForSmallJobs`, `fullDetailStartsNoDecoderUntilThereIsRoom`).
- **The time of `decode_tier`** against its limit of 600 seconds. It took 265 on Linux, with two rows that ran into their limits. `failed_open_ui` took 193 of its 700.
- **To measure: the first picture of a very large PNG while a thumbnail of such a file is made.** A folder with 20 PNG files of 36 megapixels. Time from the step to the first picture, for ten steps each, once with all thumbnails made and once while they are being made. The difference is the price of the second start ("Decisions taken").
- **The stamp of a neighbour:** `decode_tier`, `aNeighbourThatCantBeReadAheadIsAskedOnce`.
- **The memory check with the real figures of the PC.** The tests use made-up figures of 8 GB.

## What changed

### Part 1: photos

- **The probe says whether a file has one picture or several.** The viewer opens an animation only for several, or if it doesn't know. The answer stays with the photo in the cache, so a photo from there doesn't start another process either.
- **A photo over 256 MiB of pixels (67 megapixels) shows its scaled picture,** and the status says "Scaled preview: the photo is too large to be shown in full detail." No decoder is started for the full one. This works for JPEG, up to 268 megapixels, or 134 if the codec has to keep the whole file (progressive, for example). Other formats have no scaled decode, so their limit stays.
- **A damaged file is reported as damaged,** by its first bytes. Only unknown content gets the list of supported formats.
- **The memory check counts what the JPEG codec keeps of the file.** The probe says how much that is (`held`), worked out from the header. A normal JPEG keeps nothing. A progressive one keeps 3 bytes for each pixel with the usual colour sampling, and up to 8 with the rarest. A photo that fits today still opens on a PC with 8 GB, at least scaled.
- **A decode leaves 16 MiB of the shared 256 MiB for small jobs** (`bookedBytes` in `src/app/io_job_lease.hpp`). It books its picture and `held`, up to that line. So a thumbnail or a read of tags no longer keeps a photo from opening. Two large ones still don't decode at the same time, and the memory check still asks for the full amount.
- **Full detail waits for room.** Before, each job that ended started a decoder for it, which was refused again.
- **A photo waits for a large job,** for up to 5 seconds, before the status says that there is no memory. Meanwhile no large thumbnail starts, and nothing is read ahead.
- **Thumbnails have the same limits,** those from the preview in a RAW file too. If the codec keeps more than 64 MiB, or the picture of another format takes more than 128 MiB, the thumbnail is made after the others, and one such at a time. It starts only if there is memory for it, and while no photo is decoded for the screen or waits. A photo that is opened later runs beside it if both bookings fit; if not, the thumbnail is stopped and made later.
- **A neighbour that can't be read ahead is asked once.** No process starts for it again until its size or time has changed, or until there is memory for it.
- Photos with a side over 32,768 pixels are refused with that reason.

### Part 2: animations and pages

- **One decoder process per open animation or document** (`glancelot-decoder --animation <path>`, `src/worker/animation_reader.hpp`). It reads one picture per request. It ends when another photo is opened, when all pictures are in memory, and when the viewer ends.
- **Pixels come through shared memory,** as for photos. One segment serves the whole animation. The process writes sRGB pixels straight into it, and the viewer copies each picture out once. Pictures that are only passed on the way to a later one aren't transferred.
- **Everything else of ANIMATION-STREAM stays:** which pictures are kept, the limits of memory, when playback starts, the pause while unseen, and the counter. The thread that read the file now waits for the process.
- **Frames and pages are converted to sRGB** by the same function as photos, `toSrgb` in `src/worker/srgb_pixels.hpp`, with `keepHdrColorsInRange`.
- **The pages of a TIFF file are looked for one at a time,** by the list of directories in the file. `open` takes 50 milliseconds for it at most, `count` 5 for each request, and `read` 500 until it says how far it is. So a long document on a slow drive shows its first pages at once and gets its number later. Qt's reader then gets a header that leads straight to the page, because by itself it goes through all pages before it.
- **Pages follow their orientation,** as the photo does.
- **If memory is short, the status says that,** not that the decoder stopped. That also holds for the viewer's own copy of a picture.
- **A jump to a page that isn't found yet ends when the user goes elsewhere.** The process keeps the pages that it has found.
- **If the process stops, hangs or gives a wrong answer,** the pictures before it are still played. When playback comes to the missing one, it is tried once more with a new process. If that fails too, the picture and counter stay, playback pauses, and the status says why. Play or a step tries again.

### Part 3: the information panel

- **The decoder process also says the format and the orientation of a photo,** beside its size (`src/app/picture_facts.hpp`). The information panel takes all three from there. They stay with the photo in the cache.
- The panel still reads the tags itself, from the first 256 KiB of the file, with the app's own parser.
- **The reading functions moved** from `src/app/image_formats.hpp` to `src/worker/picture_reader.hpp`. `gif_clear_pixels.hpp` and `icon_picture.hpp` moved to `src/worker` unchanged. `image_formats.hpp` keeps the list of formats.
- **`AnimationController` has a real property `problem`,** with a signal of its own.
- A file with a damaged header that changed while it was read is now reported as changed, as other files are.
- `docs/contracts/DECODE-TIER.md` has an Amendment 3: version 3 of the messages, the animation mode, and the limits. `docs/SUPPORTED-CAPABILITIES.md` describes the new behaviour.

**What an open costs**, for a photo with one picture:

| | Before | Now |
| --- | --- | --- |
| Decoder processes | 1, or 2 if the scaled photo comes first | The same |
| Reads in the viewer process | Open for the panel: the header for format, size and orientation, then up to 256 KiB. Open again to see whether it is an animation | Open for the panel: one read of up to 256 KiB |
| Photo from the cache | 1 process that checks the revision, and the same reads in the viewer | The same process, and the one read |
| Grid tile | No process of its own | The same |

A photo is always on screen when the panel asks, so its facts are always there. No case needs another question to the decoder.

## Limits of the animation process

| What | Limit |
| --- | --- |
| One answer | 15 seconds, as for a photo. Then the process is stopped |
| One picture | 256 MiB and 32,768 pixels on a side. A larger one counts as damaged |
| One message | 64 KiB. While nothing is asked, none at all: that is checked ten times a second |
| One picture on screen | 655,350 milliseconds, the most that a GIF can ask for |
| Pages | 65,535, and 4,096 entries in the directory of each |
| Closing | Checked every 10 ms while waiting |
| Memory outside the window of kept pictures | One picture in shared memory, and what the reader holds |

The viewer checks each answer: version, id, kind, picture number, and size against the segment.

## Decisions taken

- **A process per animation, not per picture.** GIF and WebP only go forward, so a new process per picture would read from the start each time.
- **Shared memory, not a pipe,** because a pipe copies each picture at least twice more.
- **One request at a time.** The viewer already reads ahead, so a queue in the process would only add memory.
- **The probe says "one" or "several".** The exact count of a long file comes while the first pictures are already shown.
- **50 milliseconds at open for the pages,** so that nearly every document has its number at once, and "1 of ?" is only seen on slow drives.
- **What the codec keeps is worked out from the header, not guessed from the size.** Taking 8 bytes for every pixel would refuse ordinary progressive photos on a PC with 8 GB. An unusual header does count as 8.
- **The amount for a photo that is read ahead isn't known before its probe.** If it turns out not to fit then, that try is given up, and the photo opens when the user comes to it.
- **After a crash or a timeout, playback tries once more by itself** when it comes to the missing picture, as ANIMATION-STREAM does after a read error. After that only the user starts another try. With a process that hangs twice, the message can take 30 seconds. The window stays usable meanwhile. A process that ended while it had nothing to do is replaced without a message.
- **Animations take no place in the I/O scheduler,** as before. Holding one for the life of an animation would block other work.
- **The limits of 268 and 134 megapixels stay. The memory was measured,** on Linux at `6d7c7429`: the most that the decoder process had in use (`VmHWM`), with the shared memory for the picture, and what the probe says in front.

  | Photo | Scaled to | The codec keeps | Shared memory | Most in use | Time |
  | --- | --- | --- | --- | --- | --- |
  | 268 MP, baseline | 1,024 | 0 | 4 MiB | 37 MiB | 0.3 s |
  | 268 MP, baseline, CMYK | 1,024 | 0 | 4 MiB | 37 MiB | 0.5 s |
  | 134 MP, progressive | 1,024 | 385 MiB | 4 MiB | 410 MiB | 0.9 s |
  | 134 MP, progressive, CMYK | 1,024 | 1,025 MiB | 4 MiB | 1,050 MiB | 2.9 s |
  | 268 MP, baseline | 8,192 | 0 | 256 MiB | 530 MiB | 1.0 s |
  | 268 MP, baseline, CMYK | 8,192 | 0 | 256 MiB | 530 MiB | 2.8 s |
  | 134 MP, progressive | 7,240 | 385 MiB | 200 MiB | 602 MiB | 1.9 s |
  | 134 MP, progressive, CMYK | 7,240 | 1,025 MiB | 200 MiB | 1,242 MiB | 4.9 s |
  | 67 MP, baseline | Full | 0 | 256 MiB | 530 MiB | 0.8 s |
  | 67 MP, progressive | Full | 192 MiB | 256 MiB | 530 MiB | 1.1 s |
  | 67 MP, progressive, CMYK | Full | 512 MiB | 256 MiB | 785 MiB | 2.8 s |

  What the probe says matches the measurement to about 25 MiB, which is the process itself. The check asks for four pictures and what the codec keeps, so it is on the safe side. For the worst case, 134 megapixels in CMYK on a view 8,192 pixels wide, that is 1.8 GiB. A PC with 8 GB gives a photo up to 2 GiB, as long as programs can still claim 4 GiB.
- **16 MiB stay free for small jobs.** A thumbnail books 256 KiB at most, and no more than two run at once.
- **Large thumbnails are asked for twice, ordinary ones once.** The worker opens the file and says "large" after the header. Booking for it in advance would mean a look at every header first, which costs a step for each ordinary photo. A JPEG over about 8 megapixels costs a few small reads of its markers; smaller ones cost nothing more.
- **Other formats are large from 128 MiB of pixels,** so that photos of 24 megapixels are still made two at a time. Their size comes from the header that is read anyway. Only a file over 33.5 megapixels costs more: its header is read a second time, a few KiB, with one more message. All others cost nothing more.
- **The memory check before a large thumbnail is that of a photo that is read ahead,** because nobody has opened it either.
- **Reads that run at once can take up to 16 MiB more than the 256 MiB that they share,** beside a photo over 240 MiB, and what the codec keeps beyond that. The check of free memory counts all of it. Otherwise a thumbnail of 256 KiB would keep that photo from opening.
- **A very large PNG, TIFF or WebP can cost one more start of the decoder.** If it has more than 33.5 megapixels and the thumbnail of another such file is being made, the two don't fit together. The photo is refused, the thumbnail is stopped, and the photo's decoder starts again. The viewer can't know this before the first start: the size of a photo comes only from its decoder, because the viewer process reads no picture files. The booking of the thumbnail says nothing about the photo. Stopping the thumbnail for every PNG, TIFF or WebP would also stop it for photos of 24 megapixels, which fit beside most of them. The price is the end of the thumbnail's process and one start with one look at the header. How long that takes has not been measured yet, see "What Windows has to show". If it shows, the decoder could wait for its room after the first look instead of ending. That changes how the decoder client and the viewer wait, so it is a change of its own.
- **While a photo waits for its room, tags of the folder aren't read in the background.** Its place is ahead of them. If a stopped process never ends, for example on a network drive that is gone, and full detail waits for it, that lasts until the user leaves the photo. The place has no time limit, and the contract says so.
- **F3 stays open: full detail of a pinned photo doesn't go before further large thumbnails.** Its next try comes after 2 seconds, then after longer pauses up to a minute. A place held for all that time would also stop reading ahead and the tags of the folder. A rule only for large thumbnails needs a new kind of place in the scheduler, whose header is shared.
- **64 MiB is the line between ordinary and large.** That is a progressive photo of about 22 megapixels with the usual colour sampling. A folder of smaller ones is as fast as before.
- **A large thumbnail may take three times as long** as another one, 15 seconds on an SSD. A photo has that time too.
- **The pause after a large thumbnail gave way is half a second,** so that the photo that needed the room gets it first. It starts again when the stopped process has ended, which can take longer than the pause.
- **The look at a waiting process is a timer, not a signal.** The process belongs to a thread without an event loop, which would have to run one for that. The timer runs only while a process waits.
- **A jump is left when the user has moved,** not when the page is no longer kept. Otherwise a step would wait for a page that is only read ahead.
- **A neighbour that the scheduler refuses isn't remembered,** because that passes. Neither is a file that changed or couldn't be read.
- **The facts travel with the pixels,** in the messages that are sent anyway, instead of in a request of their own.
- **`MetadataParser::parse` stays, without the decoder's facts.** Its header is a shared file. The app uses `readMetadata` in `src/app/metadata_payload.hpp`. Only tests of tags call `parse`. The lead decided that it goes in a later clean-up.

## Failure and cancellation cases

| Case | Result | Test |
| --- | --- | --- |
| The process ends during a read | Playback stops, with a message | `decoderFails`, "stops" |
| It doesn't answer | The same after the deadline | `decoderFails`, "says nothing" |
| Wrong version, id, number or size, no JSON, endless line, pages that are never found | The same | `decoderFails`, ten rows |
| It asks for too much memory, or stops when it is opened | The photo stays as a still picture | `decoderFails`, two rows |
| The program is missing | The same | `noDecoder`, `picturesThatCantBeReadAreSaid` |
| It writes while nothing is asked | It is ended within about 0.1 seconds, and another one goes on | `processThatWritesWhileIdle`, `waitingProcessIsLookedAt` |
| There isn't enough memory for a picture | The picture before it stays, and the status says why | `noMemoryForAPicture`, `picturesThatCantBeReadAreSaid` |
| The user leaves while a page is looked for | The page that the user wants now comes first | `longDocumentOnASlowDrive` |
| A photo that keeps a lot finds small jobs running | It opens | `aPhotoThatKeepsALotOpensBesideASmallJob` |
| A large job is in its way | It waits up to 5 seconds, then the status says why | `aPhotoWaitsForALargeJob` |
| The user leaves a photo that waits | Its place goes, and the next photo opens | `aPhotoWaitsForALargeJob`, "another photo" |
| A large thumbnail is in its way | The thumbnail is stopped and made later | `aLargePhotoGivesWay` |
| The stopped process is slow to end | No other large thumbnail starts before the photo has had its turn | `aLargePhotoThatEndsLate` |
| There isn't enough memory for a large thumbnail | That one fails without a message. The others go on, and it can be asked for again | `largeThumbnailNeedsFreeMemory` |
| The thumbnail worker says an amount out of range, or says twice that a photo is large | That thumbnail fails, and the worker is replaced | `misbehavingWorkersFailTheJobOnly` |
| A long document on a slow drive | Pages are shown as they are found | `longDocumentOnASlowDrive`, `looksForPagesInSteps` |
| It ends while nothing is read | Another one goes on | `processThatEndsWhileIdle` |
| Another photo is opened during a read or a hang | At most one more read, and the process ends | `closingEndsTheProcess`, `closingDuringAHang` |
| The file is replaced or can't be read | As in ANIMATION-STREAM | `fileCanBeReplaced`, `errorInTheMiddle`, `playsOnAfterAnError` |
| The file becomes shorter while it is open or counted | A read error, never a smaller number of pictures. If its pages were being counted, the photo stays as a still picture | `shorterWhileOpen`, `errorWhileCounting`, `errorWhileCountingPages` |

## Tests, and the change that must make each fail

**Each change is tried alone, on Linux,** against one test function and one data row. One build has all the changes, and an environment variable switches on one of them.

**All 139 rows up to 113 failed at `45060176`,** each with the message in the table. 114 to 116 came with the fourth review and run after the merge with `main`. With no change switched on, nine of the ten test programs of that run passed. `decode_tier` failed in the two rows that run 7 names.

In the first run with faults, at `7f5e1d6a`, three of the 90 passed:

- 20: the row that was chosen doesn't need the check of the first bytes, because Qt's reader takes the file and finds no size. The new row "GIF with an empty block" needs it.
- 53: the viewer passes over an old problem, so the test of the viewer can't see it. The test of the controller does.
- 55: the second try hides it, so the change has to take that away too.

Two changes of the second round stand for the behaviour at `9eb4c86a`: 91 (all that the codec keeps is booked) and 95 (full detail starts a decoder each time). 109 stands for the booking at `bf57a400`.

| Change | Test that fails | Its message |
| --- | --- | --- |
| 1. A Fit has the limit of a Full | `decode_tier`: `aLargePhotoIsScaledByTheCodec`, "window" | `'!fit.pixels.isNull()' is false. (Image exceeds the 256 MiB decoded-image limit.)` |
| 2. The codec may give more than one picture's limit | `decode_tier`: `aLargePhotoIsScaledByTheCodec`, "very large window" | `'!fit.pixels.isNull()' is false. (Image decode failed: Unable to read image data)` |
| 3. A Full has the limit of a Fit | `decode_tier`: `aLargePhotoIsScaledByTheCodec`, "window" | `Actual (decodeWith({path}).probe.value("error").toString()): "" Expected (refusal): "Image exceeds the 256 MiB decoded-image limit."` |
| 4. Half the limit for scaling | `decode_tier`: `theLargestPhotoDependsOnItsKind`, "144 megapixels" | `Actual (probe.value("error").toString()): "Image exceeds the 256 MiB decoded-image limit." Expected (error): ""` |
| 5. Twice the limit for scaling | `decode_tier`: `theLargestPhotoDependsOnItsKind`, "289 megapixels" | `Actual (probe.value("error").toString()): "" Expected (error): "Image exceeds the 256 MiB decoded-image limit."` |
| 6. A buffered file has the limit of the others | `decode_tier`: `theLargestPhotoDependsOnItsKind`, "144 megapixels, progressive" | `Actual (probe.value("error").toString()): "" Expected (error): "Image exceeds the 256 MiB decoded-image limit."` |
| 7. A buffered file has the limit of a Full | `decode_tier`: `theLargestPhotoDependsOnItsKind`, "121 megapixels, progressive" | `Actual (probe.value("error").toString()): "Image exceeds the 256 MiB decoded-image limit." Expected (error): ""` |
| 8. Progressive is not seen | `decode_tier`: `theLargestPhotoDependsOnItsKind`, "144 megapixels, progressive" | `Actual (probe.value("error").toString()): "" Expected (error): "Image exceeds the 256 MiB decoded-image limit."` |
| 9. Separate scans are not seen | `decode_tier`: `theLargestPhotoDependsOnItsKind`, "144 megapixels, colours apart" | `Actual (probe.value("error").toString()): "" Expected (error): "Image exceeds the 256 MiB decoded-image limit."` |
| 10. Every marker without a length is unusual | `decode_tier`: `theLargestPhotoDependsOnItsKind`, "144 megapixels, markers without a length" | `Actual (probe.value("error").toString()): "Image exceeds the 256 MiB decoded-image limit." Expected (error): ""` |
| 11. Every marker has a length | `decode_tier`: `theLargestPhotoDependsOnItsKind`, "144 megapixels, progressive, markers without a length" | `Actual (probe.value("error").toString()): "" Expected (error): "Image exceeds the 256 MiB decoded-image limit."` |
| 12. An unusual marker is passed over | `decode_tier`: `theLargestPhotoDependsOnItsKind`, "144 megapixels, an unusual marker" | `Actual (probe.value("error").toString()): "" Expected (error): "Image exceeds the 256 MiB decoded-image limit."` |
| 13. Always 8 bytes for a pixel | `decode_tier`: `theLargestPhotoDependsOnItsKind`, "121 megapixels, progressive" | `Actual (probe.value("held").toInteger()): 968000000 Expected (held): 363528192` |
| 14. No limit for a side | `decode_tier`: `theLargestPhotoDependsOnItsKind`, "too long a side" | `Actual (probe.value("error").toString()): "Image exceeds the 256 MiB decoded-image limit." Expected (error): "Image exceeds 32768 pixels on one side."` |
| 15. No limit for a thumbnail | `decode_tier`: `aThumbnailHasTheSameLimits`, "photo, 289 megapixels" | `'error.contains("dimensions")!=allowed' is false.` |
| 16. No limit for the thumbnail of a RAW file | `decode_tier`: `aThumbnailHasTheSameLimits`, "RAW preview, 289 megapixels" | `'error.contains("dimensions")!=allowed' is false.` |
| 17. A buffered file is not seen for a thumbnail | `decode_tier`: `aThumbnailHasTheSameLimits`, "photo, 144 megapixels, progressive" | `'error.contains("dimensions")!=allowed' is false.` |
| 17. A buffered file is not seen for a thumbnail | `decode_tier`: `aThumbnailHasTheSameLimits`, "RAW preview, 144 megapixels, progressive" | `'error.contains("dimensions")!=allowed' is false.` |
| 18. No orientation in the probe | `decode_tier`: `theProbeSaysTheFormatAndTheOrientation` | `Actual (facts.orientation): 1 Expected (wanted): 2` |
| 19. No format in the probe | `decode_tier`: `theProbeSaysTheFormatAndTheOrientation` | `Actual (facts.format): "" Expected (QString(png?"PNG":"JPEG")): "JPEG"` |
| 20. Nothing has a signature | `decode_tier`: `aDamagedFileIsNotAnUnknownOne`, "GIF with an empty block" | `'reply.last.value("error").toString().startsWith(error)' is false. (This alpha supports JPEG, PNG, GIF, WebP, TIFF, BMP, TGA, and ICO images.)` |
| 21. Everything has a signature | `decode_tier`: `aDamagedFileIsNotAnUnknownOne`, "text" | `'reply.last.value("error").toString().startsWith(error)' is false. (Image decode failed: its header is damaged.)` |
| 22. Always one picture | `decode_tier`: `theProbeSaysWhetherThereAreMorePictures`, "GIF, two" | `Actual (reply.probe.value("pictures").toInt()): 1 Expected (pictures): 2` |
| 23. Always several | `decode_tier`: `theProbeSaysWhetherThereAreMorePictures`, "PNG" | `Actual (reply.probe.value("pictures").toInt()): 2 Expected (pictures): 1` |
| 24. No animated WebP | `decode_tier`: `theProbeSaysWhetherThereAreMorePictures`, "WebP, animated, 3" | `Actual (reply.probe.value("pictures").toInt()): 1 Expected (pictures): 2` |
| 25. The byte order of a TIFF file | `decode_tier`: `theProbeSaysWhetherThereAreMorePictures`, "TIFF, three, MM" | `Actual (reply.probe.value("pictures").toInt()): 1 Expected (pictures): 2` |
| 26. The place of the source | `animation_stream`: `findsPages`, "TIFF, II" | `Actual (source.pos()): 594 Expected (3): 3` |
| 27. Pages that lead back | `animation_stream`: `findsPages`, "back to the first" | `'steps <= count' is false.` |
| 28. BigTIFF | `animation_stream`: `findsPages`, "BigTIFF, II" | `Actual (pages.count()): 1 Expected (count): 5` |
| 29. Too many entries | `animation_stream`: `findsPages`, "no directory" | `Actual (pages.count()): 4 Expected (count): 3` |
| 30. The byte order of the header for a page | `animation_stream`: `findsPages`, "TIFF, MM" | `Actual (image.size()): QSize(0x0) Expected (QSize(2, 2)): QSize(2x2)` |
| 31. Pages as they are stored | `animation_stream`: `pagesFollowTheirOrientation`, "6" | `Actual (page.size()): QSize(40x10) Expected (photo.size()): QSize(10x40)` |
| 32. Open looks for all pages | `animation_stream`: `looksForPagesInSteps` | `Actual (answer.value("count").toInt(-1)): 7 Expected (0): 0` |
| 32. Open looks for all pages | `animation_stream`: `longDocumentOnASlowDrive` | `'QTest::qWaitFor([&] { return bool(controller.isActive()); }, kDeadline)' is false. (controller.isActive())` |
| 33. Read looks for all pages | `animation_stream`: `looksForPagesInSteps` | `'steps - before <= 3' is false.` |
| 33. Read looks for all pages | `animation_stream`: `longDocumentOnASlowDrive` | `'QTest::qWaitFor([&] { return bool(shows(controller, 1)); }, kDeadline)' is false. (shows(controller, 1))` |
| 34. One step of the counting looks for all pages | `animation_stream`: `looksForPagesInSteps` | `Actual (answer.value("count").toInt()): 7 Expected (3): 3` |
| 35. The end without the number of pages | `animation_stream`: `looksForPagesInSteps` | `Actual (answer.value("count").toInt()): 9 Expected (7): 7` |
| 35. The end without the number of pages | `animation_stream`: `longDocumentOnASlowDrive` | `'QTest::qWaitFor([&] { return shows(controller, kPictures - 1); }, 60000)' is false.` |
| 36. A read error while pages are looked for | `animation_stream`: `errorWhileCountingPages` | `Actual (AnimationReader(path).answer(open).value("phase").toString()): "opened" Expected (QString("failed")): "failed"` |
| 37. The picture after the 64th | `animation`: `testLateFrameOfLongGif` | `Actual (shown.pixelColor(x, 0) == QColor(Qt::white)): 0 Expected (x <= 80): 1` |
| 38. A part counts as a whole read | `animation_stream`: `shorterWhileOpen` | `'file.read(half).isEmpty()' is false.` |
| 38. A part counts as a whole read | `animation_stream`: `errorWhileCounting` | `'QTest::qWaitFor([&] { return bool(controller.frameCount() > 0); }, kDeadline)' is false. (controller.frameCount() > 0)` |
| 39. The size check before multiplying | `animation_stream`: `heldByAPage`, "larger than the reader takes" | `Actual (detail::mostHeldForPage(size, perPixel, fileSize)): -51539607540 Expected (held): 536871012` |
| 40. The colours of the file | `animation_stream`: `ownProfile`, "Display P3" | `'same' is false. (ffc8785a, not ffd57353)` |
| 41. Clear pixels keep their colour | `gif_clear_pixels`: `playedFrames` | `Actual (difference(controller.frameImage(), expected[frame])): "pixel 0, 0 is f0122000, not 00000000" Expected (QString()): ""` |
| 42. Every limit of the wait for an answer | `animation_stream`: `decoderFails`, "stops" | `'QTest::qWaitFor([&] { return problem() == "decoder"; }, 60000)' is false.` |
| 42. Every limit of the wait for an answer | `animation_stream`: `decoderFails`, "says nothing" | `'QTest::qWaitFor([&] { return problem() == "decoder"; }, 60000)' is false.` |
| 42. Every limit of the wait for an answer | `animation_stream`: `decoderFails`, "a line without end" | `'QTest::qWaitFor([&] { return problem() == "decoder"; }, 60000)' is false.` |
| 43. The version | `animation_stream`: `decoderFails`, "another version" | `'QTest::qWaitFor([&] { return problem() == "decoder"; }, 60000)' is false.` |
| 44. The id | `animation_stream`: `decoderFails`, "answers something else" | `'QTest::qWaitFor([&] { return problem() == "decoder"; }, 60000)' is false.` |
| 45. The number | `animation_stream`: `decoderFails`, "another picture" | `'QTest::qWaitFor([&] { return problem() == "decoder"; }, 60000)' is false.` |
| 46. The room | `animation_stream`: `decoderFails`, "more pixels than there is room" | `'QTest::qWaitFor([&] { return problem() == "decoder"; }, 60000)' is false.` |
| 47. The width | `animation_stream`: `decoderFails`, "too wide" | `'QTest::qWaitFor([&] { return problem() == "decoder"; }, 60000)' is false.` |
| 48. An empty size | `animation_stream`: `decoderFails`, "no size" | `'QTest::qWaitFor([&] { return problem() == "decoder"; }, 60000)' is false.` |
| 49. All checks of a line | `animation_stream`: `decoderFails`, "no JSON" | `'QTest::qWaitFor([&] { return problem() == "decoder"; }, 60000)' is false.` |
| 50. The size of the segment | `animation_stream`: `decoderFails`, "wants too much memory" | `'QTest::qWaitFor([&] { return problem() == "decoder"; }, 60000)' is false.` |
| 51. The problem of a still picture | `animation_stream`: `decoderFails`, "stops when it is opened" | `'QTest::qWaitFor([&] { return problem() == "decoder"; }, 60000)' is false.` |
| 52. The second try | `animation_stream`: `decoderFails`, "stops" | `'QTest::qWaitFor([&] { return problem() == "decoder"; }, 60000)' is false.` |
| 53. The problem stays when the next photo opens | `animation_stream`: `decoderFails`, "stops" | `Actual (problem()): "decoder" Expected (QString()): ""` |
| 54. The process stays after an error | `animation_stream`: `fileCanBeReplaced`, "larger" | `'QTest::qWaitFor([&] { return bool(int(AnimationTestHooks::processes) == 0); }, kDeadline)' is false. (int(AnimationTestHooks::processes) == 0)` |
| 55. A process that ended while idle is an error, and there is no second try | `animation_stream`: `processThatEndsWhileIdle` | `'QTest::qWaitFor([&] { return bool(shown.entries.size() > 25); }, kDeadline)' is false. (shown.entries.size() > 25)` |
| 56. No problem is reported | `animation_stream`: `noDecoder` | `Actual (controller.problem()): "" Expected (QString("decoder")): "decoder"` |
| 56. No problem is reported | `animation_stream`: `decoderFails`, "stops" | `'QTest::qWaitFor([&] { return problem() == "decoder"; }, 60000)' is false.` |
| 57. Two pictures are kept | `animation_stream`: `largestPictures` | `Actual (qint64(AnimationTestHooks::mostBytes)): 536872960 Expected (qint64(side) * side * 4 + detail::kPictureCost): 268436480` |
| 58. The process is left when an animation is closed | `animation_stream`: `closingEndsTheProcess` | `'QTest::qWaitFor([&] { return bool(int(AnimationTestHooks::processes) == 0); }, kDeadline)' is false. (int(AnimationTestHooks::processes) == 0)` |
| 59. Closing waits for the answer | `animation_stream`: `closingDuringAHang` | `'QTest::qWaitFor([&] { return bool(int(AnimationTestHooks::processes) == 0); }, kDeadline)' is false. (int(AnimationTestHooks::processes) == 0)` |
| 60. No memory is a problem of the decoder | `animation_stream`: `noMemoryForAPicture` | `Actual (controller.problem()): "decoder" Expected (QString("memory")): "memory"` |
| 61. No limit for a delay | `animation_stream`: `longestDelays` | `Actual (controller.currentDelayMs()): 16777215 Expected (655350): 655350` |
| 62. A process may write while idle | `animation_stream`: `processThatWritesWhileIdle` | `'QTest::qWaitFor([&] { return bool(int(AnimationTestHooks::processes) == 0); }, kDeadline)' is false. (int(AnimationTestHooks::processes) == 0)` |
| 63. The number of pages does not have to grow | `animation_stream`: `decoderFails`, "looks for a page and finds no more" | `'QTest::qWaitFor([&] { return problem() == "decoder"; }, 60000)' is false.` |
| 64. Any number of pages at the end | `animation_stream`: `decoderFails`, "ends behind the picture" | `'QTest::qWaitFor([&] { return problem() == "decoder"; }, 60000)' is false.` |
| 65. Nobody notes that a photo is only shown scaled | `decode_tier`: `aPhotoTooLargeForFullDetailThatFails` | `'bench.viewer->status().contains("the decoder stopped")' is false. (Something went wrong while opening this photo. Open it again, or choose another photo.)` |
| 66. Its full detail is tried | `decode_tier`: `aPhotoTooLargeForFullDetailStaysScaled`, "one after the other" | `Actual (bench.wrongSource(visit)): "visit 0, cache hit 0, processes: decode decode" Expected (QString()): ""` |
| 67. An animation for every photo | `decode_tier`: `onlySeveralPicturesOpenAnAnimation`, "one" | `Actual (opened()): 1 Expected (before): 0` |
| 68. An animation for none | `decode_tier`: `onlySeveralPicturesOpenAnAnimation`, "two or more" | `Actual (opened()): 0 Expected (before): 1` |
| 69. The number of pictures is not kept | `decode_tier`: `onlySeveralPicturesOpenAnAnimation`, "one" | `Actual (opened()): 1 Expected (before): 0` |
| 69. The number of pictures is not kept | `decode_tier`: `picturesThatCantBeReadAreSaid`, "no decoder" | `'bench.viewer->status().startsWith(said)' is false. (sRGB fixture · display profile not yet managed)` |
| 70. Nobody listens to the problem | `decode_tier`: `picturesThatCantBeReadAreSaid`, "no memory" | `'bench.viewer->status().startsWith(said)' is false. (sRGB fixture · display profile not yet managed)` |
| 71. The panel gets no facts | `decode_tier`: `theInformationPanelNeedsNoDecoder` | `Actual (record.fileFormat): "" Expected (QString(first?"JPEG":"PNG")): "JPEG"` |
| 72. The facts are not kept with a cached photo | `decode_tier`: `theInformationPanelNeedsNoDecoder` | `Actual (record.fileFormat): "" Expected (QString(first?"JPEG":"PNG")): "JPEG"` |
| 73. The check forgets what the codec keeps | `decode_tier`: `whatTheCodecKeepsCountsForFullDetail` | `Actual (bench.viewer->imageTier()): "full" Expected (QString("fit")): "fit"` |
| 74. The viewer does not remember what the codec keeps | `decode_tier`: `whatTheCodecKeepsCountsForFullDetail` | `'!QTest::qWaitFor([&]{return bench.workers.size()>started;},400)' is false.` |
| 75. The cap stays | `decode_client`: `whatTheCodecKeepsRaisesTheCap` | `Actual (DecodeClient::memoryAllowance(JobPriority::Foreground,std::nullopt,G)): 1342177280 Expected (quint64(2304*M)): 2415919104` |
| 75. The cap stays | `decode_tier`: `theLargestPhotosOpenOnASmallPc`, "134 megapixels, progressive" | `'bench.done("a.jpg")&&bench.viewer->fileCount()==3&&!bench.viewer->navigating()' is false. (There isn't enough free memory to open this photo. Close other programs, and it will open by itself.)` |
| 76. Any amount is taken | `decode_tier`: `theClientChecksWhatTheWorkerSays`, "a codec that keeps too much" | `Actual (session.failure?int(*session.failure):-1): -1 Expected (failure): 5` |
| 76. Any amount is taken | `decode_tier`: `theClientChecksWhatTheWorkerSays`, "a codec that keeps less than nothing" | `Actual (session.failure?int(*session.failure):-1): -1 Expected (failure): 5` |
| 77. The admission forgets what the codec keeps | `decode_tier`: `theClientChecksWhatTheWorkerSays`, "a codec that keeps the file" | `Actual (session.leased): 3145728 Expected (std::min(session.asked.first()+held,qint64(240*kMiB))): 103145728` |
| 77. The admission forgets what the codec keeps | `decode_tier`: `twoPhotosThatKeepALotAreNotDecodedTogether` | `Actual (second.failure?int(*second.failure):-1): -1 Expected (int(DecodeFailure::Admission)): 7` |
| 80. The worker never says that the codec keeps a lot | `decode_tier`: `aThumbnailSaysIfTheCodecKeepsALot`, "photo, 36 megapixels, progressive" | `Actual (first.value("phase").toString()=="large"): 0 Expected (held>0): 1` |
| 80. The worker never says that the codec keeps a lot | `decode_tier`: `aThumbnailSaysIfTheCodecKeepsALot`, "RAW preview, 36 megapixels, progressive" | `Actual (first.value("phase").toString()=="large"): 0 Expected (held>0): 1` |
| 81. It says so for any buffered photo | `decode_tier`: `aThumbnailSaysIfTheCodecKeepsALot`, "photo, 16 megapixels, progressive" | `Actual (first.value("phase").toString()=="large"): 1 Expected (held>0): 0` |
| 81. It says so for any buffered photo | `decode_tier`: `aThumbnailSaysIfTheCodecKeepsALot`, "RAW preview, 16 megapixels, progressive" | `Actual (first.value("phase").toString()=="large"): 1 Expected (held>0): 0` |
| 82. It says so again | `decode_tier`: `aThumbnailSaysIfTheCodecKeepsALot`, "photo, 121 megapixels, progressive" | `'second=="thumb"\|\|second=="error"' is false. (large)` |
| 82. It says so again | `decode_tier`: `aThumbnailSaysIfTheCodecKeepsALot`, "RAW preview, 36 megapixels, colours apart" | `'second=="thumb"\|\|second=="error"' is false. (large)` |
| 83. Two large thumbnails at the same time | `thumbnails`: `largePhotosAreDecodedAlone` | `Actual (test.alone()): 2 Expected (1): 1` |
| 84. A large thumbnail does not give way | `thumbnails`: `aLargePhotoGivesWay` | `Actual (test.service.pending()): 0 Expected (1): 1` |
| 85. It starts while a photo is decoded | `thumbnails`: `aLargePhotoGivesWay` | `Actual (test.asked().size()): 2 Expected (1): 1` |
| 86. Any amount is taken from the thumbnail worker | `thumbnails`: `misbehavingWorkersFailTheJobOnly`, "large, too much" | `'got.failed.contains(first)' is false. (a protocol violation must fail the job, not produce an image)` |
| 87. It may say twice that a photo is large | `thumbnails`: `misbehavingWorkersFailTheJobOnly`, "large, twice" | `'got.done(first) && got.done(second)' is false.` |
| 88. A large thumbnail books its picture only | `thumbnails`: `largePhotosAreDecodedAlone` | `'test.scheduler.admittedBytes() > 100000000 && test.scheduler.admittedBytes() < 101000000' is false.` |
| 88. A large thumbnail books its picture only | `thumbnails`: `aLargePhotoGivesWay` | `Actual (test.scheduler.admittedBytes()): 16384 Expected (qint64(240) << 20): 251658240` |
| 89. Large ones do not wait for the others | `thumbnails`: `largePhotosAreDecodedAlone` | `Actual (test.alone()): 2 Expected (1): 1` |
| 90. No pause after giving way | `thumbnails`: `aLargePhotoGivesWay` | `Actual (test.service.pending()): 0 Expected (1): 1` |
| 91. All that the codec keeps is booked | `decode_tier`: `aPhotoThatKeepsALotOpensBesideASmallJob`, "the first step" | `Actual (told) size: 1 Expected (QStringList()) size: 0` |
| 91. All that the codec keeps is booked | `decode_tier`: `aPhotoThatKeepsALotOpensBesideASmallJob`, "full detail" | `'(bench.shows("a.jpg")&&bench.viewer->imageFinal())\|\|!told.isEmpty()' is false. (sRGB fixture · display profile not yet managed)` |
| 91. All that the codec keeps is booked | `decode_tier`: `twoPhotosThatKeepALotAreNotDecodedTogether` | `'!first.failure' is false.` |
| 91. All that the codec keeps is booked | `decode_tier`: `theClientChecksWhatTheWorkerSays`, "a codec that keeps more than all reads share" | `Actual (session.leased): 303145728 Expected (std::min(session.asked.first()+held,qint64(240*kMiB))): 251658240` |
| 93. The client says another share than it books | `decode_tier`: `theClientChecksWhatTheWorkerSays`, "a codec that keeps more than all reads share" | `Actual (session.admitted): 303145728 Expected (session.leased): 251658240` |
| 94. The viewer waits for room for all that the codec keeps | `decode_tier`: `fullDetailStartsNoDecoderUntilThereIsRoom` | `'bench.shows("a.jpg")&&bench.viewer->imageFinal()' is false. (sRGB fixture · display profile not yet managed)` |
| 95. Full detail starts a decoder each time a small job ends | `decode_tier`: `fullDetailStartsNoDecoderUntilThereIsRoom` | `'!QTest::qWaitFor([&]{return bench.workers.size()>2;},500)' is false.` |
| 96. A photo does not wait for a large job | `decode_tier`: `aPhotoWaitsForALargeJob`, "it ends" | `Actual (told) size: 1 Expected (QStringList()) size: 0` |
| 96. A photo does not wait for a large job | `decode_tier`: `aPhotoWaitsForALargeJob`, "it doesn't" | `Actual (told) size: 1 Expected (QStringList()) size: 0` |
| 97. No memory for the copy is a problem of the decoder | `animation_stream`: `noMemoryForAPicture`, "for the viewer's own copy" | `Actual (controller.problem()): "decoder" Expected (QString("memory")): "memory"` |
| 98. A search for a page is not left | `animation_stream`: `longDocumentOnASlowDrive` | `Actual (controller.frameCount()): 100 Expected (0): 0` |
| 99. A refusal is not remembered | `decode_tier`: `aNeighbourThatCantBeReadAheadIsAskedOnce`, "too large beside the photo on screen" | `'!QTest::qWaitFor([&]{return asked()>1;},500)' is false.` |
| 99. A refusal is not remembered | `decode_tier`: `aNeighbourThatCantBeReadAheadIsAskedOnce`, "too little free memory" | `'!QTest::qWaitFor([&]{return asked()>1;},500)' is false.` |
| 100. An error is not remembered | `decode_tier`: `aNeighbourThatCantBeReadAheadIsAskedOnce`, "it can't be decoded" | `'!QTest::qWaitFor([&]{return asked()>1;},500)' is false.` |
| 101. A change of the neighbour is not seen | `decode_tier`: `aNeighbourThatCantBeReadAheadIsAskedOnce`, "too large beside the photo on screen" | `Actual (asked()): 1 Expected (2): 2` |
| 101. A change of the neighbour is not seen | `decode_tier`: `aNeighbourThatCantBeReadAheadIsAskedOnce`, "it can't be decoded" | `Actual (asked()): 1 Expected (2): 2` |
| 102. The memory is not looked at again | `decode_tier`: `aNeighbourThatCantBeReadAheadIsAskedOnce`, "too little free memory" | `Actual (asked()): 1 Expected (2): 2` |
| 107. No picture in another format is large | `decode_tier`: `aThumbnailSaysIfTheCodecKeepsALot`, "PNG, 36 megapixels" | `Actual (first.value("phase").toString()=="large"): 0 Expected (held>0): 1` |
| 107. No picture in another format is large | `decode_tier`: `aThumbnailSaysIfTheCodecKeepsALot`, "TIFF, 36 megapixels" | `Actual (first.value("phase").toString()=="large"): 0 Expected (held>0): 1` |
| 108. One of 24 megapixels is large | `decode_tier`: `aThumbnailSaysIfTheCodecKeepsALot`, "PNG, 25 megapixels" | `Actual (first.value("phase").toString()=="large"): 1 Expected (held>0): 0` |
| 108. One of 24 megapixels is large | `decode_tier`: `aThumbnailSaysIfTheCodecKeepsALot`, "TIFF, 25 megapixels" | `Actual (first.value("phase").toString()=="large"): 1 Expected (held>0): 0` |
| 109. The largest photos leave no room for small jobs | `decode_tier`: `theLargestPhotoLeavesRoomForSmallJobs` | `Actual (session.leased): 268435456 Expected (qint64(240*kMiB)): 251658240` |
| 109. The largest photos leave no room for small jobs | `failed_open_ui`: `theLargestPhotoOpensBesideAThumbnail` | `Actual (told) size: 1 Expected (QStringList()) size: 0` |
| 85. It starts while a photo is decoded | `thumbnails`: `aLargePhotoThatEndsLate` | `'!QTest::qWaitFor([&] { return test.alone() > 1; }, 1500)' is false.` |
| 90. No pause after giving way | `thumbnails`: `aLargePhotoThatEndsLate` | `Actual (test.service.active()): 1 Expected (0): 0` |
| 110. No pause once the process has ended | `thumbnails`: `aLargePhotoThatEndsLate` | `Actual (test.service.active()): 1 Expected (0): 0` |
| 111. A photo that waits has no place | `decode_tier`: `aPhotoWaitsForALargeJob`, "it ends" | `'!QTest::qWaitFor([&]{return scheduler.activeForegroundJobs()==0;},300)' is false.` |
| 112. The place stays when the photo is left | `decode_tier`: `aPhotoWaitsForALargeJob`, "another photo" | `Actual (scheduler.activeJobCount()): 2 Expected (1): 1` |
| 113. No look at the memory before a large thumbnail | `fs_watch`: `largeThumbnailNeedsFreeMemory` | `Actual (failed.count()): 0 Expected (1): 1` |
| 114. Full detail that waits has no place | `decode_tier`: `fullDetailStartsNoDecoderUntilThereIsRoom` | Not run yet |
| 115. A step does not wait for the decoder before it | `decode_tier`: `aStepWaitsForTheDecoderBeforeIt`, "the first step" | Not run yet |
| 116. Full detail loses its place when something small ends | `decode_tier`: `fullDetailStartsNoDecoderUntilThereIsRoom` | Not run yet |
| 103. A look each second | `animation_stream`: `waitingProcessIsLookedAt` | `'QTest::qWaitFor([&] { return bool(checks() >= 25); }, kDeadline)' is false. (checks() >= 25)` |
| 104. A look while nothing waits | `animation_stream`: `waitingProcessIsLookedAt` | `'!QTest::qWaitFor([&] { return checks() > 0; }, 500)' is false.` |
| 105. No look while the animation is hidden | `animation_stream`: `waitingProcessIsLookedAt` | `'QTest::qWaitFor([&] { return bool(checks() >= seen + 25); }, kDeadline)' is false. (checks() >= seen + 25)` |
| 106. A process may write a little while idle | `animation_stream`: `processThatWritesWhileIdle`, "says one thing more" | `'QTest::qWaitFor([&] { return bool(int(AnimationTestHooks::processes) == 0); }, kDeadline)' is false. (int(AnimationTestHooks::processes) == 0)` |
| 78. The stored size | `format_gaps`: `infoSaysHowThePngIsTurned` | `Actual (QSize(record.storedWidth, record.storedHeight)): QSize(8x12) Expected (QSize(12, 8)): QSize(12x8)` |
| 79. The format | `metadata`: `formatsByContent` | `Actual (record.fileFormat): "" Expected (shown): "PNG"` |

`errorWhileCounting` also failed without its fix in run 1. `pagesFollowTheirOrientation` and `heldByAPage` replace two tests of the reviewer that failed at `579cae25`.

`aPhotoTooLargeForFullDetailStaysScaled`, `onlySeveralPicturesOpenAnAnimation`, `picturesThatCantBeReadAreSaid` and `theInformationPanelNeedsNoDecoder` visit two photos twice, by steps. After each visit they check that the first two came from a decode, and the others from the cache with only a check of the revision.

The row asks for a test in `tests/animation_tests.cpp` that a superseded load stops. It is in `tests/animation_stream_tests.cpp` instead, where the reads are counted.

## Results on Linux

GCC, Release, offscreen, in the project's build container without network.

**Run 1: `0d2cfc12` (parts 1 and 2, with the three build lines). It compiled. 6 of 7 passed.**

```text
1/7 Test #34: animation ........................   Passed    2.96 sec
2/7 Test #79: decode_client ....................   Passed    7.07 sec
3/7 Test #80: decode_tier ......................   Passed  127.10 sec
4/7 Test #84: failed_open_ui ...................   Passed  187.20 sec
5/7 Test #94: gif_clear_pixels .................   Passed    1.94 sec
6/7 Test #95: animation_stream .................***Failed   70.17 sec
7/7 Test #96: animation_visibility_ui ..........   Passed    5.35 sec

FAIL!  : AnimationStreamTests::errorWhileCounting() Compared values are not the same
   Actual   (controller.frameCount()): 2
   Expected (0)                      : 0
Totals: 110 passed, 1 failed, 0 skipped, 0 blacklisted, 70154ms
```

- **Cause:** a real fault in the app, which `claude/animation-stream` had too (its fix is `1d0b0481`). The file became shorter while its pictures were counted. A read then got only a part of what it asked for, and that counted as the end of the animation.
- **Fix:** `017ae123`. Such a read is a read error now.
- **Lesson:** a read that gives less than it should, in front of the expected end of the file, is an error and not the end.
- `largestPictures` passed. The whole program took 70 of its 240 seconds; the log has no time for this test alone.

**Run 2: `017ae123` (all three parts).** It compiled. 19 of 20 passed.

```text
 1/20 Test  #8: thumbnails .......................   Passed    4.60 sec
 2/20 Test #23: fs_watch .........................   Passed   72.81 sec
 3/20 Test #31: cache ............................   Passed    2.32 sec
 4/20 Test #32: io_scheduler .....................   Passed    0.11 sec
 5/20 Test #33: metadata .........................   Passed    0.03 sec
 6/20 Test #34: animation ........................   Passed    3.00 sec
 7/20 Test #39: format ...........................   Passed    2.78 sec
 8/20 Test #49: translation_coverage_ui ..........   Passed   22.06 sec
 9/20 Test #51: command_routing ..................   Passed    6.86 sec
10/20 Test #74: reader_limits ....................   Passed    1.52 sec
11/20 Test #75: metadata_safety ..................   Passed    0.17 sec
12/20 Test #77: literal_text_ui ..................   Passed    7.07 sec
13/20 Test #79: decode_client ....................   Passed    7.12 sec
14/20 Test #80: decode_tier ......................***Failed  141.71 sec
15/20 Test #84: failed_open_ui ...................   Passed  190.84 sec
16/20 Test #90: format_fixtures ..................   Passed    2.86 sec
17/20 Test #91: format_gaps ......................   Passed    0.37 sec
18/20 Test #94: gif_clear_pixels .................   Passed    2.31 sec
19/20 Test #95: animation_stream .................   Passed   71.87 sec
20/20 Test #96: animation_visibility_ui ..........   Passed    5.49 sec

FAIL!  : DecodeTierTests::theInformationPanelNeedsNoDecoder() Compared lists differ at index 2.
   Actual   (bench.purposes): "decode"
   Expected ((QStringList{"decode","decode","revision","revision"})): "revision"
   Loc: [/src/tests/decode_tier_tests.cpp(983)]
Totals: 202 passed, 1 failed, 0 skipped, 0 blacklisted, 141680ms
```

- **Cause, from reading the code:** a mistake in the new test. It opens the photos again with `open()`, which always decodes anew. Only `next()` and `previous()` take a photo from the cache. The format, orientation and sizes in the panel were right on all four visits, but none of them came from the cache.
- **The same mistake was in two other new tests,** `aPhotoTooLargeForFullDetailStaysScaled` and `onlySeveralPicturesOpenAnAnimation`. They passed, but their second visit wasn't from the cache either.
- **Corrected in all three** with `ad40ecf4`. They passed in run 3.
- **Lesson:** a test that is meant to use the cache steps with `next()` or `previous()`, and checks that no second decode was started.

**Run 3: `579cae25`.** 19 of 20 passed. `failed_open_ui` failed in `aChangeThatStaysUnreadableKeepsThePicture` ("told after 2882 ms"), a known fault of the test that `58c35b71` corrects on `main`.

**Run 4: `6d7c7429`, with the fixes for the review.** 19 of 20 passed.

```text
 1/18 Test #95: animation_stream .................   Passed  132.53 sec
 2/18 Test #80: decode_tier ......................   Passed  146.28 sec
 3/18 Test #49: translation_coverage_ui ..........   Passed   20.84 sec
 4/18 Test #77: literal_text_ui ..................   Passed    7.18 sec
 5/18 Test #51: command_routing ..................   Passed    6.91 sec
 6/18 Test #79: decode_client ....................   Passed    7.06 sec
 7/18 Test  #8: thumbnails .......................   Passed    4.08 sec
 8/18 Test #96: animation_visibility_ui ..........   Passed    5.55 sec
 9/18 Test #90: format_fixtures ..................   Passed    2.94 sec
10/18 Test #39: format ...........................***Failed    2.66 sec
11/18 Test #74: reader_limits ....................   Passed    1.49 sec
12/18 Test #34: animation ........................   Passed    3.00 sec
13/18 Test #91: format_gaps ......................   Passed    0.36 sec
14/18 Test #75: metadata_safety ..................   Passed    0.16 sec
15/18 Test #32: io_scheduler .....................   Passed    0.10 sec
16/18 Test #33: metadata .........................   Passed    0.03 sec
17/18 Test #94: gif_clear_pixels .................   Passed    1.95 sec
18/18 Test #84: failed_open_ui ...................   Passed  195.53 sec
1/2 Test #23: fs_watch .........................   Passed   73.58 sec
2/2 Test #31: cache ............................   Passed    2.98 sec

FAIL!  : FormatTests::testBitmapOverSizeLimit() 'error.startsWith("Image decode failed")' returned FALSE. (Invalid or unsupported image dimensions.)
   Loc: [/src/tests/format_tests.cpp(1127)]
Totals: 168 passed, 1 failed, 0 skipped, 0 blacklisted, 2643ms
```

- **Cause:** the test expected the message of a failed read. A thumbnail has the same limits as the photo now, so the file is refused before that. The test expects this now (`7f5e1d6a`).
- **Lesson:** when a check moves to the front, look for tests that expect the message of the later one.

**Run 5: `7f5e1d6a`.** `format` passed.

**Runs at `058539bc`, `9eb4c86a`, `c49ab8a4`, `1e192da3` and `82d0c35e`** never started. They were outdated by newer code.

**Run 6: `c142f7a5`, and its new tests on `9eb4c86a`.** Neither compiled, so no test ran.

- **Cause:** `theLargestPhotoLeavesRoomForSmallJobs` used the name `large`, which exists only inside another test function. Corrected in `45060176`.
- **Lesson:** look up each helper that a new test uses at the place where it is declared, when nothing can be compiled before the push.

**Run 7: `45060176`, the full list.** 20 of 22 programs passed.

```text
 1/20 Test #104: animation_stream .................   Passed  107.57 sec
 2/20 Test  #50: translation_coverage_ui ..........   Passed   21.15 sec
 3/20 Test  #83: literal_text_ui ..................   Passed    7.86 sec
 4/20 Test  #52: command_routing ..................   Passed    7.25 sec
 5/20 Test  #85: decode_client ....................   Passed    7.07 sec
 6/20 Test   #8: thumbnails .......................   Passed    8.77 sec
 7/20 Test #105: animation_visibility_ui ..........   Passed    5.55 sec
 8/20 Test  #40: format ...........................   Passed    2.80 sec
 9/20 Test  #96: format_fixtures ..................   Passed    3.11 sec
10/20 Test  #34: animation ........................   Passed    3.00 sec
11/20 Test #103: gif_clear_pixels .................   Passed    2.16 sec
12/20 Test  #75: reader_limits ....................   Passed    1.68 sec
13/20 Test #100: format_gaps ......................   Passed    0.35 sec
14/20 Test  #81: metadata_safety ..................   Passed    0.18 sec
15/20 Test  #32: io_scheduler .....................   Passed    0.10 sec
16/20 Test  #33: metadata .........................   Passed    0.03 sec
17/20 Test  #80: path_writes ......................   Passed    0.08 sec
18/20 Test  #90: failed_open_ui ...................   Passed  193.23 sec
19/20 Test  #99: step_without_listing .............***Failed   67.68 sec
20/20 Test  #86: decode_tier ......................***Failed  265.50 sec
1/2 Test #23: fs_watch .........................   Passed   76.02 sec
2/2 Test #31: cache ............................   Passed    2.53 sec

FAIL!  : DecodeTierTests::aStepWaitsForTheDecoderBeforeIt(the first step)
         (and "the first step, and it hangs"), line 1242, the setup
Totals: 251 passed, 2 failed, 0 skipped, 0 blacklisted, 265473ms

FAIL!  : StepWithoutListingTests::aStepListsNothing(modified-reversed) Compared lists differ at index 0.
   Actual   (there): "p0032.jpg 59/60"
   Expected (back): "p0031.jpg 58/60"
Totals: 75 passed, 1 failed, 2 skipped, 0 blacklisted, 67666ms
```

- **`decode_tier`, cause:** the setup waited until a photo of 256 MiB had booked all its bytes. It books 240 MiB now, as intended. And beside that, a small first step of the next photo has room, so nothing would wait.
- **Fix:** the test expects 240 MiB and gives the next photo a large first step. Each part of the setup is a check of its own.
- **Lesson:** when a limit changes, look for tests that work out the old amount themselves, not only for those that name it.
- **`step_without_listing`:** not from this packet. The photo stood at 59 of 60, so the test ran out of photos. Batch 18 (`2fe28c8e`) has the fix. It comes with `main`.

**Run 8: the faults at `45060176`.** All 139 failed, see the table. These ran without a fault: `animation_stream`, `decode_client`, `thumbnails`, `animation`, `gif_clear_pixels`, `format_gaps`, `metadata`, `failed_open_ui` and `fs_watch` passed, and `decode_tier` failed in the same two rows.

**Run 9: the new tests of photos and thumbnails on `9eb4c86a`,** the code before the second review.

- `decode_tier`: 21 rows failed, as they must: `aThumbnailSaysIfTheCodecKeepsALot` (8), `theClientChecksWhatTheWorkerSays` (2), `theLargestPhotoLeavesRoomForSmallJobs`, `twoPhotosThatKeepALotAreNotDecodedTogether`, `aPhotoThatKeepsALotOpensBesideASmallJob` (2), `fullDetailStartsNoDecoderUntilThereIsRoom`, `aPhotoWaitsForALargeJob` (3) and `aNeighbourThatCantBeReadAheadIsAskedOnce` (3).
- `thumbnails`: `largePhotosAreDecodedAlone` and `aLargePhotoGivesWay` failed, as they must. Then the program reached its limit of 180 seconds, because a `QTRY` that fails waits much longer than its own limit. So `aLargePhotoThatEndsLate` has no result there. The faults 85, 90 and 110 show that it can fail.

No program in these runs can skip all of its tests: each `QSKIP` is in a single test function. `long_paths`, which is new in the queued list, skips everything on Linux.

## Grant check

`git diff --name-only 34293cb9 HEAD`: all files are in the row's grant, except these.

Granted later by the lead, for part 3:

- `src/app/metadata_parser.cpp` and the tests that call it
- `src/app/gif_clear_pixels.hpp` and `src/app/icon_picture.hpp`, which moved to `src/worker`, and the reading functions of `src/app/image_formats.hpp`
- Root `CMakeLists.txt`, one line: `add_dependencies(animation_tests glancelot-decoder)`
- `include/glancelot/animation_controller.hpp`: the property `problem`
- `cmake/AnimationStreamTests.cmake`: `TIMEOUT 400` and `COST 133` for `animation_stream`. The tests of this packet make it longer: 53 seconds at `3c8781e9`, 108 with them, both on Linux
- `docs/contracts/DECODE-TIER.md` and `docs/SUPPORTED-CAPABILITIES.md`

- `src/app/animation_stream.hpp` came with ANIMATION-STREAM, after the row was written. It holds the reading that this row moves out of `src/app/animation_controller.cpp`.
- `src/app/metadata_payload.hpp` belongs to the parser, and `src/app/decode_cache.hpp` keeps the facts with the photo.
- `src/app/picture_facts.hpp` is new.
- `src/app/thumbnail_service.cpp`, `tests/thumbnail_tests.cpp` and `src/app/io_job_lease.hpp`, for the limits that the lead asked for after the second review. The header of the service is unchanged.

Not named in a grant:

- `translations/glancelot_en_XA.ts` has the new strings.
- `tests/distinct_names_tests.cpp` and `tests/long_paths_tests.cpp`, for the merge with `main`.
- `tests/fs_watch_tests.cpp`: one test, `largeThumbnailNeedsFreeMemory`. It is the only program with the thumbnail service, the real decoder process and made-up memory figures.
- This handoff.

## Unverified

- Windows: nothing was compiled or run there. **Look at `largestPictures` in the first run:** it handles 64 pictures of 256 MiB. The whole program took 108 seconds on Linux at `45060176`, and its limit is 400 seconds.
- The longer time for a large thumbnail. No test waits for it.
- The end of a wake-up for full detail (F2): no test fails without it.
- The time that ordinary folders take, beyond reading the code: the thumbnail of an ordinary photo takes the same steps as before.
- Smoothness of large GIF and WebP files, and the time of one request, on a screen.
- A network share that goes away during a read.
- A process that ends right after it has closed the file. `run()` looks for that, but no test does: a test can't see when the viewer could notice it.
- What a JPEG file cut off in its pixels looks like. The codec fills the rest with grey and reports no error, as before. A test of that isn't part of this packet.

## Open questions for the lead

None. Answered: `TIMEOUT` of `animation_stream` is 400 seconds now. The changes in `distinct_names` and `long_paths` are fine.
