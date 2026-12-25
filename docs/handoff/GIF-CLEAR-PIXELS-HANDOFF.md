# GIF-CLEAR-PIXELS handoff

- **Branch:** `claude/gif-clear-pixels`
- **PR:** [dvortsis/glancelot#113](https://github.com/dvortsis/glancelot/pull/113)
- **Exact base:** `02621306a11850dfe9286268271518c60d902874` (integration batch 14); then `main` `c24483a630931fa382208c3512e7c1d1549b88a4` merged in, without conflicts
- **Code tip:** `f3b9fdcc28439e6af4f3d9219a1c71070dc91e51`, with the changes after both review rounds. The commit after it is this handoff
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022

## What changed

- Fully transparent pixels of a GIF get one defined colour value, 0.
- The area that a small first frame leaves free on an opaque canvas has one defined colour: the background colour of the file, as for files whose first frame has no colour table of its own. Later frames build on it.

A small first frame with its own colour table is enough for both. Partly transparent pixels, opaque GIF files whose first frame covers the canvas, and other formats stay as they are.

Both are in the new `src/app/gif_clear_pixels.hpp`:

- `withPlainClearPixels` goes over a picture after it is read. It looks first and writes only if something has to change.
- `FilledCanvasGif` gives the reader the same file with one more frame in front that has no pixels, only for an opaque canvas with a small first frame that has its own table, in a file with a table for all frames. The reader then fills the canvas itself. `readPage` passes over that frame and `pictureCount` doesn't count it. The search for the first frame skips every extension the same way, reads in pieces of 64 KB, and ends with the file at the latest. The last control extension says whether the canvas is opaque, whatever its length, as it does for the reader. A header that is cut off counts as "not this case". A control or application extension whose first block is empty can be read in more than one way: such a file is refused as damaged (see "Files that are refused now").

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
gif_clear_pixels   Totals: 113 passed, 0 failed, 0 skipped, 0 blacklisted, 7848ms (again: 8183ms)
animation ........ Passed    0.91 sec
reader_limits .... Passed    4.87 sec
format_gaps ...... Passed    1.72 sec
format ........... Passed   23.25 sec
```

All ran on the code tip.

### Without the change

With `withPlainClearPixels` switched off: 68 passed, 23 failed. All "clear" rows of `photo` and `playedFrames`, all but the scaled one of `thumbnail`, `longAnimation` and the two tests of the function itself: clear pixels have a different colour value.

With `FilledCanvasGif` switched off: 61 passed, 30 failed. All rows "free" that need it in `thumbnail`, `photo`, `playedFrames` and `onlyThatFileGetsAFrame`, then `longAnimation` and `cutOffGif`: the free area has a different colour.

Both runs were made before the changes after the review, on 91 tests. For those changes, see below.

The rows "opaque", "free, table of the file" and "free, no table of the file" pass with and without the change. They guard what must stay the same.

### BMP files that are cut off

32 bits with an alpha mask, header versions 4 and 5, both row orders, cut at eight places: every row that is missing is empty, or a file without any pixels is refused. No change was needed. With the empty picture in `emptyPicture` filled with another value, all 8 rows fail.

### Failure cases

GIF cut off at every length, each header byte replaced by ten other values, and 2,000 files with extensions built by chance: there is a picture exactly when the reader alone gives one, and of the same size, or the file is refused for an empty extension. The missing part of a cut file has the background colour, and so has the free area of every opaque picture.

### After the first review (docs/verification/GIF-CLEAR-PIXELS-REVIEW.md)

| Finding | Change |
| --- | --- |
| 1, blocking | One rule for all extensions, no limit for the number of blocks. New test `extensionsInFront` with every case of the review; `damagedHeader` now compares the free area too, and has the files built by chance |
| 2 | The search reads in pieces and asks for the size of the file once |
| 3 | Fewer colour seeds, and waiting for the signal: about 8 seconds in place of 27 |
| 4 | Row "free, as large as the canvas" |

With the search as it was before the review: 98 passed, 7 failed: six rows of `extensionsInFront` (transparent, then opaque; 5 bytes; 3 bytes; a second block; very many blocks; very many extensions) and `damagedHeader`. Without a look at the place of the first frame, the new row fails in `thumbnail`, `photo`, `playedFrames` and `onlyThatFileGetsAFrame`.

```text
search, median of 9        before the review    now
ordinary file                       0.16 ms     0.02 ms
60,000 blocks of 1 byte              329 ms     0.5 ms
65,000 blocks of 255 bytes           409 ms     8.3 ms (16.6 MB)
300,000 empty extensions             956 ms     5.3 ms
300,000 control extensions           763 ms    10.5 ms
```

The numbers from before are the reviewer's.

### After the second review (docs/verification/GIF-CLEAR-PIXELS-REVIEW-R2.md)

| Finding | Change |
| --- | --- |
| 1, blocking | A file with an empty first block in a control or application extension in front of the first frame is refused. Five rows in `extensionsInFront`, and `damagedHeader` now builds empty blocks too: every file is refused for that reason, or its free area is right |
| 2 | New test `fileThatShrinks` |

Without the refusal: 107 passed, 6 failed (the five rows and `damagedHeader`). With a short piece taken as whole: 112 passed, 1 failed (`fileThatShrinks`).

A comparison with the plain reader, run once outside of the test program, on five runs of 12,000 files with extensions built by chance and many empty blocks. The last column is about the number, size and format of the pictures, delays and loops.

```text
run    refused   read with the frame in front   wrong free area   other differences
1         5319                           4205                 0                   0
2         5354                           4171                 0                   0
3         6910                           2860                 0                   0
4         5261                           4229                 0                   0
5         5390                           4060                 0                   0
```

3,060 of these files have an empty first block in another kind of extension and are read. There the reader and the search agree, so that they stay as they are.

### Files that are refused now

GIF files with a table for all frames and, in front of the first frame, a control or application extension whose first block is empty. The format gives that block a fixed length of 4 or 11 bytes, so no correct program writes such a file, and none is known. No collection of real files was searched for one.

For most of them the reader gives no picture anyway. Of the 60,000 files above, 28,234 are refused, and the reader alone gives a picture for 3,502 of those: 2,375 opaque ones, and 1,127 transparent ones that could be shown before. Those are files where the bytes behind the empty block happen to fit.

Without a table for all frames the free area has a fixed colour in any case, so that these files are still read (`emptyExtensionWithoutTable`).

## Cost

1920 x 1080, Release, a quiet moment wasn't guaranteed. Reading and keeping every frame, median of 15 runs on the performance cores:

| File | Before | After | Difference per frame |
| --- | --- | --- | --- |
| Dots of transparency everywhere | 29.50 ms | 29.90 ms | 0.4 ms |
| Small frames, cleared in between | 9.23 ms | 10.20 ms | 1.0 ms |

The function alone takes 2.3 to 2.9 ms where it writes (single frames up to 5.3 ms), because it makes a copy of 8 MB. That copy takes the place of one that the reader otherwise makes for its next frame, hence the smaller difference. A picture that needs no change takes 0.26 ms. An opaque GIF takes less than 0.001 ms per frame, and finding out which kind a file is about 0.02 ms, once. Other formats pay for a comparison of the format only.

Frames are read ahead on a worker thread and playback only shows the finished ones, so an animation doesn't stutter because of this. The free area costs nothing per frame.

## Decisions taken

- **Free area:** a frame in front, so that the reader fills the canvas. The alternative, going over every frame afterwards, costs time for each and can't tell the missing pixels of a cut file from drawn ones.
- **Background index outside the table:** white, as the reader does it for other files.
- **File without a table for all frames:** stays black, as today.
- **Where the clear pixels are handled:** at the three calls in the granted files. One line in `readPage` would do the same, now that `image_formats.hpp` is granted; that was for the free area.
- **No limit for the blocks in front of the first frame:** the reader has none either, and each step goes on in the file.
- **Copy, then write:** a single pass into a new picture was slower (35.7 and 14.1 ms per frame).

## Open questions for the lead

- Not part of this packet: an animated GIF with more than 64 frames shows only the first 64 pictures. The later ones are to be read when they are needed, which needs a jump that Qt's GIF reader doesn't have. Found by reading the code and by the check in `longAnimation`; not tried with such a file.

## Not verified

Linux, and the full suite.
