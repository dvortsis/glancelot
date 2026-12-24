# FMT-FIXTURES review

**Verdict: CHANGES REQUIRED**

- **Pull request:** 74, `claude/fmt-fixtures`
- **Reviewed head:** `8cfbd08d2267d6b099b5808d7e9cdd94a1d4ef94`
- **Base:** `bb02e8efaf60ecbf6310455ceaf7e2e411f7b8b9` (`main`)
- **Reviewed on:** Windows 11, MSVC 2022, Qt 6.8.3. The reviewer didn't work on the packet.

The fixtures are right, the pixel comparison is strong, and every known gap on the page is described as it behaves today. Three checks still pass when they should fail. All three fixes are small and need no product change.

## Blocking

### 1. The page check misses table rows that don't start with `|`

`scripts/ci/check_capabilities.py:87` ends a table at the first line that doesn't start with `|`, and line 95 looks for stray rows by the same character. GitHub needs no leading `|`: rendered through its Markdown API, such a line became a normal row of the table above it. The handoff says that a third table is an error.

These changes to the real page all pass:

| Change | Result |
| --- | --- |
| ``HEIC \| `.heic` \| Colour \| `a.heic` `` right after the last row of "Formats and variants" | passes |
| A third table written without leading pipes | passes |
| A third table as HTML, or inside a quote (`>`) | passes |
| Both tables inside an HTML comment, so that the page shows neither | passes |

**Fix:** treat every line of the section that holds a `|` outside the two tables as an error, and refuse `<table` and `<!--` there. Add the first two cases to the self-test.

### 2. No test notices a fixture that isn't in the format or variant of its name

The decoder goes by content, and `decodes` (`tests/format_fixture_tests.cpp:250`) compares only pixels. The page offers the file name as the proof of a claim. Each of these changes to the generator left the result at 91 passed, 0 failed:

| File | Content put in it |
| --- | --- |
| `jpeg-colour.jpg` | a PNG |
| `webp-lossless.webp` | a PNG |
| `tiff-lzw.tif` | an uncompressed TIFF |
| `jpeg-progressive.jpg` | a baseline JPEG |

**Fix, required:** compare each file's signature with the `format` of its entry in the list. For variants, checking the field that names them (the TIFF compression tag, the JPEG frame marker, PNG depth and colour type) would be enough; this part is recommended.

The files are right today; see "The generator".

### 3. A known gap that gets worse goes unnoticed

`QEXPECT_FAIL` at line 263 accepts any difference, so the "What happens" column isn't tested. Each of these left the result at 91 passed, 0 failed, with the same 8 expected failures:

| Gap on the page | What happened instead |
| --- | --- |
| PNG orientation: "Shown as stored, not turned" | the file didn't open |
| RAW: "A smaller preview is shown" | the file didn't open |
| TIFF tiles: "Does not open on Windows" | it opened with a wrong picture |
| CMYK JPEG: "Does not open" | it opened with a wrong picture |

The photo and the thumbnail also share one text, so a fix of only one of them isn't seen either.

**Fix:** check the outcome that the page states, for the photo and the thumbnail each: refused with an error, or exactly this picture (stored orientation, small preview). Keep the expected failure for the right picture.

## Not blocking

1. **RAW previews at an odd position aren't found.** `scanForJpegs` (`src/app/raw_preview.cpp`) moves two bytes at a time. With one byte inserted before the preview in `raw-preview.raf`, the file gives "No embedded preview found in RAW file." By the code, CR3, ORF and RW2 files that need the scan are affected too; only RAF was tried. The error is older than this packet, but "Largest embedded JPEG preview" is claimed without it. Add it to the known gaps, or fix the scan in another packet.
2. **"Deterministic" depends on Python's zlib.** Two runs with one Python are identical. Python 3.12 (zlib 1.3.1) and 3.15 (zlib-ng) write different PNG and APNG bytes. The unpacked content is the same, and so are all other files and all expected pixels.
3. **The TIFF files lack fields that baseline TIFF 6.0 requires:** XResolution, YResolution and ResolutionUnit. Readers accept that.
4. **`jpeg-colour-420.jpeg` can't show a shift by one pixel:** the edges of its tiles are skipped, and the slope inside is smaller than the tolerance. It is the only such file, and the other JPEG files show the shift.
5. **The handoff's reason for the tile gap is slightly off.** libtiff doesn't leave the check out for mapped files. It compares the buffer's size, which is rounded up to 1,024 bytes only when the file isn't mapped. The rule on the page is right.
6. **`docs/DOCKER.md` line 33** still says that WebP and TGA have no decode test. The handoff names it.
7. **Claims in prose, or under another `##` heading, aren't checked.** A table check can't cover them; worth a line in the script's description.

## What was checked

### Mutations of the app

One build with the changes behind an environment variable; one run of `format_fixture_tests` each.

| Mutation | Failed | Noticed by |
| --- | --- | --- |
| None | 0 | |
| Red and blue swapped: both, photo only, thumbnail only | 61 each | `decodes` |
| Shifted by one pixel, right or down | 75 each | `decodes` |
| Lowest bit, lowest two or lowest three bits lost | 45, 73, 75 | `decodes` |
| Premultiplied alpha | 12 | `decodes`, all files with partial alpha |
| Alpha dropped | 15 | `decodes` |
| Orientation not applied | 2 | `tiff-turned.tif`, `raw-preview-turned.arw` |
| WebP, TIFF or GIF plugin missing | 6, 18, 5 | that format's files |
| Last frame repeats the one before; colours of frames swapped | 3 each | `playsAndPages` |
| Frames without alpha | 1 | `playsAndPages` |
| Delays 10 ms longer | 2 | `playsAndPages` |
| `.heic` or `.ico` on the navigation allowlist | 1 each | `everyListedExtensionHasAFixture` |
| Tile gap fixed (the file opened so that it can be mapped) | 1 | unexpected pass of `tiff-tiles-of-768-bytes.tif` |

### Mutations of the fixtures

Eight pass and are in findings 2 and 3. These are noticed: pages in the wrong order, a cut-off animated APNG, and a missing file.

### The page check

Of 34 changes to the page or the list, these are caught: a renamed heading, a heading with a space after it, a table split by an empty line or by text, an extra, indented or repeated row, reordered columns, an empty table or page, an empty list, a claim without a fixture, a fixture without a claim, a changed fixture name, a changed gap text, and a gap that is also claimed. Reordered rows and extra spaces in cells pass, rightly. The rest is in finding 1 and in note 7.

### The page against the app

| Known gap | Seen in the decoder process |
| --- | --- |
| CMYK in JPEG and TIFF | "Cannot convert thumbnail pixels." |
| BMP, top row first | "Invalid or unsupported image dimensions." |
| PNG orientation | the stored picture, exactly |
| Animated APNG | the first picture, exactly |
| RAW, one linked directory | the small preview, within 1 |
| TIFF tiles of 768 bytes | "Image decode failed: Unable to read image data" |

**TIFF tiles on Windows:** the user gets an error and no picture. Uncompressed colour tiles of 16 and 48 pixels a side fail (768 and 6,912 bytes), and 32 works (3,072), as the page says. LZW colour tiles and grey tiles of 16 open. The test expects the file to work on Linux, so a failure there would be noticed.

**Claims removed or softened:** orientation in PNG, CMYK in TIFF and animated APNG became known gaps. BMP is now claimed by variant. Each is justified and stated in the handoff. ICO and WBMP went from "the decoder accepts the content" to "not supported", which the handoff doesn't mention; the decoder still accepts them.

### The generator

- Standard library only, 82 files, 2.3 MB with the expected pixels, about 1 s.
- Pillow 13.0.0 read all 68 files that aren't RAW and got the expected pixels within the test's tolerance, with all frames, pages and delays. That includes the files that Glancelot can't show. The two files with a profile were converted with Little CMS: differences of 2 and 1.
- All PNG checksums are right.

### Other tests, time and rules

```
format_fixture_tests   Totals: 91 passed, 0 failed, 0 skipped, 0 blacklisted, 14724ms   (8 expected failures)
again, after the mutations were removed
format_fixture_tests   Totals: 91 passed, 0 failed, 0 skipped, 0 blacklisted, 12992ms
format_tests (TGA, RAW without preview)   Totals: 37 passed, 0 failed, 0 skipped, 0 blacklisted, 4490ms

$ python scripts/ci/test_check_capabilities.py
Ran 6 tests in 0.002s
OK
$ python scripts/ci/check_capabilities.py
docs/SUPPORTED-CAPABILITIES.md matches tests/format-fixtures.json: 42 variants.
```

- No fixed sleeps, and all waits have a deadline of 20 s or more.
- The changed files match the grant and the lead's extra grants.
- TGA and JPEG orientation rest on older tests, which do use the decoder process or the viewer's controller.

## Unverified

- **Hosted Windows and Linux on this head.** In run 51382940213, `guard` and `core (windows-2022)` passed; `viewer` and `linux-viewer` were still queued. On the earlier commit `53cef1b`, `linux-viewer` failed and `viewer` was cancelled. The handoff explains that failure with the unexpected pass that `ac6d4ad` fixes, but no Linux run confirms the fix yet. The packet needs both jobs green.
- The Docker build and the full gate.
- `AcceptanceTests::jpegOrientationApplied` was read, not run.
