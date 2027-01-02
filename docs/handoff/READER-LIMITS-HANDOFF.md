# READER-LIMITS handoff

- **Branch:** `claude/reader-limits`
- **PR:** [dvortsis/glancelot#75](https://github.com/dvortsis/glancelot/pull/75)
- **Exact base:** `bb02e8efaf60ecbf6310455ceaf7e2e411f7b8b9`, `main`. `claude/fmt-fixtures` (PR 74) is merged in at `dbdc82f19e1d94e88c73cac116f44cc0ccb2619d`, its approved head, and `main` at `ae63f0558cf7a29762f4fbb64b61e964b8cfbe45`, both without conflicts
- **Code tip:** `013b1588efc34b41f211a6e17f1adbd93fb2f120`; the commit after it changes this handoff only
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022

## What changed

- **RAW previews** (`src/app/raw_preview.cpp`):
  - The search reads each directory once, up to 256 directories, 16,384 entries in all and 1,024 in one directory. Something that isn't a directory doesn't count towards these limits.
  - A single linked directory (SubIFD) is read from the entry itself, as TIFF says for values of up to four bytes. The same goes for 16-bit values.
  - The scan for JPEG pictures finds them at any position, odd ones included (RAW-SCAN-ODD, moved into this PR by the lead). It has a limit for the whole file on reading headers and on bytes searched in vain.
  - The search keeps the largest preview it has seen, not a list. A picture without a size, such as sensor data stored as lossless JPEG, is never kept, so the scan still runs.
- **Animated WebP** (`src/app/image_formats.hpp`, `src/app/animation_controller.cpp`): the canvas is transparent where no frame covers it, as it already was for files with alpha. If the first frame doesn't cover the canvas, the file is read again from a copy in memory that is marked as having alpha. The file on disk isn't touched.
- **One known gap less** (`docs/SUPPORTED-CAPABILITIES.md`, `tests/format-fixtures.json`, `scripts/generate-fixture.py`): the RAW preview in a single linked directory works, so its row moved to the claims. A new fixture has its large preview at an odd position.

## Decisions taken

- **The first frame decides, as the reader placed it** (`QImageReader::currentImageRect`). The alternatives were to set the flag in every animated file, which would blend every ordinary animation with alpha and cost time, or to find the frame in the bytes before the first read, which would be a second parser that may disagree with the reader.
- **A file with alpha whose first frame leaves the canvas open is read twice too,** although the reader fills its canvas. The reader doesn't say whether the file has alpha, and one rule for all is simpler. Files whose first frame covers the canvas are read once, as before.
- **Transparent, not the file's background colour.** Files with alpha already get a transparent canvas.
- **If a file has alpha in its frames but doesn't say so, and leaves the canvas open,** its alpha now counts. If its first frame covers the canvas, its frames stay opaque, as before.
- **A directory is plausible** if its entries fit into the file and at least half of its first eight have a type that TIFF knows. Half, so that one odd entry from a camera doesn't hide its previews.
- **The scan first takes only pictures whose headers follow each other without a gap.** The first three bytes of a JPEG picture also occur by chance in sensor data. Only if there is no such picture, it takes one with gaps, as before. So a large preview with extra bytes between its headers loses to a small one without. The base showed the large one; no camera that writes such files is known.
- **The limit of 10 levels of directories is gone.** The number of directories limits the work now, so a preview deep in a chain is found.
- **Limits equal to the metadata parser's,** 256 directories and 16,384 entries. The metadata parser already reads each directory once, and its loops have limits, so nothing changes there.
- **Cancelling needs no check in the search.** It runs only in the decoder process, which is ended on cancel (`retireIoProcess`).
- **Other formats need no change.** GIF, APNG, TIFF, ICO, BMP, PNG, JPEG and still WebP were checked with 402 generated files.
- **A RAW file that is still being copied keeps its small preview.** If the large picture has no end yet, the scan goes on inside it, as before.

## Files changed (grant check)

```
$ git diff --name-only dbdc82f19e1d94e88c73cac116f44cc0ccb2619d...HEAD
CMakeLists.txt
cmake/ReaderLimitsTests.cmake
docs/SUPPORTED-CAPABILITIES.md
docs/handoff/READER-LIMITS-HANDOFF.md
scripts/generate-fixture.py
src/app/animation_controller.cpp
src/app/image_formats.hpp
src/app/raw_preview.cpp
tests/format-fixtures.json
tests/reader_limits_tests.cpp
```

All are in the packet's grant, besides this handoff. The lead added `docs/SUPPORTED-CAPABILITIES.md`, `scripts/generate-fixture.py` and `tests/format-fixtures.json` for the row above and the new fixture. `src/worker/main.cpp` and `decode_client` are unchanged.

## Fail-before evidence

One part changed at a time on Windows. The names are from `reader_limits_tests` if nothing else is said.

| Change | Tests that fail |
| --- | --- |
| `raw_preview.cpp` as at the first reviewed head, `2b4553f` | `linkedDirectoriesAreRead`: 1 linked; `otherDataIsNoDirectory`; `entriesAreLimited`: over the limit of one directory; `previewsAreFoundAnywhere`: 28 of 32 rows; `bytesByChanceAreNoPreview`; `gapsBetweenHeadersAreAllowed`; `format_fixtures`: `raw-one-linked-directory.nef`, `raw-odd-position.raf` |
| One linked directory read as a list | `linkedDirectoriesAreRead`: 1 linked, both types; `format_fixtures`: `raw-one-linked-directory.nef` |
| Links of the type IFD not read | `linkedDirectoriesAreRead`: type 13 with 1, 2 and 5 links |
| 16-bit value read as 32-bit | `otherDataIsNoDirectory` |
| Every link counts as a directory | `otherDataIsNoDirectory` |
| No limit on entries | `entriesAreLimited`: over the limit, and within a directory |
| Entry limit of 100 | `entriesAreLimited`: up to the limit, up to the limit of one directory, behind a long directory |
| Entry limit one higher | `entriesAreLimited`: over the limit within a directory |
| No limit for one directory | `entriesAreLimited`: over the limit of one directory |
| Lower limit on missed bytes | `previewSearchEnds`: scan past 32 MB without an end |
| Scan looks at even positions only | `previewsAreFoundAnywhere`: 20 of 32 rows; `bytesByChanceAreNoPreview`; `gapsBetweenHeadersAreAllowed`; `format_fixtures`: `raw-odd-position.raf` |
| Scan takes headers with gaps at once | `bytesByChanceAreNoPreview` |
| Scan never takes headers with gaps | `gapsBetweenHeadersAreAllowed` |
| The canvas is never filled | `thumbnailCanvasIsFilled`, `pictureCanvasIsFilled`, both rows of `playedCanvasIsFilled`, both open rows of `coveredCanvasIsReadOnce` |
| A covered canvas is read again | `coveredCanvasIsReadOnce`: both covered rows |

Round 2 of the review, at this head:

| Change | Tests that fail |
| --- | --- |
| A picture without a size is kept | `sensorDataIsNoPreview`: one and two linked directories |
| No upper limit on a stated length | `statedLengthHasALimit` |
| A stated length isn't compared with the file's size | `statedLengthFitsIntoTheFile` |
| Directories read again | `previewSearchEnds`: directories |
| The next directory read before the linked ones | `linkedDirectoriesComeFirst` |
| The canvas is never filled | the same tests as above, and `fileThatCannotBeReadGivesNoPicture` |

The limits of the first round (256 directories, header steps, missed bytes) were shown the same way at `d6cc102`.

## Test output

```
reader_limits_tests    Totals: 72 passed, 0 failed, 0 skipped, 0 blacklisted, 3633ms
format_fixture_tests   Totals: 175 passed, 0 failed, 0 skipped, 0 blacklisted, 16011ms   (13 expected failures among them)

$ python scripts/ci/check_capabilities.py
docs/SUPPORTED-CAPABILITIES.md matches tests/format-fixtures.json: 41 variants.
```

`format` and `animation` passed too.

## Speed

Scan of 80 MB of generated data in memory, with a 1920 by 1280 preview near its end or none. Median of 9 in ms. The base didn't find this preview, because it is at an odd position, so it read to the end as well.

| Data | Base, no preview | Now, no preview | Base, preview | Now, preview |
| --- | --- | --- | --- | --- |
| Random | 38.2 | 20.7 | 33.6 | 11.1 |
| Random, as inside a JPEG picture | 16.9 | 10.6 | 17.3 | 11.2 |
| Zeros | 15.8 | 4.5 | 15.6 | 5.5 |
| 14-bit samples | 18.3 | 8.3 | 16.3 | 8.7 |
| All bytes 255 | 20.7 | 19.3 | 20.9 | 19.9 |

Thumbnails of a 480 by 320 WebP file, best of 14 runs of 200, in ms per picture: animated 3.54 with the base and 3.45 now, still 3.07 and 3.05.

## Compared with the base

1,283 generated files with both decoders. 1,137 gave the same answer. Nearly all others have a preview at an odd position or a single linked directory, which the base didn't read.

## Unverified

- Real camera files.
- The Docker gate. Hosted Linux runs the same tests.

## Open questions for the lead

None.
