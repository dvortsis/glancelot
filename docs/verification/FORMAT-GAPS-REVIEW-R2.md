# FORMAT-GAPS review, round 2

- **Verdict:** APPROVED
- **PR:** [dvortsis/glancelot#85](https://github.com/dvortsis/glancelot/pull/85)
- **Reviewed head:** `4196be2e741d406d209cec57bbdaf22705d48918`
- **Scope:** the packet's own changes since round 1 (`fd7e8e480ba69abb74ffc1679263abf15222c792`), on `main` at `03906e63a3ed10be4b44ec7eb5c38afbd370fcf1`
- **Reviewer:** a fresh session on Windows 11 with Qt 6.8.3 and MSVC 2022, which had no part in the packet or in round 1

The 16 files that differ from `main` are those the handoff lists.

## Blocking

None.

## Round 1

| Finding | Now |
| --- | --- |
| 1, unusual TIFF and BMP files | Closed. Each tile starts empty, TIFF pictures are read into an empty one, and BMP pictures with a palette are scaled in colour. |
| 2, bytes in front of Adobe's marker | Closed, see "Adobe's marker" |
| 3, a file saved again while it is opened | Closed, see "A file that changes" |
| 4, 16-bit colour TIFF named a palette | Closed. The rule fits the one in libtiff's `tif_dirread.c`. |
| Notes 2 and 5, tests for FF bytes and BigTIFF, and the text about inks | Done |

## Notes, none blocking

1. **One line has no test.** `readImage` reads a BMP file a second time if its pixels turn out to have alpha (`src/app/image_formats.hpp`, "some files with alpha"). `main` has that line too. With it taken out, no test fails. It is right today. The lead has a file that covers it.
2. **Three smaller conditions have no test either:** the least length of Adobe's segment (14), the stop at the pixels in `hasAdobeMarker`, and the alpha of a scaled palette picture. The first two were checked here with files of their own.
3. **Photos behind a symbolic link.** The revision is that of the link itself, as before. If the file behind it changes and the decode fails, the message is still the one for a damaged file. A look at size and time first, as thumbnails do now, would cover it.
4. **RAW thumbnails** compare neither size nor time, as on `main`.
5. `cmake/TiffSources.cmake` says "The archives are used unmodified". That is true of the archives. A mention of the changed copy would help the next reader.
6. The queue row still says "Lands after D1A".

## Adobe's marker

By reading, `hasAdobeMarker` follows the same steps as libjpeg's `next_marker` and its look at an APP14 segment. 34 CMYK JPEG files through the real decoder agree with that:

- 1 to 70,000 stray bytes, runs of FF, FF 00, and markers without a length in front of it
- segment lengths 13, 14 and 40; a segment of another maker before or behind it; lengths of 0 and 1 in front of it
- the marker inside a thumbnail, inside a comment, behind the pixels, and just in front of them
- files cut off in the pixels, which open, and in the marker, which are refused

With 20 MB of stray bytes, more than the limit of 16 MB, the ink counts as plain. Only CMYK pictures get this far, so other JPEG files pay nothing.

## A file that changes

- Every failure after the size is announced that depends on the file goes through `failDecode`: decode, pixel format and size, for images and for RAW previews. The three others there are about the request and the memory.
- The text has "changed while decoding", which `workerCanPass` in `src/app/viewer_controller.cpp` looks for.
- A file that is gone has no known revision, which differs from the first one, so it counts as changed too.
- **The two cases without a test:** reading is enough. The unknown first revision is one condition, `initial.known`, the same as for a decode that works. For thumbnails, two lines changed places, and the check doesn't use the picture.

One change at a time in `src/worker/main.cpp`, with the three tests of revisions in `fs_watch_tests`:

| Change | Tests that fail |
| --- | --- |
| None | none, 9 passed |
| Images: a failed decode isn't compared first | `decodeRejectsSameTupleEditAfterAdmissionProbe`; `failedDecodeNamesTheNewRevision`: the changed PNG |
| RAW: the same | `failedDecodeNamesTheNewRevision`: the changed RAW file |
| Every failure is called a change | `failedDecodeNamesTheNewRevision`: both unchanged files |
| Another text | `failedDecodeNamesTheNewRevision`: both changed files |

The comparison for the pixel format and for the size was checked by reading only.

## The changed copy of Qt's file

- It differs from the archive's file in two lines: the notice with the date on top, and the one that empties the tile.
- Configured again with nothing changed: the copy keeps its time, and it isn't compiled again. Deleted: it is written and compiled again.
- The expected line missing, or there twice: configure stops with the message. Source with CRLF line ends: the same copy.
- The checksum of both archives is compared before that, as on `main`. The archives in the shared folder still match, and nothing was downloaded.
- The notices, the SBOM comment and the copy itself name the change and its date. Qt's licence header stays.
- `Dockerfile` copies `cmake` and `tools` and builds the plugin the same way.

## Pictures

- 11,664 generated files, whole, cut off and changed, through the decoder's code, whole and shrunk. TIFF was in strips, tiles and planes, with 13 compressions. No process ended early. For JPEG, PNG, BMP and TIFF, the formats that this packet changes, reads give the same picture every time.
- Against the decoder of `main`, the answers for these formats differ only for CMYK, BMP with the top row first, BMP with a palette when shrunk, turned PNG, TIFF planes, some damaged TIFF files, and the reason given for refused files.

## Tests

```
$ ctest -R '^(format_gaps|format_fixtures|tiff_plugin|qt_sources|packaging_checks)$'
100% tests passed out of 5

$ ctest -R '^fs_watch$'      (under the gate lock)
Test time =  81.62 sec
Test Passed.

docs/SUPPORTED-CAPABILITIES.md matches tests/format-fixtures.json: 43 variants.
pr_guard: code=True, 0 error(s)
```

One change at a time, with `format_gaps_tests` and `format_fixture_tests` run on each:

| Change | Tests that fail |
| --- | --- |
| Tiles not emptied | `tilesStartEmpty`, `greyTilesStartEmpty` |
| TIFF read without an empty picture | `repeatedEntryGivesOnePicture` |
| BMP read without an empty picture | `topRowFirstCutOff` |
| Palette pictures scaled as they are | `paletteIsScaledInColour` |
| BMP with alpha not read again | none, note 1 |
| Stray bytes end the search for the marker | `adobeMarkerIsFound`, 3 rows |
| Length of Adobe's segment not looked at | none, note 2 |
| Search for Adobe's marker doesn't stop at the pixels | none, note 2 |
| Palette label kept for 16-bit colour | `tiffRowsHoldEveryColour`, `sixteenBitColourIsRead`, 4 rows |
| BigTIFF read as plain TIFF | `sixteenBitColourIsRead`, 4 rows |
| Late page read plainly | `inkOnALatePage` |
| Scaled palette picture without alpha | none, note 2 |

## Speed

Thumbnail of a picture of 3000 by 2000 pixels, median of 21 alternating runs under the gate lock, in ms. The base is the decoder source and TIFF plugin of `main`. The answers were the same byte for byte.

| File | Base | Now |
| --- | --- | --- |
| BMP, 24 bits | 25.3 | 25.2 |
| BMP, 32 bits | 28.7 | 28.8 |
| BMP, alpha | 34.9 | 34.8 |
| BMP, alpha, read twice on both | 72.8 | 72.2 |
| BMP, palette | 11.2 | 10.1 |
| JPEG | 9.5 | 9.6 |
| PNG | 79.1 | 82.5 |
| TIFF | 16.4 | 18.3 |
| TIFF, LZW | 67.2 | 69.4 |
| TIFF, fax | 45.2 | 45.5 |

## For PR 69

PR 69 (`827a882f` when this was read) has its own `src/worker/main.cpp`. It must take over:

- `glancelot::detail::transformation(reader)` in place of `reader.transformation()`, which gives the announced size and the turn
- `failDecode` for the three failures behind the decode, for images and RAW: no picture, pixel format, size
- the thumbnail's comparison of size and time in front of its decode error
- the tests in `tests/fs_watch_tests.cpp`, and one of a turned PNG through both steps

Its decode already goes through `readImage`.

## Not checked

- Docker, and Linux by a run here. The hosted `linux-viewer` job passed on this head, all 82 tests, `fs_watch` and `tiff_plugin` among them. The hosted Windows `viewer` job hadn't finished when this was written
- Real files from print programs
