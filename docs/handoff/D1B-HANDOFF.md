# D1B handoff

**Not compiled, run or measured yet.** Building on the Windows PC has stopped. The code was read twice for GCC and MSVC. The first run is on the Linux test machine.

**The packet has two parts that can land one after the other.** Together they are a little over 1,500 changed lines.

1. Photos: `e766ee79`. Very large photos, damaged files, and the number of pictures in the probe.
2. Animations and pages: `3871aa90` and the commit of this handoff. It needs part 1.

- **Branch:** `claude/d1b`
- **PR:** [dvortsis/glancelot#130](https://github.com/dvortsis/glancelot/pull/130), draft
- **Exact base:** `5e8a6b330a8d8491d828dde03177e2bcf7ac0801` (`claude/animation-stream`, PR 118)
- **Code tip:** the commit of this handoff

**The row isn't fully met.** `src/app/metadata_parser.cpp` still constructs an image reader in the viewer process, and the search for read calls under `src/app` still finds shared helpers. Both need a grant: see questions 1 and 2.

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
- **The limits of 268 and 134 megapixels are estimates** of what the JPEG codec holds. They need a measurement.
- **The controller reports a problem in the dynamic property `problem`** ("file" or "decoder"), because its header is a shared file.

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

## Tests, and the change that must make each fail

None of these changes has been tried yet.

`decode_tier`:

| Test | Change that must fail it |
| --- | --- |
| `aLargePhotoIsScaledByTheCodec` | "window": use `kMaxPictureBytes` for Fit in `maxSourceBytes`. "very large window": drop the loop in `fitSize`. Refusal: use the Fit limit for Full |
| `theLargestPhotoDependsOnItsKind` | 144 MP: halve the limit for scaling. 289 MP: double it. Progressive: return `false` from `jpegIsBuffered`, or `kFitMaxSourceBytesWhole` for it. Side: drop the check of `kMaxPictureSide` |
| `aDamagedFileIsNotAnUnknownOne` | Damaged rows: return `false` from `hasSignature`. Unknown rows: return `true` |
| `theProbeSaysWhetherThereAreMorePictures` | Return 1, or 2, from `oneOrSeveral`; ignore the byte order in `hasSecondPage`; don't restore the position of the source |
| `aPhotoTooLargeForFullDetailStaysScaled` | Return `false` from `tooLargeForFull()`; drop its text from the status or the copy message |
| `aPhotoTooLargeForFullDetailThatFails` | Report the size before the failure |
| `onlySeveralPicturesOpenAnAnimation` | Always call `animationController.load`; call it never; don't fill `singles` |
| `picturesThatCantBeReadAreSaid` | Drop the connection to `animationProblemChanged()`; don't clear the property in `dropStream()` |

`animation_stream`:

| Test | Change that must fail it |
| --- | --- |
| `closingEndsTheProcess` | Don't call `close()` in the job of `cancel()`. The process has nothing to do then in most cases, so nothing else ends it |
| `closingDuringAHang` | Ignore `m_stop` in `ask()` |
| `decoderFails`, "stops" | Don't leave the loop in `ask()` when the process has ended (the row then takes the full deadline, so compare its time), or don't report the problem |
| "says nothing" | Drop the deadline |
| "another version", "answers something else", "another picture" | Drop the check of `protocol`, `id` or `number` |
| "more pixels than there is room", "too wide", "no size" | Drop that part of the check of the size |
| "no JSON" | Drop the checks of the parse error and of `protocol` together: each of them catches it |
| "a line without end" | Drop the check of `kMaxControlBytes` (the row then ends with the deadline, so compare its time) |
| "wants too much memory" | Drop the check against `kMaxPictureBytes` |
| "stops when it is opened" | Don't report the problem in the branch for stills |
| All rows: two processes, then three | Start again after the second failure without the user; or don't clear `m_broken` in `focus()` |
| `fileCanBeReplaced`: no process is left | Don't call `close()` in `stopReading()` |
| All rows: nothing said about the next file | Don't clear the property in `dropStream()` |
| `processThatEndsWhileIdle` | Treat a failed `release()` as a broken file |
| `noDecoder` | Report nothing when the program can't start |
| `ownProfile` | Skip `toSrgb` in `writeSrgb`; swap red and blue there |
| `largestPictures` | Keep two pictures at least in `room()` |
| `cleanup`: no process is left | Don't call `end()` when an animation is closed |

"Wants too much memory" also passes without its check on a PC that can't provide 512 MiB, because the segment can't be created then.

Others:

- `animation`, `testLateFrameOfLongGif`: let the process answer every request after the 64th picture with that picture.
- `gif_clear_pixels`, `playedFrames`: write a clear pixel's colour in `writeSrgb`.

The row asks for a test in `tests/animation_tests.cpp` that a superseded load stops. It is in `tests/animation_stream_tests.cpp` instead, where the reads are counted.

## Run on Linux

Build targets: `glancelot-decoder`, `glancelot`, and the test programs of these tests.

- First: `decode_tier`, `decode_client`, `animation`, `animation_stream`, `animation_visibility_ui`, `gif_clear_pixels`, `failed_open_ui`
- Then: `format`, `format_fixtures`, `format_gaps`, `reader_limits`, `command_routing`, `cache`, `io_scheduler`, `fs_watch`, and the translation coverage test

`animation_stream` has a limit of 240 seconds in CTest. `largestPictures` reads 64 pictures of 256 MiB and needs about 2 GB of free memory. Look at its time first. It expects 256 MiB and 1 KB, with a limit of 256 MiB: one picture is always kept, and each counts 1 KB more than its pixels.

## Grant check

`git diff --name-only 5e8a6b33..HEAD`: all files are in the row's grant, except these.

- `src/app/animation_stream.hpp` came with ANIMATION-STREAM, after the row was written. It holds the reading that this row moves out of `src/app/animation_controller.cpp`.
- `translations/glancelot_en_XA.ts` has the new strings.
- This handoff.

## Unverified

- Everything above: the code hasn't been compiled.
- Smoothness of large GIF and WebP files, and the time of one request, on any system.
- The memory that very large JPEG files take.
- A network share that goes away during a read.
- A process that ends right after it has closed the file. `run()` looks for that, but no test does: a test can't see when the viewer could notice it.
- What a JPEG file cut off in its pixels looks like. The codec fills the rest with grey and reports no error, as before. A test of that isn't part of this packet.

## Open questions for the lead

1. **`src/app/metadata_parser.cpp` still constructs an image reader in the viewer process** for the format, size and orientation of each photo. So the row's "no image reader" isn't met yet. The test here shows only that a file with one picture opens no animation. Proposal: the probe also reports format and orientation, and the parser takes them from there. That file isn't in the grant, and other tests call the parser directly.
2. **The search for read calls under `src/app` still finds the shared helpers** `image_formats.hpp`, `gif_clear_pixels.hpp` and `icon_picture.hpp`. Move them to `src/worker` in the same change as 1, because the parser uses the first.
3. **Root `CMakeLists.txt`:** `add_dependencies(animation_tests glancelot-decoder)`. Without it, `animation` fails in a build of that target alone. The branch also lacks the lines that include `cmake/AnimationStreamTests.cmake` and `cmake/GifClearPixelsTests.cmake`; the second is on `main`.
4. **`include/glancelot/animation_controller.hpp`:** a real property in place of the dynamic one.
5. **`docs/contracts/DECODE-TIER.md`:** describe the animation mode, the limits above, and version 3 of the messages.
6. **`docs/SUPPORTED-CAPABILITIES.md`,** lines 20 and 104 to 106, describe the old limits.
