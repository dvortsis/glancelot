# FORMAT-GAPS handoff

- **Branch:** `claude/format-gaps`
- **PR:** [dvortsis/glancelot#85](https://github.com/dvortsis/glancelot/pull/85)
- **Exact base:** `03906e63a3ed10be4b44ec7eb5c38afbd370fcf1`, `main` with PR 75, merged in after the first review
- **Code tip:** `d84ba33f75df5dae4d7004bdb12b78d24d061b93`; the commit after it changes this handoff and the capabilities page only
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022

## What changed

- **CMYK JPEG and TIFF open** (`src/app/image_formats.hpp`). Qt's readers give a CMYK picture, and the conversion to sRGB for the screen refused one without a CMYK profile. `readImage` now makes it an sRGB picture itself, once: by the embedded profile, or without one as ideal inks on white paper. JPEG files with the marker of Adobe's programs hold ink upside down, YCCK included, and Qt puts that right. Qt also turns files without the marker, so `readPage` turns those back.
- **Top-down BMP opens.** Qt gives the negative height as the picture's size, which the decoder refuses. The reader now gets the file through a small device that states the height as a positive number, and the picture is flipped afterwards. Files are not copied. A height that no positive number stands for, or one over the limits, is refused as before.
- **PNG orientation is followed.** Qt doesn't report the `eXIf` chunk of a PNG file. `detail::transformation` reads it, in front of the pixels or behind them, by the rules that Qt has for JPEG. The viewer, thumbnails, copy and Info go by it.
- **CMYK pages** of a TIFF with several pages open in the page view too (`src/app/animation_controller.cpp`).
- **TIFF with each colour in a plane of its own:** 8-bit files open, as before. With CMYK or 16-bit colour Qt's plugin never read them right, so they are refused, and the capabilities page lists them as a known gap.
- **Capabilities page:** four rows moved from the known gaps to the claims. Animated APNG and the small TIFF tiles on Windows stay.

## After the first review

The review is `docs/verification/FORMAT-GAPS-REVIEW.md` on `claude/review-format-gaps`.

- **Adobe's marker is found as libjpeg finds it** (finding 2). Bytes that belong to no segment are passed over, up to 16 MB of them.
- **A file that changes while it is read is named as such** (finding 3), in `src/worker/main.cpp`, as a commit of its own. Every failure after the size is announced compares the file's revision first, for RAW previews too. Without a known first revision, the message says what went wrong, as before. A thumbnail compares size and time before it reports a failed decode. PR 69 changes the same lines and lands first, so this commit will be made again on top of it.
- **16-bit colour TIFF that is named a palette without having one opens again** (finding 4), as libtiff takes it for red, green and blue. BigTIFF has tests now.
- **Each tile starts empty**. The build compiles a changed copy of one file of Qt's TIFF plugin (`cmake/TiffPlugin.cmake`). Configure stops if the line to change isn't there exactly once. The archive is checked first, as before, and stays as it is. The copy, the notices and the SBOM name the change and its date. Windows and Linux both build this plugin.
- **Every TIFF picture is read into an empty one,** and a BMP picture with a palette is made one in colour before it is scaled.
- **Capabilities page:** a TIFF file's profile is used if it has just the four inks (note 5).

**For the gate:** this changes what the image is built from, so Docker runs.

## Decisions taken

- **The change to the plugin is made by CMake,** not by a patch file, which would need a patch program on every build machine.
- **BMP pictures with a palette look slightly different when they are shrunk to between half and the whole size.** Qt has another way to scale such pictures there. In a test picture the largest difference was 33 of 255, at hard edges, and the mean 0.3. Smaller sizes are the same byte for byte.
- **Everything about formats is in `readImage` and `selectFormat`,** which the photo and the thumbnail already use.
- **The first `eXIf` chunk counts, and nothing else.** XMP and other text chunks are ignored, as Qt does for JPEG, so nothing is applied twice.
- **CMYK JPEG without the Adobe marker is plain ink.** Programs differ here, and the format itself has no rule. The other choice was to take every CMYK JPEG for one of Adobe's, as Qt does.
- **The profile's own conversion comes from Qt.** A profile that can't be read, or is for other colours, is ignored.
- **A device instead of a changed copy of the BMP file,** because a copy would need the file's size in memory again.
- **PNG chunks are found in blocks of 256 KB.** A read for each chunk made a thumbnail of a 6 MB file 8% slower. Now looking for the orientation takes 1.8 ms in that file and 18 ms in one of 70 MB, for the photo, its thumbnail and Info each. Info does it for the open photo only.
- **Info turns the size for orientation 7 too.** `metadata_parser.cpp` left that one out, and only JPEG files got it right by another way. This is one line more than the call that the lead granted.

## Files changed (grant check)

```
$ git diff --name-only 03906e63a3ed10be4b44ec7eb5c38afbd370fcf1..HEAD
CMakeLists.txt
THIRD_PARTY_NOTICES.md
cmake/FormatGapsTests.cmake
cmake/TiffPlugin.cmake
docs/SUPPORTED-CAPABILITIES.md
docs/handoff/FORMAT-GAPS-HANDOFF.md
scripts/generate-fixture.py
src/app/animation_controller.cpp
src/app/image_formats.hpp
src/app/metadata_parser.cpp
src/worker/main.cpp
tests/format-fixtures.json
tests/format_fixture_tests.cpp
tests/format_gaps_tests.cpp
tests/fs_watch_tests.cpp
tools/platform/qt_sbom.py
```

The lead granted the include line in `CMakeLists.txt`, the two calls in `src/app/animation_controller.cpp` and the one in `src/app/metadata_parser.cpp`. After the review it also granted `src/worker/main.cpp`, `cmake/TiffPlugin.cmake`, the sentence in `THIRD_PARTY_NOTICES.md` and the comment in `tools/platform/qt_sbom.py`, where a sentence at the top of the file became untrue too. `tests/fs_watch_tests.cpp` got the test for `src/worker/main.cpp`, next to those for the same thing. The rest is in the packet's grant.

## Fail-before evidence

One part changed at a time on Windows, in `format_gaps_tests`, `format_fixture_tests` and the two tests of failed decodes in `fs_watch_tests`.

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
| Bytes in front of Adobe's marker end the search | `adobeMarkerIsFound`: zero bytes, many bytes, another segment |
| FF bytes in front of it not skipped | `adobeMarkerIsFound`: FF bytes |
| `FF 00` taken for a marker | `adobeMarkerIsFound`: FF 00 |
| A length read for marker 01 | `adobeMarkerIsFound`: a segment without a length |
| The palette's name kept for 16-bit colour | `tiffRowsHoldEveryColour`; `sixteenBitColourIsRead`: 4 rows |
| BigTIFF directories read as those of plain TIFF | `sixteenBitColourIsRead`: the 4 BigTIFF rows |
| The revision isn't compared when a decode fails | `fs_watch`: `decodeRejectsSameTupleEditAfterAdmissionProbe`; `failedDecodeNamesTheNewRevision`: both changed files |
| Every failure is called a change | `failedDecodeNamesTheNewRevision`: both unchanged files; `format_fixtures`: 3 files that don't open |
| RAW previews left out | `failedDecodeNamesTheNewRevision`: the changed RAW file |
| Pages read plainly | `inkOnALatePage`; `format_fixtures`: `tiff-cmyk-pages.tif` |

## Test output

```
format_gaps_tests      Totals: 100 passed, 0 failed
format_fixture_tests   Totals: 192 passed, 0 failed   (expected failures among them)

1/9 Test #23: fs_watch .........................***Failed  105.97 sec
2/9 Test #34: animation ........................   Passed    0.95 sec
3/9 Test #39: format ...........................   Passed   11.15 sec
4/9 Test #68: reader_limits ....................   Passed    3.63 sec
5/9 Test #78: format_fixtures ..................   Passed   13.66 sec
6/9 Test #79: format_gaps ......................   Passed    1.65 sec
7/9 Test #80: tiff_plugin ......................   Passed    0.18 sec
8/9 Test #81: qt_sources .......................   Passed    0.42 sec
9/9 Test #82: packaging_checks .................   Passed    2.61 sec

fs_watch again, under the gate lock: 100% tests passed out of 1, 99.15 sec

$ python scripts/ci/check_capabilities.py
docs/SUPPORTED-CAPABILITIES.md matches tests/format-fixtures.json: 43 variants.
```

`fs_watch` is one of the budget tests. It failed once, while other builds ran: `continuousNativeChangesCannotStarvePublication` took longer than 1.2 s. It passed in the run before that and under the gate lock.

## Ordinary files

The decoder of `main` with PR 75 and this one, over 2,972 generated files, 40 changed ones for each fixture among them. As they are, 218 differ, all of them CMYK, top-down BMP, turned PNG, or TIFF with planes. Shrunk to 48 pixels, 357 do: the same kinds, and BMP files with a palette (see "Decisions taken"). Every other answer is the same byte for byte, and no process ended early.

Thumbnail of a picture of 3000 by 2000 pixels, median of 13 alternating runs under the gate lock, in ms. The answers were the same.

| File | Before | Now |
| --- | --- | --- |
| PNG | 95.9 | 96.6 |
| PNG, 16 bits | 121.9 | 124.5 |
| JPEG | 19.9 | 19.8 |
| BMP | 39.0 | 39.3 |
| TIFF | 29.7 | 32.5 |
| TIFF, 16 bits | 47.6 | 43.0 |
| TIFF, tiles | 34.2 | 32.2 |
| TIFF, tiles, 16 bits | 50.1 | 42.6 |
| TIFF, grey | 23.5 | 23.6 |
| TIFF, black and white, 8000 by 8000 | 110.3 | 108.5 |

An 8-bit colour TIFF takes about 2.5 ms longer, because its picture is emptied first.

A CMYK picture takes a second picture of the same size while it is converted, and a PNG one while it is turned by 90 degrees. JPEG files that are turned already do that.

## Unverified

- Real files from print programs.
- A thumbnail of a file that changes while it is read, and a photo without a known first revision: no test can bring these about at the right moment.
- Docker. Hosted Linux runs the same tests.

## Open questions for the lead

None. **Before merging,** once PR 69 has landed: its call of `QImageReader::transformation` in `src/worker/main.cpp` has to become `detail::transformation`, with a test of a turned PNG through both steps. Without it, such a file gets the wrong size there. The lead granted that line to this packet.
