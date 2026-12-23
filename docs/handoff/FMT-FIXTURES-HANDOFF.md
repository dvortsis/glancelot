# FMT-FIXTURES handoff

- **Branch:** `claude/fmt-fixtures`
- **PR:** [dvortsis/glancelot#74](https://github.com/dvortsis/glancelot/pull/74)
- **Exact base:** `bb02e8efaf60ecbf6310455ceaf7e2e411f7b8b9`, `main`
- **Code tip:** `ac6d4ad43eb4b8586ce51d312b7411b18f60104d`; the commit after it changes this handoff only
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022

## Known gaps: claimed or expected, but not working

The page no longer claims these. Each has a fixture whose test is an expected failure, so a fix shows up as an unexpected pass. No reader was changed.

| What | What happens | Where it comes from |
| --- | --- | --- |
| CMYK in JPEG and TIFF, without a profile | Doesn't open: "Cannot convert source pixels to the SDR working format." | The decoder gives the image an sRGB profile and converts it, which leaves a CMYK image as it was (`src/worker/main.cpp`) |
| EXIF orientation in PNG | Shown as stored | Qt 6.8.3's PNG reader doesn't report it |
| BMP with the top row first | Doesn't open: "Invalid or unsupported image dimensions." | The size check in `src/worker/main.cpp` refuses what Qt's reader reports for a negative height |
| Animated APNG | Only the first picture is shown | Qt's PNG reader sees one picture |
| TIFF with uncompressed 8-bit colour tiles whose size is not a multiple of 1,024 bytes | Doesn't open on Windows; works on Linux | A check in libtiff 4.7.2, which it leaves out for files it can map into memory. Tiles of 128 or 256 pixels a side aren't affected |
| RAW whose largest preview is in the only linked directory (SubIFD) | A smaller preview is shown | `parseIfdPreviews` in `src/app/raw_preview.cpp` takes the directory's place for a list of places when there is just one |

The CMYK TIFF claim rested on `TiffPluginTests::ink`, which reads the file in the test's own process and never converts it.

## Table of formats

`decodes` and `playsAndPages` are in `tests/format_fixture_tests.cpp`.

| Format | Variant | Fixtures | Test |
| --- | --- | --- | --- |
| JPEG | Grey | `jpeg-grey.jpg` | `decodes` |
| JPEG | Colour, full and half colour resolution | `jpeg-colour.jpg`, `jpeg-colour-420.jpeg` | `decodes` |
| JPEG | Progressive | `jpeg-progressive.jpg` | `decodes` |
| JPEG | ICC profile, converted to sRGB | `jpeg-icc.jpg` | `decodes` |
| JPEG | EXIF orientation | none of its own | `AcceptanceTests::jpegOrientationApplied` |
| PNG | Grey: 1, 2, 4, 8 and 16 bits | `png-grey-1.png`, `png-grey-2.png`, `png-grey-4.png`, `png-grey-8.png`, `png-grey-16.png` | `decodes` |
| PNG | Colour: 8 and 16 bits | `png-colour-8.png`, `png-colour-16.png` | `decodes` |
| PNG | Palette: 1, 2, 4 and 8 bits | `png-palette-1.png`, `png-palette-2.png`, `png-palette-4.png`, `png-palette-8.png` | `decodes` |
| PNG | Alpha channel: grey and colour, 8 and 16 bits | `png-alpha-8.png`, `png-alpha-16.png`, `png-grey-alpha-8.png`, `png-grey-alpha-16.png` | `decodes` |
| PNG | Transparent colours without an alpha channel | `png-transparent-palette.png`, `png-transparent-grey.png`, `png-transparent-colour.png` | `decodes` |
| PNG | Interlaced | `png-interlaced.png` | `decodes` |
| PNG | ICC profile, converted to sRGB | `png-icc.png` | `decodes` |
| BMP | Palette: 1, 4 and 8 bits | `bmp-palette-1.bmp`, `bmp-palette-4.bmp`, `bmp-palette-8.bmp` | `decodes` |
| BMP | Run-length: 8 bits | `bmp-run-length.bmp` | `decodes` |
| BMP | Colour: 16, 24 and 32 bits | `bmp-colour-16.bmp`, `bmp-colour-565.bmp`, `bmp-colour-24.bmp`, `bmp-colour-32.bmp` | `decodes` |
| BMP | Alpha channel | `bmp-alpha.bmp` | `decodes` |
| GIF | Still, with and without interlacing | `gif-still.gif`, `gif-interlaced.gif` | `decodes` |
| GIF | Transparent colour | `gif-transparent.gif` | `decodes` |
| GIF | Animated | `gif-animated.gif` | `decodes` and `playsAndPages` |
| WebP | Lossless, with and without alpha | `webp-lossless.webp`, `webp-lossless-alpha.webp` | `decodes` |
| WebP | Lossy, with and without alpha | `webp-lossy.webp`, `webp-lossy-alpha.webp` | `decodes` |
| WebP | Animated | `webp-animated.webp` | `decodes` and `playsAndPages` |
| APNG | First picture only, as a still | `apng-first-picture.apng` | `decodes` |
| TIFF | Uncompressed, LZW, ZIP and PackBits | `tiff-uncompressed.tif`, `tiff-lzw.tif`, `tiff-lzw-predictor.tif`, `tiff-zip.tif`, `tiff-packbits.tif` | `decodes` |
| TIFF | Tiles, 8-bit colour | `tiff-tiles.tif` | `decodes` |
| TIFF | Grey: 8 and 16 bits | `tiff-grey-8.tif`, `tiff-grey-16-little-endian.tif`, `tiff-grey-16-big-endian.tif` | `decodes` |
| TIFF | Colour: 16 bits | `tiff-colour-16-little-endian.tif`, `tiff-colour-16-big-endian.tif` | `decodes` |
| TIFF | Palette: 8 bits | `tiff-palette.tif` | `decodes` |
| TIFF | Black and white | `tiff-black-is-zero.tif`, `tiff-white-is-zero.tif` | `decodes` |
| TIFF | Alpha channel | `tiff-alpha.tif` | `decodes` |
| TIFF | Orientation | `tiff-turned.tif` | `decodes` |
| TIFF | Several pages | `tiff-pages.tiff` | `decodes` and `playsAndPages` |
| TGA | Uncompressed colour: 16, 24 and 32 bits, version 2 | none of its own | `FormatTests::testTgaPictures` |
| RAW | Largest embedded JPEG preview | `raw-preview.dng`, `raw-preview.cr2`, `raw-preview.cr3`, `raw-preview.nef`, `raw-preview.nrw`, `raw-preview.arw`, `raw-preview.sr2`, `raw-preview.raf`, `raw-preview.orf`, `raw-preview.rw2`, `raw-preview.pef`, `raw-preview.iiq` | `decodes` |
| RAW | EXIF orientation of the preview | `raw-preview-turned.arw` | `decodes` |
| JPEG | CMYK | `jpeg-cmyk.jpg`, `jpeg-ycck.jpg` | `decodes` (expected failure: does not open) |
| PNG | EXIF orientation | `png-turned.png` | `decodes` (expected failure: shown as stored, not turned) |
| BMP | Top row first | `bmp-top-down.bmp` | `decodes` (expected failure: does not open) |
| APNG | Animated | `apng-animated.apng` | `decodes` and `playsAndPages` (expected failure: only the first picture is shown) |
| TIFF | CMYK | `tiff-cmyk.tif` | `decodes` (expected failure: does not open) |
| TIFF | Uncompressed 8-bit colour tiles whose size is not a multiple of 1,024 bytes | `tiff-tiles-of-768-bytes.tif` | `decodes` (expected failure on Windows only) |
| RAW | Largest preview in the only linked directory (SubIFD) | `raw-one-linked-directory.nef` | `decodes` (expected failure: a smaller preview is shown) |

## What is checked where

- **`tests/format_fixture_tests.cpp`** runs everywhere, Docker included. It writes the files with `scripts/generate-fixture.py --formats` and decodes each as a photo and as a thumbnail in the decoder process. Frames and pages go through `AnimationController`, as in the viewer. It also checks that the allowlist and the list hold the same extensions.
- **`scripts/ci/check_capabilities.py`** runs in the `guard` job on every pull request. It compares the page's two tables with the list, row by row, and checks that each named test exists. A changed heading or column, a row on one side only, a gap that is claimed and a third table are all errors.
- **`tests/format-fixtures.json`** is the list that both read.

## Decisions taken

- **All files are written by hand,** lossy ones included: baseline and progressive JPEG, lossless WebP and lossy WebP (flat blocks only). Nothing comes from Qt's writers. The lossy WebP encoder uses ten rows of probabilities from RFC 6386.
- **Tolerances:** 0 for lossless 8-bit files; 1 where 16-bit or 5-bit colour is rounded; 2 for lossy WebP, 3 for JPEG, 4 for TIFF with alpha (the reader multiplies by alpha and back), 6 for a JPEG with a linear profile, where dark steps grow. Where colour is stored at half resolution, pixels at the edge of a colour tile aren't compared.
- **JPEG orientation and TGA keep their existing tests,** `AcceptanceTests::jpegOrientationApplied` and `FormatTests::testTgaPictures`. The eight orientations of PR 69 aren't repeated.
- **`QEXPECT_FAIL` marks a known gap.** The suite had no convention for it. The decoder process must still answer and end normally for these files.
- **The allowlist has no list to read,** so the test tries every quoted text in `src/core/navigation.cpp` and every extension of up to three characters.
- **The platform columns are gone from the page.** Windows and Docker have the same answer in every row but one, which names Windows. The list marks that gap with `"system": "windows"`, so the test expects the file to work elsewhere.
- **RAW containers** follow the layout of each camera family, with a second, smaller preview of another picture in 9 of the 12. They hold no sensor data and no camera's name but the signatures.

## Files changed (grant check)

```
$ git diff --name-only origin/main...HEAD
.github/workflows/build.yml
CMakeLists.txt
cmake/FormatFixtureTests.cmake
docs/SUPPORTED-CAPABILITIES.md
docs/handoff/FMT-FIXTURES-HANDOFF.md
scripts/ci/check_capabilities.py
scripts/ci/test_check_capabilities.py
scripts/generate-fixture.py
tests/format-fixtures.json
tests/format_fixture_tests.cpp
```

Beyond the row's grant: the two scripts in `scripts/ci` and the step in `build.yml`, granted by the lead during the work; `tests/format-fixtures.json`, the shared list, whose place the lead left to me; and this handoff.

## Fail-before evidence

One part changed at a time, `format_fixture_tests` on Windows. All other tests passed in each run.

| Change | Tests that fail |
| --- | --- |
| The allowlist also holds `.heic` | `everyListedExtensionHasAFixture` |
| Orientation not applied | `decodes`: `tiff-turned.tif`, `raw-preview-turned.arw` |
| Embedded profile ignored | `decodes`: `jpeg-icc.jpg`, `png-icc.png` |
| Red and blue swapped | 61 rows of `decodes` |
| RAW: the smallest preview is taken | `decodes`: the 9 containers with two previews, and `raw-preview-turned.arw` |
| RAW: no scan for previews | `decodes`: `raw-preview.cr3`, `.raf`, `.orf` and `.rw2` |
| Later frames show the first one | all 3 working rows of `playsAndPages` |
| Every delay is 100 ms | `playsAndPages`: GIF and WebP |
| A known gap listed as working (CMYK JPEG) | `decodes`: both CMYK files |
| A working variant listed as a gap (tiles) | `decodes`: `tiff-tiles.tif`, an unexpected pass |
| A fixture missing from the list | `everyFixtureIsListed` |
| No fixture for `.tiff` in the list | `everyListedExtensionHasAFixture`, `everyFixtureIsListed` |

Eleven of these ran at `fa2e573`, the smallest preview at `302b338`, which only enlarges the small previews. Hosted Linux at `53cef1b` showed the unexpected pass of `tiff-tiles-of-768-bytes.tif`, before that gap was marked as one on Windows only.

The page check: `python scripts/ci/test_check_capabilities.py` breaks a sample page in 20 ways and the list in 10. Against the real page at the base, `check_capabilities.py` says:

```
"## Image formats" needs the heading "### Formats and variants" once.
"## Image formats" needs the heading "### Known gaps" once.
```

## Test output

```
format_fixture_tests   Totals: 91 passed, 0 failed, 0 skipped, 0 blacklisted, 12001ms   (8 expected failures among them)

$ python scripts/ci/test_check_capabilities.py
Ran 6 tests in 0.002s
OK
$ python scripts/ci/check_capabilities.py
docs/SUPPORTED-CAPABILITIES.md matches tests/format-fixtures.json: 42 variants.
```

## Unverified

- Files from real cameras and from other programs; everything here is generated.
- The Docker gate. Hosted Linux runs the same test.
- CMYK with an embedded profile.

## Open questions for the lead

- Which of the known gaps should be fixed for 1.0? CMYK and top-down BMP refuse the file, so they matter most.
- `docs/DOCKER.md` line 33 still says that neither WebP nor TGA has a decode test. It is outside this packet's grant.
