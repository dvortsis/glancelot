# READER-FOLLOWUP handoff

- **Branch:** `claude/reader-followup`
- **PR:** [dvortsis/glancelot#57](https://github.com/dvortsis/glancelot/pull/57), draft, stacked on #52
- **Exact base:** `216379fe650766dab07fcb64a0bb95558ef02c92`, the tip of `claude/reader-formats`
- **Code tip:** `6b4eba9`; the commits after it change this handoff only.
- **Answer to the review:** `git diff 9e1300f..HEAD`. The review is `docs/verification/READER-FOLLOWUP-REVIEW.md` on `claude/review-reader-followup`.
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022.

## What the change does

1. **HDR colour values stay in range.** `src/app/hdr_color_range.hpp` turns a floating-point image with a PQ or HLG profile into 16-bit colours before the conversion to sRGB. The decoder process calls it before each of its four conversions. It takes any `QImage`, so animation frames can use it too.
2. **The format is given to the reader explicitly.** `selectFormat` in `src/app/image_formats.hpp` finds the format from the file's first bytes. The decoder process and the viewer's three readers use it. ICO, TGA and WBMP have weak signatures or none, so their reader must also confirm the file.
3. **A TGA picture is right or the file is refused.** `selectFormat` refuses what the reader would show wrong, for the decoder process and the viewer alike. `readImage`, next to it, makes files without alpha opaque and gives 16-bit colours their full range.
4. **Each BMP decode starts from an empty picture,** also in `readImage`. The part of a picture that a cut-short file lacks is black, or transparent if the file has alpha.
5. **Tests that were missing:** a file replaced on disk before a later page is read, the format check for thumbnails, and the RAW header parser's rules for linked directories (each read once, 32 directories, 4096 entries), the TIFF signatures, and a WBMP that begins like a TGA.

## What TGA support covers

One line for the supported-formats document:

> TGA: uncompressed true colour with 16, 24 or 32 bits and the version 2 footer, stored top-down or bottom-up, with alpha where the file declares it. Not supported: RLE, grey, colour-mapped, right-to-left, interleaved and premultiplied files, and files with an image ID.

## Behaviour that changes

- **Ordinary TGA files now open,** with every pixel right. They were taken for cursors and failed to decode. TGA files without the version 2 footer still don't open, as before.
- **TGA files with an image ID no longer open.** They were shown with the wrong colours. The same goes for right-to-left and interleaved files, a colour map, a missing row, and alpha bits that contradict each other.
- **A cut-short BMP** has an empty part where the file ends.
- A floating-point image with a PQ or HLG profile loses its values below 0 and above 1.

## Decisions taken

- **Only PQ and HLG are changed.** Other floating-point images, 16-bit images and 8-bit images keep every pixel; `testOtherColorsUnchanged` checks that.
- **Weak formats are tried as ICO, then TGA, then WBMP.**
- **TGA with 16 bits is shown, not refused.** The reader gives each colour as 0 to 31, so filling the range is exact.
- **TGA with an image ID is refused.** The reader starts in the wrong place, and putting that right would mean a reader of our own.
- **The TGA extension area counts.** If it says that the alpha channel is undefined, the picture is opaque. If it says premultiplied, or no alpha where the header declares some, the file is refused.
- **The empty picture is for BMP only.** In a probe of damaged files (250 for each of 64 generated files, in all eight formats but TGA), only BMP needed it. For a 24 MP JPEG it would add about 29 ms (115 to 144 ms, lowest of 24). For a 24 MP BMP it adds 18 ms (90 to 108 ms). Measured in a build slot.
- **A BMP can turn out to have another pixel format than its reader announces** (32 bits with an alpha mask). It is then read a second time.
- **`readImage` isn't used for RAW previews (always JPEG) or in the animation bar** (files with several pictures), where it would do nothing.
- **The colour call for the two embedded RAW previews has no test.** The preview extractor returns only JPEG data, so the call leaves them as they are.
- **Correction to the READER-FORMATS handoff:** it said that no test can reach the check in `jumpToFrame`. `testFileReplacedOnDisk` does, with a 70-page TIFF.

## Files changed (grant check)

```
$ git diff --name-only 216379f..HEAD
docs/handoff/READER-FOLLOWUP-HANDOFF.md
src/app/animation_controller.cpp
src/app/hdr_color_range.hpp
src/app/image_formats.hpp
src/app/metadata_parser.cpp
src/worker/main.cpp
tests/animation_tests.cpp
tests/format_tests.cpp
tests/metadata_tests.cpp
```

All granted; `hdr_color_range.hpp` is the new header for the colour helper. No shared header, CMake file, UI file or UI string changed.

## Fail-before evidence

At `6b4eba9`, one part removed at a time, Windows, `format_tests`:

| Part removed | Tests that fail |
|---|---|
| BigTIFF signatures | `testFormatByFirstBytes` BigTIFF, both byte orders |
| Big-endian TIFF signature | `testFormatByFirstBytes` "TIFF, big-endian" |
| The reader confirms the file (`canRead`) | "WBMP that begins like a TGA" and 10 rows of `testTgaRefused` |
| The reader is reset between tries | "WBMP that begins like a TGA" |
| The whole TGA check | "TGA with an image ID" and 18 rows of `testTgaRefused` |
| TGA: image ID | "TGA with an image ID" and 9 rows of `testTgaRefused` |
| TGA: file long enough for its pixels | `testTgaRefused` "a row missing" |
| TGA: direction and interleaving | `testTgaRefused` "right to left", "interleaved" |
| TGA: extension area | 2 rows of `testTgaPictures`, 3 of `testTgaRefused` |
| TGA: opaque without alpha | 7 rows of `testTgaPictures`, both of `testTgaThumbnailColors` |
| TGA: full range for 16 bits | 4 rows of `testTgaPictures`, `testTgaThumbnailColors` "16 bits" |
| Scaling after the pixels are right | both rows of `testTgaThumbnailColors` |
| BMP: empty picture | all 5 rows of `testCutShortBitmap` |
| BMP: second read | `testCutShortBitmap` "32 bits with alpha" |
| BMP: size limit | `testBitmapOverSizeLimit` |

At `192de0e` or before, with all five test programs:

| Part removed | Tests that fail |
|---|---|
| Colour helper, thumbnail call | `testHdrColorsInRange` PQ and HLG |
| Colour helper, photo call | `testHdrColorsInRange` PQ and HLG |
| Explicit format (detection by content, as before) | `testFormatByFirstBytes` TGA 24, 32 and 16 bits |
| Format check in `jumpToFrame` | `testFileReplacedOnDisk` |
| Format check for thumbnails | 13 rows of `testFormatByFirstBytes` |
| Each directory read once | `rawSizeFromLinkedDirectories` "an empty directory last" |
| Limit of 32 directories | `rawSizeFromLinkedDirectories` "33 directories" |
| Limit of 4096 entries | `rawSizeFromLinkedDirectories` "4097 entries" |

All other tests in those programs passed in each run. The new tests weren't run against the base itself, because they call the new helpers.

## Test output

Windows, at `6b4eba9`:

```
metadata_tests            Totals: 78 passed, 0 failed, 0 skipped, 0 blacklisted, 362ms
metadata_safety_tests     Totals: 96 passed, 0 failed, 0 skipped, 0 blacklisted, 592ms
animation_tests           Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 858ms
format_tests              Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted, 11423ms
thumbnail_tests           Totals: 36 passed, 0 failed, 0 skipped, 0 blacklisted, 7132ms
```

## Files that opened before still open

A separate probe compared the old and new choice of format on 300,000 generated files with changed headers (not part of the test suite). No file that could be read before was refused. That was at `9e1300f`; since then the TGA files listed under "Behaviour that changes" are refused. In 7,819 cases a TGA file that was taken for an icon can now be read. In 4,529 more the answer differs, but the file can't be read either way. GIF wasn't in the probe, because Qt can't write it; `testFormatByFirstBytes` covers it.

## Time per photo

Measured at `42063c0`, before the TGA and BMP changes, which don't touch these files.

Microseconds, as lowest / median / highest of 12 alternating rounds; each round gives the 10th percentile of 150 loads. Release build, performance cores, under the gate lock.

| File | Pane before | Pane after | Animation check before | Animation check after |
|---|---|---|---|---|
| JPEG, 24 MP | 71 / 107 / 175 | 70 / 153 / 160 | 77 / 85 / 96 | 75 / 80 / 89 |
| PNG | 72 / 82 / 131 | 65 / 75 / 153 | 83 / 95 / 106 | 74 / 80 / 90 |
| TIFF, 24 MP | 101 / 112 / 162 | 93 / 102 / 192 | 108 / 127 / 168 | 111 / 116 / 242 |
| WebP | 76 / 140 / 169 | 60 / 62 / 101 | 85 / 96 / 146 | 72 / 78 / 124 |
| TIFF named NEF | 55 / 61 / 70 | 49 / 58 / 71 | 43 / 46 / 52 | 39 / 44 / 56 |

- The lowest values are equal or lower, except the animation check for TIFF (3 µs higher).
- The JPEG pane median is 46 µs higher, with nearly the same lowest value and a lower highest value. The comparison can't rule out a small cost there.
- The decoder process uses the same function. Its own time wasn't measured, nor was the colour helper's.

## Unverified

- Linux on this PC. The hosted Windows and Linux jobs passed at `6b4eba9`.
- TGA files written by other programs; all files here are generated.
- The full gate.
- Real HDR photos and real camera files; the repository has none.
- This change together with the new TIFF reader in #54.

## Open questions for the lead

None. The TGA question is settled: a picture is right, or the file gives the usual error.
