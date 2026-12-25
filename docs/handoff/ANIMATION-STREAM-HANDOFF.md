# ANIMATION-STREAM handoff

- **Branch:** `claude/animation-stream`
- **PR:** [dvortsis/glancelot#118](https://github.com/dvortsis/glancelot/pull/118), draft
- **Exact base:** `7994e8e587e177805706d8cf6a4bdd639c33dfe4` (`claude/gif-clear-pixels`, PR 113). Its reviewed tip `3826c8ee2ff0b6470a05732ff9abd172086a8499` is merged in, without conflicts
- **Code tip:** the commit before this handoff
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022

## What changed

On `main`, a GIF or WebP file showed picture 64 for every later one while the counter ran on: Qt's readers for both only go forward. The first picture waited for 64 others.

- `src/app/animation_stream.hpp` (new) reads on one worker thread per controller. It goes forward, starts again for the loop and for steps back, and keeps the pictures around the shown one up to a limit in bytes. An animation that fits as a whole is read only once, on a PC with enough memory.
- The first picture appears as soon as it is read. The number of pictures comes from the block headers of a GIF, counted in short parts between two pictures.
- Playback starts with 250 ms of pictures ready, or with all that may be kept. If the next one isn't ready, playback waits for it.
- Steps, jumps and TIFF pages are read on the worker. Until the picture is there, the old one stays, and the counter names the one shown.
- Every read of the file fails once another photo is opened, so a read ends early. Results are taken from the current file only.

The public header `include/glancelot/animation_controller.hpp` is unchanged. No strings changed. `loaded`, which only tests use, now comes when there is nothing left to read.

## The lead has to add

After the line for `GifClearPixelsTests.cmake` in the root `CMakeLists.txt`:

```cmake
  include(cmake/AnimationStreamTests.cmake) # ANIMATION-STREAM
```

The results below were made with both lines in the working copy.

## Files

All are granted: `src/app/animation_controller.cpp`, `src/app/animation_stream.hpp` (new), `tests/animation_stream_tests.cpp` (new), `cmake/AnimationStreamTests.cmake` (new), `tests/animation_tests.cpp`, `tests/gif_clear_pixels_tests.cpp` (a comment, granted later), and this handoff.

In `tests/animation_tests.cpp`, `testFileReplacedOnDisk` expected the counter to say 66 while page 65 was shown. It now expects 65. A lambda named `small` got another name, because `windows.h` defines that word.

## Tests

Windows, offscreen, through `ctest`:

```text
animation ........................   Passed    1.54 sec
command_routing ..................   Passed   15.55 sec
reader_limits ....................   Passed    4.80 sec
format_fixtures ..................   Passed   17.74 sec
format_gaps ......................   Passed    1.46 sec
gif_clear_pixels .................   Passed    8.33 sec
animation_stream .................   Passed   31.00 sec
100% tests passed out of 7
```

`format` passed before the merge of PR 113's last commits and wasn't run again. Afterwards only a few numbers and a name in `animation_stream_tests.cpp` changed, to save time. Three runs of that program:

```text
Totals: 56 passed, 0 failed, 0 skipped, 0 blacklisted, 26315ms
Totals: 56 passed, 0 failed, 0 skipped, 0 blacklisted, 26047ms
Totals: 56 passed, 0 failed, 0 skipped, 0 blacklisted, 25706ms
```

It took 45 to 49 seconds before. Most of that was waiting: `QTRY_VERIFY` looks every 50 ms, and the tests now look every 10 ms. The second loop is checked in one row for GIF and one for WebP, no longer in all six.

### With the old controller

```text
FAIL!  : playsEveryPicture(gif, room for 0)     "counter 64 shows picture 63"
FAIL!  : playsEveryPicture(webp, room for 0)    "counter 64 shows picture 63"
FAIL!  : playsEveryPicture(tiff, room for 0)    colour space: none, not sRGB
FAIL!  : stepsAndJumps(gif, room for 0)         back to 99: counter 99, picture 0
FAIL!  : stepsAndJumps(webp, room for 0)        back to 99: counter 99, picture 0
FAIL!  : quickStepsAreNotLost, stopsAtTheEndWithoutLoop, fileCanBeReplaced, damagedPictureIsPassedOver
FAIL!  : AnimationTests::testFileReplacedOnDisk
```

The other rows for GIF, WebP and TIFF pages in `playsEveryPicture`, and those for GIF and WebP in `stepsAndJumps`, fail in the same way. `otherPhotoInTheMiddle`, `firstPictureComesFirst`, `slowReaderIsWaitedFor` and `largeAnimation` fail too, but the old code never calls their test hooks, so the changes below are their evidence. The old controller ran against versions of these tests from before the last changes to them.

`stepsAndJumps(tiff)`, `endsWhileReading`, `cutOff`, `cutOffAfterTheFirst` and `stills` pass with the old controller as well. They guard what must stay.

### With one thing broken in the new code

| Broken | Test that fails | Result |
| --- | --- | --- |
| Every picture is kept | `playsEveryPicture(gif, room for 10)` | 100 pictures kept |
| Reading on the calling thread | `playsEveryPicture(gif, room for 10)` | 215 reads on the interface thread |
| The counter runs ahead of the picture | `slowReaderIsWaitedFor`, `firstPictureComesFirst` | Counter and picture differ |
| Messages of the old file count | `otherPhotoInTheMiddle` | 0 pictures, not 7 |
| A replaced file is read on | `fileCanBeReplaced` | Playback goes on with the new file |
| The file stays open | `fileCanBeReplaced` | It can't be replaced |
| A damaged picture ends the reading | `damagedPictureIsPassedOver` | Playback stops |
| No animation is kept as a whole | `readsAgainOnlyWhatDoesNotFit(fits exactly)`, `oneAnimationGetsMore` | 212 pictures read, not 100 |
| Several are at the same time | `oneAnimationGetsMore` | The second one is, too |
| The size doesn't matter for that | `readsAgainOnlyWhatDoesNotFit(one too many)` | It isn't read again |
| No check of the code size in the count | `countsLikeTheReader` | 2331 of 2358 files counted like Qt |

## Measurements

100 pictures at 60 per second (20 ms, speed 1.2), 302 shown, so about three loops. Release, performance cores, three runs each. Other builds ran on the PC, so times vary. "Late" is a gap of more than 25 ms.

| File | | First picture | Peak memory | Rate | Late | Wrong picture |
| --- | --- | --- | --- | --- | --- | --- |
| 1920 x 1080, dense, 137 MB | Before | 1587 to 3191 ms | 518 MB | 51 to 59 | 3 to 21 | 108 |
| | After | 46 to 58 ms | 146 to 154 MB | 34 to 39 | 194 to 274 | 0 |
| 1920 x 1080, small changes | Before | 118 to 199 ms | 518 MB | 58 to 59 | 0 to 4 | 108 |
| | After | 32 to 37 ms | 273 MB | 59 to 62 | 3 to 8 | 0 |
| 1280 x 720, dense | Before | 817 to 1046 ms | 232 MB | 59 to 60 | 0 to 1 | 108 |
| | After | 26 to 65 ms | 155 to 264 MB | 60 to 61 | 5 to 9 | 0 |

No picture was dropped after the change. The number of pictures was known after 280 to 335 ms for the dense large file, and with the first picture or up to 174 ms after opening for the others. An earlier build on a busier PC reached 27 pictures per second with the dense file.

The peak includes the reader's own pictures. `load()` takes about 0.1 ms on the interface thread.

### An animation that fits as a whole

Measured after 512 MB were allowed for one, with dense files of 1920 x 1080. The PC was busier than above, more so in the first runs. 302 pictures are nearly five loops of 64.

| Pictures | | First picture | Peak memory | Rate | Late | Longest gap |
| --- | --- | --- | --- | --- | --- | --- |
| 64 | Before | 1921 to 3629 ms | 518 MB | 59 to 60 | 1 | 27 to 35 ms |
| | After | 48 to 108 ms | 518 MB | 46 to 54 | 42 to 48 | 53 to 93 ms |
| 40 | Before | 1327 to 2159 ms | 328 MB | 57 to 60 | 0 to 6 | 21 to 86 ms |
| | After | 64 to 89 ms | 328 MB | 56 to 59 | 18 to 24 | 38 to 64 ms |
| 100, doesn't fit | After | 44 to 142 ms | 131 to 147 MB | 18 to 35 | 250 to 286 | 51 to 115 ms |

The number of late pictures is smaller than one loop, which fits the first pass, when each picture is still being decoded; the measurement doesn't record in which loop they fall. From the second loop on nothing is read, which `readsAgainOnlyWhatDoesNotFit` checks. Before, that decoding was the wait of two to three seconds in front of the first picture.

## Decisions taken

- **Limit of 256 MB,** 32 pictures of 1920 x 1080. It is less on a PC with less than 8 GB of memory or little of it free, but at least 64 MB. An animation always keeps three pictures, however large; pages may keep only the one shown.
- **An animation that fits into 512 MB as a whole stays in memory** (decision of the lead), 64 pictures of 1920 x 1080. That needs a PC with 16 GB; the limit is set at 15, because the system reports a little less than what is built in. It also needs 2 GB free when the animation is opened, on Windows. It is read no further ahead than others, so memory grows as it plays. Pages of documents don't get this.
- **One animation at a time gets the 512 MB,** so two windows take at most 768 MB together. The other one is decoded again on every loop, and gets the memory at its next picture after the first has given it back.
- **Longer animations are decoded again on every loop.** A dense one of 1920 x 1080 plays only as fast as Qt decodes it, 34 to 39 pictures per second here, less while other programs keep the PC busy.
- **The number of pictures is empty until it is known,** then it appears once. A number that grows would flicker.
- **The file is closed whenever nothing is read.** An open file can be deleted or renamed, but other programs can't replace it. It is opened again by name and must have the same size and time. So a long animation pauses at its last kept picture if its file is renamed or deleted from outside.
- **A damaged picture in a WebP file is passed over.** The counter doesn't name it. A damaged picture in a GIF ends the animation there, because Qt's reader stops too.
- **Steps count from the picture that is waited for,** so repeated keys aren't lost. A step back in a long GIF beyond the kept pictures reads from the start and then keeps more of the earlier ones.
- **The first picture of a GIF is only decoded if there is a second,** so still ones cost no decoding here.
- **The header has the whole class,** because a new source file needs a line in the root `CMakeLists.txt`.

## Open questions for the lead

None.

## Not verified

- Linux: not compiled, and `sysconf` for the size of the memory is only used there. Every commit skips CI.
- The full suite, and playback on a real screen.
- APNG stays a still picture, because Qt has no reader for its animation. A test holds that.
- The limit doesn't cover the WebP reader's copy of the file in memory, or the second copy for a file whose first picture leaves a part of the canvas free.
