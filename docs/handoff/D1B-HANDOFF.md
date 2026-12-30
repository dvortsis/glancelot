# D1B handoff

**The code is written, but the present head hasn't been compiled or run.** The last tested commit is `017ae123`, on Linux. Since then only tests, one comment and a hook for tests changed. Still to do, in this order:

1. Run the full list on Linux again. The three corrected cache tests and the two new tests of files that become shorter have never run here.
2. Measure the memory of the largest scaled JPEG photos, and lower the two limits if the estimate was wrong (see "Decisions taken").
3. Try the changes that must make each test fail (see the tables).
4. Build and run the same list on Windows.
5. Then the review.

**The viewer process no longer reads picture files with Qt's readers.** The decoder process does, for photos, animations, pages and the facts in the information panel.

**The packet has three parts that can land one after the other.** Together they are about 2,700 changed lines, of which about 800 only move the reading functions to another folder.

1. Photos: `e766ee79`. Very large photos, damaged files, and the number of pictures in the probe.
2. Animations and pages: `3871aa90`, `8ac1f116`, `0d2cfc12`. It needs part 1.
3. The information panel, the moved functions, the build lines, the contract: `403c2bbb` and `017ae123`. It needs part 2.

After that came `ad40ecf4`, which corrects three tests, and `db111871`, which takes in the two fixes of ANIMATION-STREAM for files that become shorter. Both fixes were already in the reader of the decoder process; their two tests are new here.

- **Branch:** `claude/d1b`
- **PR:** [dvortsis/glancelot#130](https://github.com/dvortsis/glancelot/pull/130), draft
- **Exact base:** `8b65c5b31c3ef60282bf62e127d667d5dd177b16` (`claude/animation-stream`, PR 118), merged in with `db111871`
- **Tested commit:** `017ae1230bfa07370000228ce85bb3bede148ff9`, on Linux only

## What changed

### Part 1: photos

- **The probe says whether a file has one picture or several.** The viewer opens an animation only for several, or if it doesn't know. It remembers files with one picture, so a photo from the cache doesn't start another process either.
- **A photo over 256 MiB of pixels (67 megapixels) shows its scaled picture,** and the status says "Scaled preview: the photo is too large to be shown in full detail." No decoder is started for the full one. This works for JPEG, up to 268 megapixels, or 134 if the codec has to keep the whole file (progressive, for example). Other formats have no scaled decode, so their limit stays.
- **A damaged file is reported as damaged,** by its first bytes. Only unknown content gets the list of supported formats.
- Photos with a side over 32,768 pixels are refused with that reason.

### Part 2: animations and pages

- **One decoder process per open animation or document** (`glancelot-decoder --animation <path>`, `src/worker/animation_reader.hpp`). It reads one picture per request. It ends when another photo is opened, when all pictures are in memory, and when the viewer ends.
- **Pixels come through shared memory,** as for photos. One segment serves the whole animation. The process writes sRGB pixels straight into it, and the viewer copies each picture out once. Pictures that are only passed on the way to a later one aren't transferred.
- **Everything else of ANIMATION-STREAM stays:** which pictures are kept, the limits of memory, when playback starts, the pause while unseen, and the counter. The thread that read the file now waits for the process.
- **Frames and pages are converted to sRGB** by the same function as photos, `toSrgb` in `src/worker/srgb_pixels.hpp`, with `keepHdrColorsInRange`.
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
| One message | 64 KiB |
| Closing | Checked every 10 ms while waiting |
| Memory outside the window of kept pictures | One picture in shared memory, and what the reader holds |

The viewer checks each answer: version, id, kind, picture number, and size against the segment.

## Decisions taken

- **A process per animation, not per picture.** GIF and WebP only go forward, so a new process per picture would read from the start each time.
- **Shared memory, not a pipe,** because a pipe copies each picture at least twice more.
- **One request at a time.** The viewer already reads ahead, so a queue in the process would only add memory.
- **The probe says "one" or "several".** The exact count of a long file comes while the first pictures are already shown.
- **After a crash or a timeout, playback tries once more by itself** when it comes to the missing picture, as ANIMATION-STREAM does after a read error. After that only the user starts another try. With a process that hangs twice, the message can take 30 seconds. The window stays usable meanwhile. A process that ended while it had nothing to do is replaced without a message.
- **Animations take no place in the I/O scheduler,** as before. Holding one for the life of an animation would block other work.
- **The limits of 268 and 134 megapixels are estimates** of what the JPEG codec holds. The measurement was prepared but not run. It has to look at the most memory that the decoder process takes (`VmHWM`) for: 268 megapixels, baseline; 134 megapixels, progressive; both in RGB and in CMYK; with a long edge of 1,024 and of 8,192; and, to compare, 67 megapixels in full.
- **The facts travel with the pixels,** in the messages that are sent anyway, instead of in a request of their own.
- **`MetadataParser::parse` stays, without the decoder's facts.** Its header is a shared file. The app uses `readMetadata` in `src/app/metadata_payload.hpp`. Only tests of tags call `parse`. The lead decided that it goes in a later clean-up.

## Failure and cancellation cases

| Case | Result | Test |
| --- | --- | --- |
| The process ends during a read | Playback stops, with a message | `decoderFails`, "stops" |
| It doesn't answer | The same after the deadline | `decoderFails`, "says nothing" |
| Wrong version, id, number or size, no JSON, endless line | The same | `decoderFails`, eight rows |
| It asks for too much memory, or stops when it is opened | The photo stays as a still picture | `decoderFails`, two rows |
| The program is missing | The same | `noDecoder`, `picturesThatCantBeReadAreSaid` |
| It ends while nothing is read | Another one goes on | `processThatEndsWhileIdle` |
| Another photo is opened during a read or a hang | At most one more read, and the process ends | `closingEndsTheProcess`, `closingDuringAHang` |
| The file is replaced or can't be read | As in ANIMATION-STREAM | `fileCanBeReplaced`, `errorInTheMiddle`, `playsOnAfterAnError` |
| The file becomes shorter while it is open or counted | A read error, never a smaller number of pictures. If its pages were being counted, the photo stays as a still picture | `shorterWhileOpen`, `errorWhileCounting`, `errorWhileCountingPages` |

## Tests, and the change that must make each fail

**None of these changes has been tried yet,** so there is no fail-before evidence. Two exceptions, both under "Results on Linux": `errorWhileCounting` failed without the fix `017ae123`. And the check that a second visit starts only a "revision" process failed in `theInformationPanelNeedsNoDecoder` when the visits used `open()`.

`decode_tier`:

| Test | Change that must fail it |
| --- | --- |
| `aLargePhotoIsScaledByTheCodec` | "window": use `kMaxPictureBytes` for Fit in `maxSourceBytes`. "very large window": drop the loop in `fitSize`. Refusal: use the Fit limit for Full |
| `theLargestPhotoDependsOnItsKind` | 144 MP: halve the limit for scaling. 289 MP: double it. Progressive: return `false` from `jpegIsBuffered`, or `kFitMaxSourceBytesWhole` for it. Side: drop the check of `kMaxPictureSide` |
| `aDamagedFileIsNotAnUnknownOne` | Damaged rows: return `false` from `hasSignature`. Unknown rows: return `true` |
| `theProbeSaysWhetherThereAreMorePictures` | Return 1, or 2, from `oneOrSeveral`; ignore the byte order in `hasSecondPage`; don't restore the position of the source |
| `aPhotoTooLargeForFullDetailStaysScaled` | Return `false` from `tooLargeForFull()`; drop its text from the status or the copy message |
| `aPhotoTooLargeForFullDetailThatFails` | Don't note that the photo is only shown scaled. A second decoder is started then, for the whole photo |
| `onlySeveralPicturesOpenAnAnimation` | Always call `animationController.load`; call it never; don't fill `singles` |
| `picturesThatCantBeReadAreSaid` | Drop the connection to `animationProblemChanged()`; don't clear the property in `dropStream()` |
| `theProbeSaysTheFormatAndTheOrientation` | Leave out `orientation`, or `format` |
| `theInformationPanelNeedsNoDecoder` | Give the panel no facts; or don't keep them with the photo in the cache |

`aPhotoTooLargeForFullDetailStaysScaled`, `onlySeveralPicturesOpenAnAnimation` and `theInformationPanelNeedsNoDecoder` visit two photos twice, by steps. After each visit they check that the first two came from a decode, and the others from the cache with only a check of the revision.

`animation_stream`:

| Test | Change that must fail it |
| --- | --- |
| `closingEndsTheProcess` | Keep the closed animation in memory and don't call `close()` in the job of `cancel()`. Without `close()` alone the test still passes, because the destructor of `AnimationDecoder` ends the process too. The call stays: it ends the process even if something still holds the animation |
| `closingDuringAHang` | Ignore `m_stop` in `ask()` |
| `decoderFails`, "stops", "says nothing", "a line without end" | Let `ask()` wait until the animation is closed: drop the check that the process has ended, the deadline and the check of `kMaxControlBytes` together. The row then waits in vain. One of them alone isn't seen, because the deadline ends the wait too |
| "another version", "answers something else", "another picture" | Drop the check of `protocol`, `id` or `number` |
| "more pixels than there is room", "too wide", "no size" | Drop that part of the check of the size |
| "no JSON" | Drop the checks of the parse error and of `protocol` together: each of them catches it |
| "wants too much memory" | Drop the check against `kMaxPictureBytes` |
| "stops when it is opened" | Don't report the problem in the branch for stills |
| All rows: two processes, then three | Start again after the second failure without the user; or don't clear `m_broken` in `focus()` |
| `fileCanBeReplaced`: no process is left | Don't call `close()` in `stopReading()` |
| All rows: nothing said about the next file | Don't clear the property in `dropStream()` |
| `shorterWhileOpen`, `errorWhileCounting` | Count a read that gets only a part as a good one |
| `errorWhileCountingPages` | Don't look at `failed()` after counting |
| `processThatEndsWhileIdle` | Treat a failed `release()` as a broken file |
| `noDecoder` | Report nothing when the program can't start |
| `ownProfile` | Skip `toSrgb` in `writeSrgb`; swap red and blue there |
| `largestPictures` | Keep two pictures at least in `room()` |
| `cleanup`: no process is left | Don't call `end()` when an animation is closed |

"Wants too much memory" also passes without its check on a PC that can't provide 512 MiB, because the segment can't be created then.

Others:

- `animation`, `testLateFrameOfLongGif`: let the process answer every request after the 64th picture with that picture.
- `gif_clear_pixels`, `playedFrames`: write a clear pixel's colour in `writeSrgb`.
- `format_gaps`, `infoSaysHowThePngIsTurned`: take the displayed size for the stored one. `metadata`, `formatsByContent`: leave out the format.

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
- **Corrected in all three** with `ad40ecf4`, which hasn't run yet. Until it has, the behaviour of these photos from the cache is untested.
- **Lesson:** a test that is meant to use the cache steps with `next()` or `previous()`, and checks that no second decode was started.

No program here can skip all of its tests: each `QSKIP` is in a single test function.

## Grant check

`git diff --name-only 8b65c5b3..HEAD`: all files are in the row's grant, except these.

Granted later by the lead, for part 3:

- `src/app/metadata_parser.cpp` and the tests that call it
- `src/app/gif_clear_pixels.hpp` and `src/app/icon_picture.hpp`, which moved to `src/worker`, and the reading functions of `src/app/image_formats.hpp`
- Root `CMakeLists.txt`, three lines: `add_dependencies(animation_tests glancelot-decoder)`, and the includes of `cmake/GifClearPixelsTests.cmake` and `cmake/AnimationStreamTests.cmake`
- `include/glancelot/animation_controller.hpp`: the property `problem`
- `docs/contracts/DECODE-TIER.md` and `docs/SUPPORTED-CAPABILITIES.md`

- `src/app/animation_stream.hpp` came with ANIMATION-STREAM, after the row was written. It holds the reading that this row moves out of `src/app/animation_controller.cpp`.
- `src/app/metadata_payload.hpp` belongs to the parser, and `src/app/decode_cache.hpp` keeps the facts with the photo.
- `src/app/picture_facts.hpp` is new.

Not named in a grant:

- `translations/glancelot_en_XA.ts` has the new strings.
- This handoff.

## Unverified

- Windows: nothing was compiled or run there.
- Smoothness of large GIF and WebP files, and the time of one request, on a screen.
- A network share that goes away during a read.
- A process that ends right after it has closed the file. `run()` looks for that, but no test does: a test can't see when the viewer could notice it.
- What a JPEG file cut off in its pixels looks like. The codec fills the rest with grey and reports no error, as before. A test of that isn't part of this packet.

## Open questions for the lead

None. For the merge with `main`:

- `tests/distinct_names_tests.cpp` there expects the displayed size from `MetadataParser::parse(photo, 1)`. It has to call `readMetadata` with the size instead, as the lead decided.
- Conflicts are likely in `metadata_parser.cpp`, `metadata_payload.hpp`, `src/worker/main.cpp` and `CMakeLists.txt`, in few lines each.
