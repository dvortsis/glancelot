# READER-LIMITS handoff

- **Branch:** `claude/reader-limits`
- **PR:** [dvortsis/glancelot#75](https://github.com/dvortsis/glancelot/pull/75)
- **Exact base:** `bb02e8efaf60ecbf6310455ceaf7e2e411f7b8b9`, `main`
- **Code tip:** `d6cc102d00526a9ac6d87f36c650682f7b58f977`; the commit after it changes this handoff only
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022

## What changed

- **RAW previews** (`src/app/raw_preview.cpp`): the search reads each directory once, up to 256 directories and 16,384 entries. The scan for JPEG pictures has a limit for the whole file on reading headers and on bytes searched in vain. The search keeps the largest preview it has seen, not a list.
- **Animated WebP** (`src/app/image_formats.hpp`, `src/app/animation_controller.cpp`): the canvas is transparent where no frame covers it, as it already was for files with alpha. For the other files whose first frame doesn't cover the canvas, the reader works on a copy in memory that is marked as having alpha. The file on disk isn't touched.

## Decisions taken

- **The first frame decides, as the reader placed it** (`QImageReader::currentImageRect`). The alternative was to set the flag in every animated file, but then every ordinary animation would be blended with alpha, which costs time. Finding the frame in the bytes ourselves would have been a second parser.
- **Transparent, not the file's background colour.** Files with alpha already get a transparent canvas.
- **If a file has alpha in its frames but doesn't say so, and leaves the canvas open,** its alpha now counts. Before, the frames were drawn opaque.
- **The limit of 10 levels of directories is gone.** The number of directories limits the work now, so a preview deep in a chain is found.
- **Limits equal to the metadata parser's,** 256 directories and 16,384 entries. The metadata parser already reads each directory once, and its loops have limits, so nothing changes there.
- **Cancelling needs no check in the search.** It runs only in the decoder process, which is ended on cancel (`retireIoProcess`).
- **Other formats need no change.** GIF, APNG, TIFF, ICO, BMP, PNG, JPEG and still WebP were checked with 402 generated files.
- **A RAW file that is still being copied keeps its small preview.** If the large picture has no end yet, the scan goes on inside it, as before.

## Files changed (grant check)

```
$ git diff --name-only origin/main...HEAD
CMakeLists.txt
cmake/ReaderLimitsTests.cmake
docs/handoff/READER-LIMITS-HANDOFF.md
src/app/animation_controller.cpp
src/app/image_formats.hpp
src/app/raw_preview.cpp
tests/reader_limits_tests.cpp
```

All are in the packet's grant, besides this handoff. `src/worker/main.cpp` and `decode_client` are unchanged.

## Fail-before evidence

One part changed at a time, `reader_limits_tests` on Windows. All other rows passed in each run.

| Change | Tests that fail |
| --- | --- |
| `raw_preview.cpp` as at the base | `previewSearchEnds`: directories, scan, scan without ends, scan with long headers; `directoriesAreLimited`: up to the limit |
| `raw_preview.cpp` as in the first version of this branch | `previewSearchEnds`: scan of a file cut off |
| Each directory may be read again | `previewSearchEnds`: directory without entries |
| No limit on directories | `directoriesAreLimited`: over the limit |
| Limit of 255 directories | `directoriesAreLimited`: up to the limit |
| No limit on reading headers | `previewSearchEnds`: scan with long headers |
| No limit on missed bytes | `previewSearchEnds`: scan without ends |
| The canvas is never filled | `thumbnailCanvasIsFilled`, `pictureCanvasIsFilled`, both rows of `playedCanvasIsFilled` |
| Not filled in the animation bar | both rows of `playedCanvasIsFilled` |
| An unreadable first frame isn't looked at | `playedCanvasIsFilled`: unreadable first frame |
| A covered canvas is read again | `coveredCanvasIsReadOnce`: covered |
| The file's alpha flag isn't looked at | `coveredCanvasIsReadOnce`: open, with alpha |

## Test output

```
reader_limits_tests   Totals: 17 passed, 0 failed, 0 skipped, 0 blacklisted, 1383ms
```

`format` and `animation` passed with the same readers.

## Ordinary files

- 1,222 files (the 82 of FMT-FIXTURES in PR 74, 840 changed copies of its RAW files, and 300 with one picture inside another, half of them cut off) gave the same thumbnail or the same kind of error with the decoder before and after.
- No measurable slowdown. Thumbnails of a 480 by 320 WebP file, best of 14 runs of 200, in ms per picture: animated 3.74 before and 3.59 after, still 3.55 and 3.40. The machine was busy, and the "before" decoder was a build of another branch that has the same readers.

## Unverified

- Real camera files.
- The Docker gate. Hosted Linux runs the same tests.

## Open questions for the lead

None.
