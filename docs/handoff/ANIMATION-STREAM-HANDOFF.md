# ANIMATION-STREAM handoff

- **Branch:** `claude/animation-stream`
- **PR:** [dvortsis/glancelot#118](https://github.com/dvortsis/glancelot/pull/118), draft
- **Exact base:** `7994e8e587e177805706d8cf6a4bdd639c33dfe4` (`claude/gif-clear-pixels`, PR 113). Its reviewed tip `3826c8ee2ff0b6470a05732ff9abd172086a8499` is merged in, without conflicts
- **Code tip:** `5e833b94873b06aed451fb551b2665ee2992c792`
- **State:** approved in the fourth review at `2b56aeb3`; the small diff after it is ready to be confirmed. See "State and next step"
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022

## State and next step

The fourth review approved the branch at `2b56aeb3`. After it came two tests, one call for tests in `count()`, and corrections here. The changes listed by the second and third review were made on Linux one at a time; the runs for the two newest tests are queued. Each of the others fails a test, except one that is needed all the same: its moment is too short for a test (see "Needed, but not shown by a test"). Still to do, in this order:

1. **The reviewer's look at the small diff,** `git diff 2b56aeb3..5e833b94`, and this handoff.
2. **The first Windows build since the first review,** with the same four programs.
3. **The include line in the root `CMakeLists.txt`,** from the lead, and then the gate.

## What changed

On `main`, a GIF or WebP file showed picture 64 for every later one while the counter ran on: Qt's readers for both only go forward. The first picture waited for 64 others.

- `src/app/animation_stream.hpp` (new) reads on one worker thread per controller. It goes forward, starts again for the loop and for steps back, and keeps the pictures around the shown one up to a limit in bytes and in number. An animation that fits as a whole is read only once, on a PC with enough memory.
- The first picture appears as soon as it is read. The number of pictures comes from the block headers of a GIF, counted in short parts between two pictures.
- Playback starts with 250 ms of pictures ready, or with all that may be kept. If the next one isn't ready, playback waits for it.
- Steps, jumps and TIFF pages are read on the worker. Until the picture is there, the old one stays, and the counter names the one shown.
- Every read of the file fails once another photo is opened, so a read ends early. Results are taken from the current file only.

No strings changed. `loaded`, which only tests use, now comes when there is nothing left to read.

### After the first review

The review is `docs/verification/ANIMATION-STREAM-REVIEW.md` on `claude/review-animation-stream`. Its fix diff is `f750ca2f` to `19346a6d`.

1. **512 MB per window** (decision of the lead). The token between animations is gone, with its test. Two windows take up to 1 GB together. A window never holds the pictures of two animations: a new file frees the old ones before it reads, also when the old file's read is stuck. Only the old picture on the screen stays, until the new file's first one is there or the photo is closed.
2. **At most 1024 pictures are kept,** and each counts 1 KB more than its pixels. Going forward, the work for one more picture no longer grows with their number. After a step back, up to about 770 kept ones are looked through for each picture read. Delays are added in 64 bits, only up to 250 ms. A damaged picture counts as a kept one, so that list has the same limit.
3. **A read that doesn't return within a second loses its thread, not the next file.** It is left behind with all it needs. At most four can be left behind, and together they may hold about 512 MB (see point 4 of the second review). Beyond either limit, the next animation waits until one returns, and the still photo stays visible. Closing the window waits for a second at most.
4. **An animation that nobody can see stands still** and reads nothing. Then it goes on with the rest of the shown picture's time.
5. **The changes that no test noticed** each fail one now.
6. **Fewer very large pictures are kept,** see "The most memory" below.
7. **Linux:** the limit of a container counts, from `memory.max` or, in the older version, `memory.limit_in_bytes`.

### After the second review

The review is `docs/verification/ANIMATION-STREAM-REVIEW-R2.md` on `claude/review-animation-stream-r2`. Its fix diff is `19346a6d` to `1d0b0481`. It was built and run only on Linux. The results from Windows and the measurements further down are from before it.

1. **A read error while the pictures are counted no longer ends the count.** The counter goes back to where it was before the error, and counting goes on from there once the file can be read again.
2. **The tests no longer depend on the speed of the PC** in the places that the review names. Only the tests of stuck reads give up on a read early; the others wait up to 20 seconds. The test of the remaining time adds up all the time that the animation was seen, which a busy PC can only make longer.
3. **`loaded` also comes if the animation was hidden while its last picture was read.** It comes when the animation is seen again.
4. **All readers that are left behind may hold about 512 MB together,** besides the limit of four.
   - **The reader that is stuck now counts as well** (decision of the lead). So the memory stays bounded, whatever the next file is.
   - **What follows for the user:** a single TIFF or animated WebP file with very large pictures can be over the limit alone, a GIF only together with another one. If its read is stuck, the next animation shows only its still photo until that read returns. Then it plays by itself. Everything else in the viewer goes on.
   - **It is an estimate,** made before the pictures are read. A GIF counts as two canvases of 4 bytes per pixel. An animated WebP counts as two canvases and twice the size of its file, a still one as the size of its file. A TIFF page counts as twice its pixels, plus the page or the file, whichever is smaller. No picture counts for more than Qt's limit for one, 256 MB. How close this comes to the real memory wasn't measured.
5. **A file that becomes shorter while it is read counts as a read error.** The first Linux run found this. A read that got only a part of what the file should hold wasn't an error. The counting takes no partial answers, so it took that for the end of the file and gave 2 as the number of pictures. The size is the one from when the file was opened, so a read at the real end, or one that asks for more than is left, is no error. The decoder's reader (D1B) has the same change.
6. **An error while the pages of a TIFF file are counted** no longer gives a number that is too small. The file stays a still photo until it is opened again. This came from looking for the same pattern. The two readers that put changed bytes in front of Qt's (`FilledCanvasGif`, `TopRowFirstBmp`) pass on what the file gives them, and for animations the file itself remembers the error.

Linux, GCC, offscreen, through `ctest`, at `1d0b0481` with both include lines. No test was skipped:

```text
1/4 Test #34: animation ........................   Passed    1.36 sec    18 passed, 0 skipped
2/4 Test #94: gif_clear_pixels .................   Passed    1.57 sec   113 passed, 0 skipped
3/4 Test #95: animation_stream .................   Passed   47.88 sec    93 passed, 0 skipped
4/4 Test #96: animation_visibility_ui ..........   Passed    5.44 sec     3 passed, 0 skipped
100% tests passed, 0 tests failed out of 4
```

The run before it, at `5e8a6b33`, was red:

```text
FAIL!  : AnimationStreamTests::errorWhileCounting() Compared values are not the same
   Actual   (controller.frameCount()): 2
   Expected (0)                      : 0
Totals: 90 passed, 1 failed, 0 skipped, 0 blacklisted, 48097ms
```

The test was right, and point 5 is the fix. What to do differently: a reader of its own must report a short answer in the middle of a file as an error, and a test for that shortens the file while it is open instead of taking it away.

### After the third review

The review is `docs/verification/ANIMATION-STREAM-REVIEW-R3.md` on `claude/review-animation-stream-r3`. Its fix diff is `8b65c5b3` to `5145a38c`.

1. **`errorWhileCountingPages` can fail now.** The file is whole again, with its old time, after the pages are counted and before the first is read. In the version before, the file stayed short, so the test passed without its fix, and this handoff was wrong to name it as the evidence.
2. **A failed test of stuck reads doesn't spoil the ones after it.** `cleanup()` releases stuck reads and waits for their threads before it compares anything.
3. **The limit for left-behind readers is described** under point 4 of the second review.
4. **More tests for that limit and for the change of thread:** what a reader holds counts until its file is closed (`countsWhatAReaderHolds`), a second stuck read (`secondStalledRead`), a file that changes its thread (`movedFileIsReadOnce`), and pages of every size (`heldByAPage`).
5. **Sizes are compared by division,** in the estimate and in `emptyPicture`.
6. **Pictures of closed files are freed sooner** when a read is stuck and no other thread may be started (`closedPicturesAreFreed`). A thread of the general pool does it if one is free, otherwise the next look a second later.
7. **Tests for changes that nothing noticed,** from the second review's list: `readsAheadAfterStepsBack`, `largePageAmongSmallOnes`, `endWaitsForARead`, and a check at the end of `manyTinyPictures`.

Linux, GCC, offscreen, through `ctest`, at `5145a38c` with both include lines:

```text
1/4 Test #94: gif_clear_pixels .................   Passed    1.50 sec
2/4 Test #34: animation ........................   Passed    1.32 sec
3/4 Test #96: animation_visibility_ui ..........   Passed    5.35 sec
4/4 Test #95: animation_stream .................   Passed   51.90 sec
100% tests passed, 0 tests failed out of 4
```

The log of that run doesn't have the counts. At `c081427a`, before the three newest tests, they were 113, 18, 3 and 108 passed, none skipped. `animation_stream` has 111 now.

#### One thing broken at a time

Linux, the same code. One build holds all the changes, and a variable switches on one of them. Each line is a run of its own, of only the test function or row that it names. The runs were made at `c081427a`, those marked with * at `5145a38c`, and those marked with ** at `5e833b94`. Both add only tests, the second also a call for one. With nothing broken, the same build passes `errorWhileCounting`, `movedFileIsReadOnce` and the tests marked with * and **.

| Broken | Test that fails | Result |
| --- | --- | --- |
| The counter isn't put back after an error | `errorWhileCounting` | 2 pictures, not 6 |
| The end isn't noted when the animation is seen again | `hiddenDuringTheLastPicture` | `loaded` never comes |
| Nothing happens when the animation is seen again | `hiddenDuringTheLastPicture` | The same |
| A part of a read is no error | `shorterWhileOpen` | The part is returned |
| | `errorWhileCounting` | 2 pictures, not none |
| An error while pages are counted is ignored | `errorWhileCountingPages` | The file counts as a document |
| A broken file isn't tried again | `playsOnAfterAnError` | Playback waits forever instead of stopping |
| The time of hiding is taken from the clock | `keepsTheRestOfTheTime` | Seen for 510 ms, not at least 890 |
| No limit in bytes | `stalledReadsHaveALimit`, the four rows in bytes | One more is left behind |
| The reader that is stuck now doesn't count | The same, rows for GIF, WebP and TIFF | The same |
| Those left behind before don't count | The same three | The same |
| No limit in number | `stalledReadsHaveALimit(in number)` | The same |
| Opening a file doesn't count what its reader holds | `stalledReadsHaveALimit` and `countsWhatAReaderHolds`, GIF and WebP | One more; 0 bytes, not 3200 and 12512 |
| Pages don't count | The same two, TIFF | One more; 0 bytes, not 4800 |
| Closing a file doesn't set that back | `countsWhatAReaderHolds`, all three | 3200, 12512 and 4800 bytes, not 0 |
| Sizes aren't compared by division | `heldByAPage`, two rows | Another estimate |
| Closed pictures aren't freed when no thread may be started | `closedPicturesAreFreed(when there may be no new thread)` | They stay |
| The new thread doesn't free them | `closedPicturesAreFreed(by a new thread)` | They stay |
| Nor does the next file | `stalledReadIsLeftBehind` | 160 pictures at once, not 100 |
| The old thread also runs a file that was moved | `movedFileIsReadOnce` | It never ends; then the test crashes |
| A file that was begun is moved | `countsWhatAReaderHolds(gif)` | It is moved |
| No second wait for the last file | `secondStalledRead` | The next file never comes |
| No further wait when the limit is reached | `stalledReadsHaveALimit(in number)` | The same |
| One picture too few is kept at the end of the loop | `readsAgainOnlyWhatDoesNotFit(one too many)` | It is read again |
| A read that returns in time is left behind * | `endWaitsForARead` | The end doesn't wait |
| A large page doesn't make room * | `largePageAmongSmallOnes` | 15,440 bytes are kept; 14,240 are allowed |
| Pictures that were dropped for a step back count as read * | `readsAheadAfterStepsBack`, first part | They are never read ahead |
| Pictures that nobody has read count as read after steps back * | `readsAheadAfterStepsBack`, second part | The same |
| Tiny pictures of an animation that would fit are kept beyond 1024 * | `manyTinyPictures` | More are kept on the way to a later one |
| The worker doesn't ask whether the file is closed ** | `closedWebpIsReadNoFurther` | The run is still to come |
| An error doesn't mark the file as broken while it is counted ** | `unreadablePlaceIsTriedOnce` | The run is still to come |

**One failed test no longer spoils the others.** The whole program without the limit in bytes, at `5145a38c`: 106 passed, 5 failed, none skipped. The five are the four rows in bytes and `closedPicturesAreFreed(when there may be no new thread)`, which needs the limit too. The tests after them pass.

**Needed, but not shown by a test:** `cancel()` drops `m_notify`. While the controller exists, it takes only messages of the current file. The messages at the end of `read()`, `count()` and `endAt()` don't ask whether the file is closed, so after the controller's end only this line prevents a call to it. The moment is too short for a test to hit: `closedWithAMessageUnderWay` and `endsDuringAStalledRead` pass without the line.

### After the fourth review

The review is `docs/verification/ANIMATION-STREAM-REVIEW-R4.md` on `claude/review-animation-stream-r4`. It approved `2b56aeb3`. An earlier version of this handoff said of three lines that something else does the same. That was wrong: all three are needed.

1. **`run()` asks whether the file is closed.** For GIF and TIFF, every read of a closed file fails. Qt's WebP reader holds the whole file in memory, so it would go on up to the picture that was wanted last. `closedWebpIsReadNoFurther` covers that now.
2. **`count()` marks the file as broken after an error.** If the file can be opened as before and only one place in it can't be read, the worker would count up to there again and again without a pause. `unreadablePlaceIsTriedOnce` covers that now. For it, the counting calls the test hook once more; nothing else in the viewer's code changed.
3. **`cancel()` drops `m_notify`,** see above.

Linux, GCC, offscreen, through `ctest`, at `5e833b94`: the run of `animation_stream` is queued, and so are the two runs with one of the lines taken away. Their results follow here.

## Changed outside the first grant

- **`include/glancelot/animation_controller.hpp`, the lead's file:** one property, `visible`, with its getter, setter and signal. The binding needs something to write to. It is true at first, so a controller without the interface works as before.
- **`ui/Main.qml`, granted for this:** one `Binding` beside the photo canvas. It follows the canvas and the window that the canvas is in, so a detached photo plays on beside the grid. The interface looks the same, so no design skill was used.
- **`tests/animation_visibility_ui_tests.cpp`, new:** the same through the shipped `Main.qml`. Its target is in `cmake/AnimationStreamTests.cmake`.

## The lead has to add

After the line for `GifClearPixelsTests.cmake` in the root `CMakeLists.txt`:

```cmake
  include(cmake/AnimationStreamTests.cmake) # ANIMATION-STREAM
```

All results here were made with this line and the one for `GifClearPixelsTests.cmake` in the working copy.

## Files

Granted: `src/app/animation_controller.cpp`, `src/app/animation_stream.hpp` (new), `src/app/image_formats.hpp` (one comparison), `tests/animation_stream_tests.cpp` (new), `cmake/AnimationStreamTests.cmake` (new), `tests/animation_tests.cpp`, `tests/gif_clear_pixels_tests.cpp` (a comment, granted later), `ui/Main.qml` (one binding, granted later), and this handoff. Not granted by name: the header and the new test file above.

In `tests/animation_tests.cpp`, `testFileReplacedOnDisk` expected the counter to say 66 while page 65 was shown. It now expects 65. A lambda named `small` got another name, because `windows.h` defines that word.

## Tests

Windows, offscreen, through `ctest`:

```text
animation ........................   Passed    1.52 sec
translation_coverage_ui ..........   Passed   32.87 sec
command_routing ..................   Passed   21.77 sec
reader_limits ....................   Passed    4.74 sec
format_fixtures ..................   Passed   17.28 sec
format_gaps ......................   Passed    1.22 sec
gif_clear_pixels .................   Passed    7.33 sec
animation_stream .................   Passed   51.70 sec
animation_visibility_ui ..........   Passed    8.41 sec
100% tests passed out of 9
```

After that run, only `animation_stream_tests.cpp` changed: one more test and one more row, a check that doesn't depend on timing any more, a smaller file in `largeAnimation`, and a fix for GCC. Three runs of the final program, with other builds on the PC. The tests for stuck reads and for standing still add waits, so it takes twice as long as before the review:

```text
Totals: 75 passed, 0 failed, 0 skipped, 0 blacklisted, 54041ms
Totals: 75 passed, 0 failed, 0 skipped, 0 blacklisted, 52187ms
Totals: 75 passed, 0 failed, 0 skipped, 0 blacklisted, 52186ms
```

`animation_visibility_ui` passed beside each of them.

One earlier run failed 14 of 75 tests and took 14 minutes, and the UI test after it timed out. That was a few minutes before the PC was restarted. From about half a minute in, everything was slow, also tests that play nothing: a GIF with one picture took 23 seconds. It looks like a PC without resources to spare, but nothing recorded the cause. It didn't come back in the six runs since.

One of those six failed `closedWithAMessageUnderWay`, because of a race in that new test. It is fixed, and the test then passed 200 times in a row.

### With the old controller

From before the review. The tests added since use what the old controller doesn't have.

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

Before the review:

| Broken | Test that fails | Result |
| --- | --- | --- |
| Reading on the calling thread | `playsEveryPicture(gif, room for 10)` | 215 reads on the interface thread |
| The counter runs ahead of the picture | `slowReaderIsWaitedFor`, `firstPictureComesFirst` | Counter and picture differ |
| No check of the code size in the count | `countsLikeTheReader` | 2331 of 2358 files counted like Qt |

With the code after the review:

| Broken | Test that fails | Result |
| --- | --- | --- |
| Every picture is kept | `playsEveryPicture(gif, room for 10)`, `largePictures` | 100 pictures kept |
| No limit in number | `manyTinyPictures` | More than 1024 are read ahead |
| Pictures ahead are searched from the start each time | `manyTinyPictures` | 677 looks per picture; fewer than 60 are allowed |
| The upkeep of a picture isn't counted | `neverTwoAtOnce`, `largePictures` | Other sizes |
| Always three pictures | `largePictures` | 3 kept, not 2 or 1 |
| Old pictures go only after the next is read | `largePictures` | One more at the peak |
| What is ready ahead isn't checked after a jump | `readsAheadAfterEachMove` | Nothing is read ahead |
| The same after the loop is switched | `readsAheadAfterEachMove(tiff)` | The first page isn't ready |
| Playback starts at once | `slowReaderIsWaitedFor`, `opensUnseen` | It starts with 110 ms of pictures |
| A replaced file is told by its size only | `fileCanBeReplaced(same size, another time)` | Playback goes on with the new file |
| The file stays open | `fileCanBeReplaced` | It can't be replaced |
| Read errors aren't noticed | `errorInTheMiddle` | The error looks like the end of the file |
| Reads ignore the stop flag | `readsEndEarly` | The read goes on |
| A picture that comes too late is taken | `stalledReadIsLeftBehind`, `endsDuringAStalledRead` | Its memory stays in use |
| Old pictures aren't freed first | `stalledReadIsLeftBehind` | 160 pictures at once, not 100 |
| Never a new thread | `stalledReadIsLeftBehind` | The next file never appears |
| No limit of threads | `stalledReadsHaveALimit` | A fifth is left behind |
| Each further file starts the wait again | `stalledReadWhileStepping` | No new thread while stepping |
| The end waits for the thread | `endsDuringAStalledRead` | It never ends; stopped after 200 seconds |
| Reading goes on unseen | `standsStillUnseen`, `opensUnseen` | More pictures are read |
| Playback goes on unseen | `standsStillUnseen`, `keepsTheRestOfTheTime` | Another picture is shown |
| Standing still counts as done | `opensUnseen` | `loaded` comes too early |
| The time unseen counts | `keepsTheRestOfTheTime` | The next picture comes after 0 ms, not 300 |
| No animation is kept as a whole | `readsAgainOnlyWhatDoesNotFit(fits exactly)` | 122 pictures read, not 100 |
| The size doesn't matter for that | `readsAgainOnlyWhatDoesNotFit(one too many)` | It isn't read again |
| A damaged picture ends the reading | `damagedPictureIsPassedOver` | It starts again from the first |
| Messages of a closed file count | `closedWithAMessageUnderWay` | `loaded` comes although no file is open |
| The binding looks only at the canvas, only at the window, or at the main window | `animation_visibility_ui` | Fails for each |

## Measurements

### After the review

Release, performance cores, dense files of 1920 x 1080, 302 shown at 60 per second. Three runs each, with other work on the PC.

| Pictures | First picture | Peak memory | Rate | Late |
| --- | --- | --- | --- | --- |
| 64 | 47 to 75 ms | 518 MB | 56 to 57 | 24 to 42 |
| 40 | 45 to 59 ms | 328 MB | 57 to 61 | 12 to 17 |
| 100, doesn't fit | 47 to 85 ms | 138 to 154 MB | 31 to 35 | 264 to 282 |

The next table shows a steady state. The measuring itself takes 2 to 4% of a core, and its timer alone gives gaps of about 20 ms.

| File | CPU, seen | CPU, unseen | Longest gap on the interface thread, seen | Memory |
| --- | --- | --- | --- | --- |
| 100 dense pictures | 99 to 103% | 3% | 24 ms | 74 to 82 MB, peak 146 MB |
| 64 dense pictures, after the first loop | 2 to 4% | 3% | 21 ms, once 117 ms | 510 MB, peak 519 MB |
| 100,000 of 1 x 1, at 100 per second | 2 to 5% | 3% | 24 ms, 115 ms in the first 8 seconds | 3 MB |
| 8 of 8000 x 8000 | 99 to 102% | 2% | 25 ms | 492 to 737 MB, peak 738 MB |

In that run a gap of 103 ms also came up while the 64 pictures stood still. The gaps above 100 ms didn't come back in four more runs with the tiny pictures and two with the 64: at most 25 and 34 ms. In the review, the gap for the tiny pictures grew to 83 ms and the CPU was at 100%.

### The most memory

- **Kept pictures:** 512 MB per window for an animation that fits as a whole, otherwise 256 MB. Large ones may take twice the 256 MB, so three of up to 170 MB or two of up to 256 MB are kept. Qt refuses larger ones. On a PC with less memory the limits are lower, down to one picture.
- **With the reader's own pictures:** 738 MB at the peak for 8000 x 8000, almost the largest that Qt reads. It was 1226 MB with three.
- **Not counted:** the WebP reader's copy of the file, and the picture's copy on the graphics card.

### Before the review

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

- **Limit of 256 MB,** 32 pictures of 1920 x 1080. It is less on a PC with less than 8 GB of memory or little of it free, but at least 64 MB. An animation keeps three pictures, or two or one if they are very large; pages may keep only the one shown.
- **An animation that fits into 512 MB as a whole stays in memory** (decision of the lead), 64 pictures of 1920 x 1080. That needs a PC with 16 GB; the limit is set at 15, because the system reports a little less than what is built in. It also needs 2 GB free when the animation is opened, on Windows. It is read no further ahead than others, so memory grows as it plays. Pages of documents don't get this.
- **Two pictures of 8000 x 8000, not one.** Then the next one is decoded while the shown one is still up. One would save 244 MB, and each picture would come later by the time it takes to decode it.
- **1024 pictures at most.** Fewer would decode common small animations of some hundred pictures again and again.
- **A minimised, hidden or suspended window and the grid count as unseen.** A window that others cover doesn't, because Qt doesn't tell. The kept pictures stay in memory meanwhile, so that it goes on at once.
- **An animation opened unseen is first read when it can be seen.** Until then the still photo is there.
- **A stuck read gets one second,** as in the other services, counted from the first closed file. Further files don't put it off.
- **Longer animations are decoded again on every loop.** A dense one of 1920 x 1080 plays only as fast as Qt decodes it, 34 to 39 pictures per second here, less while other programs keep the PC busy.
- **The number of pictures is empty until it is known,** then it appears once. A number that grows would flicker.
- **On Windows, a folder can't be renamed or moved while one of its files is being read.** The file itself can be renamed and deleted. An animation that doesn't fit into memory is read nearly all the time while it plays, so its folder can't be renamed for that long.
- **The file is closed whenever nothing is read.** An open file can be deleted or renamed, but other programs can't replace it. It is opened again by name and must have the same size and time. So a long animation pauses at its last kept picture if its file is renamed or deleted from outside.
- **A damaged picture in a WebP file is passed over.** The counter doesn't name it. A damaged picture in a GIF ends the animation there, because Qt's reader stops too.
- **Steps count from the picture that is waited for,** so repeated keys aren't lost. A step back in a long GIF beyond the kept pictures reads from the start and then keeps more of the earlier ones.
- **The first picture of a GIF is only decoded if there is a second,** so still ones cost no decoding here.
- **The header has the whole class,** because a new source file needs a line in the root `CMakeLists.txt`.

## Open questions for the lead

None.

## Not verified

- The changes of the second and third round on Windows.
- `animation_stream` on one core shared with other busy programs, and the end of the program during a stuck read.
- How close the estimate of a stuck reader's memory is to what it really takes.
- Linux: only the four programs above ran at the code tip. The lead's run of `4b329256` passed all 101 test programs, both new ones included. The size of the memory and the limit of a container are only read there; a test covers reading such a file. A limit set for a group inside the container or by a service isn't looked for. Every commit skips CI.
- The full suite, playback on a real screen, and minimising a real window. The test does that offscreen.
- A suspended app. Windows and Linux desktops hardly ever report that, and no test covers this part of the binding.
- A real network share. The tests hold the read in a hook.
- APNG stays a still picture, because Qt has no reader for its animation. A test holds that.
- The limit doesn't cover the WebP reader's copy of the file in memory, or the second copy for a file whose first picture leaves a part of the canvas free.
