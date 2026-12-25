# GIF-CLEAR-PIXELS handoff

- **Branch:** `claude/gif-clear-pixels`
- **PR:** [dvortsis/glancelot#113](https://github.com/dvortsis/glancelot/pull/113)
- **Exact base:** `02621306a11850dfe9286268271518c60d902874` (integration batch 14); then `main` `c24483a630931fa382208c3512e7c1d1549b88a4` merged in, without conflicts
- **Code tip:** `56fa8ad313422751e8be280fdece4d0ebf304c21`. The commits after it are the merge of `main` and this handoff
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022

## What changed

- Fully transparent pixels of a GIF get one defined colour value, 0.
- The area that a small first frame leaves free on an opaque canvas has one defined colour: the background colour of the file, as for files whose first frame has no colour table of its own. Later frames build on it.

A small first frame with its own colour table is enough for both. Partly transparent pixels, opaque GIF files whose first frame covers the canvas, and other formats stay as they are.

Both are in the new `src/app/gif_clear_pixels.hpp`:

- `withPlainClearPixels` goes over a picture after it is read. It looks first and writes only if something has to change.
- `FilledCanvasGif` gives the reader the same file with one more frame in front that has no pixels, only for an opaque canvas with a small first frame that has its own table, in a file with a table for all frames. The reader then fills the canvas itself. `readPage` passes over that frame and `pictureCount` doesn't count it. The search for it reads the header blocks only, checks every length, and stops after 65,536 blocks. A damaged header counts as "not this case".

## The lead has to add

After the line for `ShortcutsHelpUiTests.cmake` in the root `CMakeLists.txt`:

```cmake
  include(cmake/GifClearPixelsTests.cmake) # GIF-CLEAR-PIXELS
```

Without it the new tests aren't built. The results below were made with that line in the working copy.

## Everything that reads a GIF

| Reader | What it gets |
| --- | --- |
| Decoder, photo in full and scaled to the window (`decodePhoto`) | Both |
| Decoder, thumbnails (`makeThumbnail`) | Both |
| Animation, all frames read ahead (`AnimationController::load`) | Both |
| Animation, a single frame read later (`AnimationController::jumpToFrame`) | Never reads a GIF: Qt's reader can't jump to a frame. `longAnimation` checks that |
| Information panel (`metadata_parser.cpp`) | Reads the size and format, no pixels |
| Preview in a RAW file | Always JPEG |

Clipboard, export and caches use the pictures from these.

A scaled read gives a premultiplied format, in which a fully transparent pixel is 0 already. `withPlainClearPixels` returns such a picture at once. The rows "clear, large canvas" compare the scaled results with pictures drawn without the reader; the thumbnail row passes without the change too, which shows it.

## Files

| File | Grant |
| --- | --- |
| `src/worker/main.cpp` (an include and two lines) | Packet |
| `src/app/animation_controller.cpp` | Packet |
| `src/app/gif_clear_pixels.hpp` (new) | Packet |
| `src/app/image_formats.hpp` | Granted later by the lead, for the free area |
| `tests/gif_clear_pixels_tests.cpp`, `cmake/GifClearPixelsTests.cmake` (new) | Packet |
| `docs/handoff/GIF-CLEAR-PIXELS-HANDOFF.md` | Packet |

## Tests

On the code, Windows, offscreen:

```text
gif_clear_pixels   Totals: 91 passed, 0 failed, 0 skipped, 0 blacklisted, 26912ms
animation ........ Passed    1.00 sec
reader_limits .... Passed    5.94 sec
format_gaps ...... Passed    1.68 sec
format ........... Passed   28.05 sec
```

`format` ran before the last small change to `FilledCanvasGif::readData`, and wasn't run again. After the final run only the time limit of the new test was raised, from 120 to 240 seconds.

### Without the change

With `withPlainClearPixels` switched off: 68 passed, 23 failed. All "clear" rows of `photo` and `playedFrames`, all but the scaled one of `thumbnail`, `longAnimation` and the two tests of the function itself.

```text
FAIL!  : thumbnail(clear, table of the file)          "pixel 0, 0 is 101e2c00, not 00000000"
FAIL!  : thumbnail(clear, index outside the table)    "pixel 0, 0 is ffffff00, not 00000000"
```

With `FilledCanvasGif` switched off: 61 passed, 30 failed. All rows "free" that need it in `thumbnail`, `photo`, `playedFrames` and `onlyThatFileGetsAFrame`, then `longAnimation` and `cutOffGif`.

```text
FAIL!  : thumbnail(free, small table of its own)      "pixel 0, 0 is ffffffff, not 62fc96ff"
FAIL!  : thumbnail(free, large canvas)                "pixel 0, 0 is 000000ff, not 62fc96ff"
```

The rows "opaque", "free, table of the file" and "free, no table of the file", and `damagedHeader`, pass with and without the change. They guard what must stay the same.

### BMP files that are cut off

32 bits with an alpha mask, header versions 4 and 5, both row orders, cut at eight places: every row that is missing is empty, or a file without any pixels is refused. No change was needed. With the empty picture in `emptyPicture` filled with another value, all 8 rows fail.

### Failure cases

GIF cut off at every length, and each header byte replaced by eight other values: there is a picture exactly when the reader alone gives one, and of the same size. The missing part of a cut file has the background colour.

## Cost

1920 x 1080, Release, a quiet moment wasn't guaranteed. Reading and keeping every frame, median of 15 runs on the performance cores:

| File | Before | After | Difference per frame |
| --- | --- | --- | --- |
| Dots of transparency everywhere | 29.50 ms | 29.90 ms | 0.4 ms |
| Small frames, cleared in between | 9.23 ms | 10.20 ms | 1.0 ms |

The function alone takes 2.3 to 2.9 ms where it writes (single frames up to 5.3 ms), because it makes a copy of 8 MB. That copy takes the place of one that the reader otherwise makes for its next frame, hence the smaller difference. A picture that needs no change takes 0.26 ms. An opaque GIF takes less than 0.001 ms per frame, and finding out which kind a file is about 0.04 ms, once. Other formats pay for a comparison of the format only.

Frames are read ahead on a worker thread and playback only shows the finished ones, so an animation doesn't stutter because of this. The free area costs nothing per frame.

## Decisions taken

- **Free area:** a frame in front, so that the reader fills the canvas. The alternative, going over every frame afterwards, costs time for each and can't tell the missing pixels of a cut file from drawn ones.
- **Background index outside the table:** white, as the reader does it for other files.
- **File without a table for all frames:** stays black, as today.
- **Where the clear pixels are handled:** at the three calls in the granted files. One line in `readPage` would do the same, now that `image_formats.hpp` is granted; that was for the free area.
- **Copy, then write:** a single pass into a new picture was slower (35.7 and 14.1 ms per frame).

## Open questions for the lead

- Not part of this packet: an animated GIF with more than 64 frames shows only the first 64 pictures. The later ones are to be read when they are needed, which needs a jump that Qt's GIF reader doesn't have. Found by reading the code and by the check in `longAnimation`; not tried with such a file.

## Not verified

Linux, and the full suite.
