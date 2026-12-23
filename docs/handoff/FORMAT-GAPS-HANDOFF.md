# FORMAT-GAPS handoff

- **Branch:** `claude/format-gaps`
- **PR:** [dvortsis/glancelot#85](https://github.com/dvortsis/glancelot/pull/85)
- **Exact base:** `15792eb6d69b5497d8849cb5ef204b9c2dead8f3`, the head of `claude/reader-limits` (PR 75), on which this PR is stacked
- **Code tip:** `1d376b29ebf1283c2fac173af89bfaa0e4e68277`; the commit after it changes this handoff only
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022

## What changed

- **CMYK JPEG and TIFF open** (`src/app/image_formats.hpp`). Qt's readers give a CMYK picture, and the conversion to sRGB for the screen refused one without a CMYK profile. `readImage` now makes it an sRGB picture itself, once: by the embedded profile, or without one as ideal inks on white paper. JPEG files with the marker of Adobe's programs hold ink upside down, YCCK included, and Qt puts that right. Qt also turns files without the marker, so `readPage` turns those back.
- **Top-down BMP opens.** Qt gives the negative height as the picture's size, which the decoder refuses. The reader now gets the file through a small device that states the height as a positive number, and the picture is flipped afterwards. Files are not copied. A height that no positive number stands for, or one over the limits, is refused as before.
- **PNG orientation is followed.** Qt doesn't report the `eXIf` chunk of a PNG file. `detail::transformation` reads it, in front of the pixels or behind them, by the rules that Qt has for JPEG. The viewer, thumbnails, copy and Info go by it.
- **CMYK pages** of a TIFF with several pages open in the page view too (`src/app/animation_controller.cpp`).
- **TIFF with each colour in a plane of its own:** 8-bit files open, as before. With CMYK or 16-bit colour Qt's plugin never read them right, so they are refused, and the capabilities page lists them as a known gap.
- **Capabilities page:** four rows moved from the known gaps to the claims. Animated APNG and the small TIFF tiles on Windows stay.

## Decisions taken

- **Everything is in `readImage` and `selectFormat`,** which the photo and the thumbnail already use, so `src/worker/main.cpp` needs no change on this base.
- **The first `eXIf` chunk counts, and nothing else.** XMP and other text chunks are ignored, as Qt does for JPEG, so nothing is applied twice.
- **CMYK JPEG without the Adobe marker is plain ink.** Programs differ here, and the format itself has no rule. The other choice was to take every CMYK JPEG for one of Adobe's, as Qt does.
- **The profile's own conversion comes from Qt.** A profile that can't be read, or is for other colours, is ignored.
- **A device instead of a changed copy of the BMP file,** because a copy would need the file's size in memory again.
- **PNG chunks are found in blocks of 256 KB.** A read for each chunk made a thumbnail of a 6 MB file 8% slower. Now looking for the orientation takes 1.8 ms in that file and 18 ms in one of 70 MB, for the photo, its thumbnail and Info each. Info does it for the open photo only.
- **Info turns the size for orientation 7 too.** `metadata_parser.cpp` left that one out, and only JPEG files got it right by another way. This is one line more than the call that the lead granted.

## Files changed (grant check)

```
$ git diff --name-only 15792eb6d69b5497d8849cb5ef204b9c2dead8f3..HEAD
CMakeLists.txt
cmake/FormatGapsTests.cmake
docs/SUPPORTED-CAPABILITIES.md
docs/handoff/FORMAT-GAPS-HANDOFF.md
scripts/generate-fixture.py
src/app/animation_controller.cpp
src/app/image_formats.hpp
src/app/metadata_parser.cpp
tests/format-fixtures.json
tests/format_fixture_tests.cpp
tests/format_gaps_tests.cpp
```

The lead granted the include line in `CMakeLists.txt`, the two calls in `src/app/animation_controller.cpp` and the one in `src/app/metadata_parser.cpp`. The rest is in the packet's grant.

## Fail-before evidence

One part changed at a time on Windows, in `format_gaps_tests` and `format_fixture_tests`.

| Change | Tests that fail |
| --- | --- |
| The PNG isn't turned | `pngIsTurnedAsTheStandardSays`, `pngIsTurnedOnce`, `longPngIsTurned`, `everyKindOfPngIsTurned`, `turnedPngIsScaledFirst` and others; `format_fixtures`: both turned PNG files |
| `eXIf` looked for in front of the pixels only | `pngIsTurnedAsTheStandardSays`: the rows behind the pixels; `format_fixtures`: `png-turned-at-end.png` |
| Chunks behind the first block not looked at | `longPngIsTurned` |
| The last `eXIf` chunk counts | `pngIsTurnedOnce` |
| JPEG's prefix not skipped | `pngIsReadAsJpegIs`: 10 rows |
| Only the first directory read | `pngIsReadAsJpegIs`: in the second directory |
| Type and count not looked at | `pngIsReadAsJpegIs`: another type, two values |
| Turned although the reader is told not to | `pngIsTurnedAsTheStandardSays` |
| Info asks Qt | `infoSaysHowThePngIsTurned` |
| Info leaves out orientation 7 | `infoSaysHowThePngIsTurned` |
| BMP height as stored | `topRowFirst`, `topRowFirstCutOff`, `heightsOutOfRange`, `damagedFilesAreAnswered`; `format_fixtures`: `bmp-top-down.bmp` |
| BMP not flipped | `topRowFirst`, `topRowFirstCutOff`; `format_fixtures`: `bmp-top-down.bmp` |
| CMYK not converted | `inkIsScaled`, `inkIsTurned`, `damagedFilesAreAnswered`; `format_fixtures`: 4 CMYK files |
| CMYK profile ignored | `format_fixtures`: `jpeg-cmyk-icc.jpg`, `tiff-cmyk-icc.tif` |
| Plain ink taken for Adobe's | `format_fixtures`: `jpeg-cmyk-plain.jpg` |
| Adobe's ink taken for plain | `inkIsScaled`, `inkIsTurned`; `format_fixtures`: 3 CMYK files |
| Pages read plainly | `inkOnALatePage`; `format_fixtures`: `tiff-cmyk-pages.tif` |

## Test output

```
format_gaps_tests      Totals: 81 passed, 0 failed, 0 skipped, 0 blacklisted, 619ms
format_fixture_tests   Totals: 192 passed, 0 failed, 0 skipped, 0 blacklisted, 12809ms   (expected failures among them)

$ python scripts/ci/check_capabilities.py
docs/SUPPORTED-CAPABILITIES.md matches tests/format-fixtures.json: 43 variants.
```

`format`, `animation` and `reader_limits` passed too.

## Ordinary files

The decoder of the base and this one, over 2,931 generated files, 40 changed ones for each fixture among them: 192 differ, all of them CMYK, top-down BMP, turned PNG, or TIFF with planes. Every other answer is the same byte for byte, and no process ended early.

Thumbnail of a picture of 3000 by 2000 pixels, median of 13 alternating runs, in ms:

| File | Base | Now |
| --- | --- | --- |
| PNG, 6 MB | 119.0 | 124.0 |
| PNG, 16 bits, 6 MB | 121.5 | 122.1 |
| JPEG | 21.2 | 21.2 |
| BMP | 43.4 | 42.3 |
| TIFF | 28.8 | 28.2 |
| TIFF, 16 bits | 45.7 | 42.3 |

A CMYK picture takes a second picture of the same size while it is converted, and a PNG one while it is turned by 90 degrees. JPEG files that are turned already do that.

## Unverified

- Real files from print programs.
- Docker. Hosted Linux runs the same tests.

## Open questions for the lead

None. **Before merging,** once PR 69 has landed: its call of `QImageReader::transformation` in `src/worker/main.cpp` has to become `detail::transformation`, with a test of a turned PNG through both steps. Without it, such a file gets the wrong size there. The lead granted that line to this packet.
