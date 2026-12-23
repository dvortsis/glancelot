# READER-LIMITS handoff

- **Branch:** `claude/reader-limits`
- **PR:** [dvortsis/glancelot#75](https://github.com/dvortsis/glancelot/pull/75)
- **Exact base:** `bb02e8efaf60ecbf6310455ceaf7e2e411f7b8b9`, `main`
- **Code tip:** `f773f81c473b8f0ad68dc5a77e7146b2a5bfdd15`; the commit after it adds this handoff
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022

## What changed

- **RAW previews** (`src/app/raw_preview.cpp`): the search reads each directory once, up to 256 directories and 16,384 entries. The scan for JPEG pictures searches no byte twice for an end marker, and reading the previews' headers has a limit for the whole file. The search keeps the largest preview it has seen, not a list.
- **Animated WebP** (`src/app/image_formats.hpp`, `src/app/animation_controller.cpp`): the reader fills its canvas only for files that say they have alpha. If a file doesn't, and its first frame doesn't cover the canvas or can't be read, the file is read again from a copy in memory that says so. The rest of the canvas is then transparent. The file on disk isn't touched.

## Decisions taken

- **The first frame decides, as the reader placed it** (`QImageReader::currentImageRect`). The alternative was to set the flag in every animated file, but then every ordinary animation would be blended with alpha, which costs time. Finding the frame in the bytes ourselves would have been a second parser.
- **Transparent, not the file's background colour.** Files with alpha already get a transparent canvas.
- **If a file has alpha in its frames but doesn't say so, and leaves the canvas open,** its alpha now counts. Before, the frames were drawn opaque.
- **The limit of 10 levels of directories is gone.** The number of directories limits the work now, so a preview deep in a chain is found.
- **Limits equal to the metadata parser's,** 256 directories and 16,384 entries. The metadata parser already reads each directory once, and its loops have limits, so nothing changes there.
- **Cancelling needs no check in the search.** It runs only in the decoder process, which is ended on cancel (`retireIoProcess`).
- **Other formats need no change.** GIF, APNG, TIFF, ICO, BMP, PNG, JPEG and still WebP files, whole and shortened (402 files, 158 of them shown), gave the same thumbnail each time, whatever was decoded before them.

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
| `raw_preview.cpp` as at the base | `previewSearchEnds`: directories, scan, scan with long headers; `directoriesAreLimited`: up to the limit |
| Each directory may be read again | `previewSearchEnds`: directory without entries |
| No limit on directories | `directoriesAreLimited`: over the limit |
| Limit of 255 directories | `directoriesAreLimited`: up to the limit |
| No limit on reading headers | `previewSearchEnds`: scan with long headers |
| The canvas is never filled | `thumbnailCanvasIsFilled`, `pictureCanvasIsFilled`, both rows of `playedCanvasIsFilled` |
| Not filled in the animation bar | both rows of `playedCanvasIsFilled` |
| An unreadable first frame isn't looked at | `playedCanvasIsFilled`: unreadable first frame |
| A covered canvas is read again | `coveredCanvasIsReadOnce`: covered |
| The file's alpha flag isn't looked at | `coveredCanvasIsReadOnce`: open, with alpha |

## Test output

```
reader_limits_tests   Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 815ms
```

`format` and `animation` passed with the same readers.

## Ordinary files

- 922 files (the 82 of FMT-FIXTURES in PR 74, and 840 changed copies of its RAW files) gave the same thumbnail or the same kind of error with the decoder before and after.
- No measurable slowdown. Thumbnails of a 480 by 320 WebP file, best of 14 runs of 200, in ms per picture: animated 3.74 before and 3.59 after, still 3.55 and 3.40. The machine was busy, and the "before" decoder was a build of another branch that has the same readers.

## Unverified

- Real camera files.
- The Docker gate. Hosted Linux runs the same tests.

## Open questions for the lead

None.
