# Qt patch review for 1.0

- **Date:** December 22, 2026; updated December 23, 2026
- **Reviewed:** Qt 6.8.3 as Glancelot ships it. First at commit `c434979`, now at `06180fa4`, integration batch 11 ([PR 98](https://github.com/dvortsis/glancelot/pull/98)). File and line numbers in our code are those of batch 11
- **Asked for by:** [`docs/decisions/2026-12-22-xmp-engine-and-qt-line.md`](../../decisions/2026-12-22-xmp-engine-and-qt-line.md)
- **How to repeat it:** "Dependency security review" in [`docs/RELEASING.md`](../../RELEASING.md)

This was a reading exercise. Advisories, upstream source and our own code were read. **Nothing was built, run or reproduced for this review.** "Not affected" means that the published trigger doesn't occur in our code, not that a test proved it. Where a test is named, it is one that the full gate ran.

## Result

192 entries were checked:

| Result | Entries |
| --- | --- |
| Not affected | 170 |
| Mitigated | 6 |
| Fixed | 16 |
| Needs a fix | 0 |
| Unknown | 0 |

"Fixed" means that the row was open in the first review and that a change in this repository has closed it.

**No row holds up 1.0 any more.** The first review left 16 rows open: 2 that needed a fix and 14 that were unknown. All 16 are closed, and the changes that closed them are on `main` already. **No fix depends on batch 11.** The line numbers do, and so does one sentence about CVE-2025-5992, marked below.

### How the 16 rows were closed

| Rows | Commits | What changed | Tests |
| --- | --- | --- | --- |
| 14 libtiff rows | `5385ea2d`, `b3b4e9f6`, `ad5160e2`, `8abfc7b2` | We build the `qtiff` plugin ourselves, with libtiff 4.7.2 in place of 4.7.0: `cmake/TiffPlugin.cmake`, with pinned checksums in `cmake/TiffSources.cmake` | `tests/tiff_plugin_tests.cpp`: `pluginComesFromTheBuild` shows that this plugin is the one in use, and `decoderChecksTheSampledSize` covers #753. The other 13 rows have no test of their own. Their proof is the pinned source, listed below |
| CVE-2025-5683 | `39c81dca`, `b3b4e9f6`, `8abfc7b2` | The ICNS plugin isn't shipped, and packaging stops if the plugin list differs: `cmake/ImagePlugins.cmake`, `CMakeLists.txt:377-384`, `Dockerfile:53-55` | `image_plugin_list` and `packaging_checks` (`tools/platform/test_packaging_checks.py`) |
| | `69d07b3d`, `405df822`, `46af3a2c` | The app names the format itself and never lets Qt choose a reader (`selectFormat`, `src/app/image_formats.hpp:119`). It uses its own image plugins even if `QT_PLUGIN_PATH` names others | `tests/own_plugins_tests.cpp` |
| CVE-2025-5992 | `69d07b3d` | Qt itself is unchanged. `keepHdrColorsInRange` (`src/app/hdr_color_range.hpp:11`) brings the colours of PQ and HLG pictures into range before each of the decoder's four conversions: `src/worker/main.cpp:99,128,218,264`. **Batch 11 only:** it adds a conversion for CMYK pictures (`inkToRgb`, `src/app/image_formats.hpp:278`) without that call. It needs none: these pictures have 8 bits per colour, and Qt reads the PQ or HLG mark only from RGB profiles | `testHdrColorsInRange` and `testOtherColorsUnchanged` in `tests/format_tests.cpp` (`42063c00`) |

These tests passed in the full gate of batch 9 on Windows and Linux: [`docs/verification/INTEGRATE-9`](../INTEGRATE-9). Batch 11 has its own gate.

Where libtiff 4.7.2 has each fix, in its `libtiff` folder. The 4.7.0 source in Qt's own archive lacks each of these fixes. Each place was compared with it:

| Row | File and line | What it does |
| --- | --- | --- |
| #753 | `tif_getimage.c:3242` | Refuses a picture smaller than its subsampling block |
| #79 | `tif_getimage.c:1196,1346` | Halves the largest width allowed for flipped pictures, so that the row skip can't overflow |
| #663 | `tif_dir.c:740-754` | Raises the count of custom values (line 754) only once the memory is there. 4.7.0 raises it before |
| #670 | `tif_fax3.c:305,313` | Gives up after a fixed number of bad line lengths or bad code words |
| #698 | `tif_lzw.c:733-736` | Remembers that the data ended early, so that the next read stops. 4.7.0 sets this mark only in other branches |
| #755 | `tif_dirinfo.c:649-651` | Resets the field count when an allocation fails |
| #777 | `tif_read.c:1545` | Refuses zero strips per image. The issue's second part concerns writing, which the app doesn't do; it is fixed in 4.7.2 too (ChangeLog) |
| #789 | `tif_pixarlog.c:183` and the lines like it | Adds the right neighbour for any number of samples |
| #792 | `tif_getimage.c:1750` | Computes the row skip as the other routines do |
| #854 | `tif_read.c:130` | Treats a failed read as an empty one |
| !897 | `tif_aux.c:149-183`, ChangeLog of June 16, 2026 | Overflow checks for sizes and offsets. The issue behind it, #846, is about the tool tiffcrop |
| Commit 2878ab05 | `tif_tile.c:57-90`, `tif_strip.c:59` | Overflow checks in `TIFFComputeTile` and `TIFFComputeStrip` |
| `DumpModeSeek` | `tif_dumpmode.c:100-115` | Refuses to seek past the data |
| `_TIFFCheckRealloc` | `tif_dirinfo.c:640-656,1256-1273` | Keeps the old array when it can't be enlarged |

**Recommendation: stay on Qt 6.8.3 for 1.0.** The open-source 6.8 releases after 6.8.3 (6.8.4 to 6.8.6) come as source only, so moving means building all of Qt for both platforms. Fixes marked 6.8.7 or later are available to open-source users only as separate patches, so the move would not end this review either.

## What we ship

| | Windows package | Linux image |
| --- | --- | --- |
| Source of the list | Read from the install rules (`CMakeLists.txt`, `scripts/build.ps1 -Package`) and the local Qt folder. No finished package was at hand to compare with | Read from the `Dockerfile`, which copies the whole Qt folder except for two image plugins. The image was not opened |
| Qt packages | qtbase, qtdeclarative, qtshadertools, qtimageformats | The same, plus Qt's ICU archive |
| Image plugins | gif, ico, jpeg, tga, tiff, wbmp, webp. The install step stops if the list differs (`cmake/ImagePlugins.cmake`) | The same seven, with the same check in the image build |
| TIFF plugin | Our own build of Qt's 6.8.3 plugin with libtiff 4.7.2 and Qt's zlib | The same, with Ubuntu's zlib |
| Formats the decoder accepts | Named from the first bytes of the file: `src/app/image_formats.hpp:24,119` | The same |
| Shipped but never loaded | None known | The SQL, XML and VNC parts of Qt, among others |

Library versions come from the Qt component lists (SBOM) in the local Windows Qt: libpng 1.6.47, libjpeg-turbo 3.1.0, zlib 1.3.1, FreeType 2.13.3, HarfBuzz 10.4.0, PCRE2 10.45, SQLite 3.49.1 and libwebp 1.5.0. libtiff is 4.7.2, from our own build. The JPEG plugin's own version text says 3.0.3. That text is out of date in Qt's source, whose component record says 3.1.0.

ICU is only in the Linux image. Its library files are version 73 (`docs/verification/platform-01/linux-dependencies.json:127`). The minor version is unknown.

## Shared reasons

- **R1, XML limits.** Photo metadata is untrusted. Before Qt's reader sees it, `xmpWithinLimits` (`src/app/metadata_parser.cpp:499`) refuses document type definitions and counts attributes and namespaces against the caps in `src/app/metadata_payload.hpp:19-23`: 1,024 attributes per element and 16,384 in all, 128 namespaces per element and 1,024 in all. `src/app/xmp_engine.cpp` has a second XML reader, which only tests and the fuzz target link today. Read the XML rows again when C1B links it into the app.
- **R2, plain text.** Text in `ui` is shown as plain text, so markup in a file name or in metadata is never read as rich text or Markdown. `tests/literal_text_ui_tests.cpp` guards this. New text without `Text.PlainText` would reopen these rows.
- **R3, no network.** The app makes no connections. The QML engine gets a network manager that refuses every request, and remote addresses are blocked: `src/app/offline_engine.hpp:20-48`. No other code in `app`, `src` or `include` uses Qt Network.
- **R4, fonts.** The app loads only its own Geist fonts, from its resources (`app/main.cpp:214`). It never loads a font from a photo folder. Fonts installed on the system can still be used, and we treat those as trusted.
- **R5, JPEG.** Qt's [JPEG reader](https://github.com/qt/qtbase/blob/v6.8.3/src/plugins/imageformats/jpeg/qjpeghandler.cpp) reads whole rows with the standard libjpeg calls. It never skips rows, crops, enlarges or reduces colours. It turns off smooth upsampling only below quality 50, and we never set a quality.
- **R6, fixed patterns.** The app's only regular expressions are two constants: `app/startup_intent.cpp:110` and `src/app/copy_move_service.cpp:423`. Neither has the constructs that these issues need. We also ship 64-bit builds only, and several of the issues are 32-bit only.

## Every advisory

### Qt modules that we ship

"First fixed" is the 6.8 release, where there is one. Severity is the CVSS score in the CVE record (4.0 unless noted). Qt's own advisory page gives no severity.

| Identifier | Module | Severity | First fixed | Result | Why |
| --- | --- | --- | --- | --- | --- |
| [CVE-2026-16762](https://www.cve.org/CVERecord?id=CVE-2026-16762) | Qt Core, XML reader | 8.7 High | 6.8.9 | Mitigated | R1 |
| [CVE-2026-131915](https://www.cve.org/CVERecord?id=CVE-2026-131915) | Qt Core, XML reader | 2.0 Low | 6.8.10 | Not affected | Needs a reader that is reused. Each packet gets a new one: `src/app/metadata_parser.cpp:669` |
| [CVE-2026-78253](https://www.cve.org/CVERecord?id=CVE-2026-78253) | Qt Core, XML reader | 2.3 Low | 6.8.9 | Not affected | Needs `IncludeChildElements`, which we never pass: `src/app/metadata_parser.cpp:625` |
| [CVE-2026-107157](https://www.cve.org/CVERecord?id=CVE-2026-107157) | Qt Core, CBOR | 2.0 Low | 6.8.9 | Not affected | No CBOR use in `app`, `src`, `include` or `ui` |
| [CVE-2026-105924](https://www.cve.org/CVERecord?id=CVE-2026-105924) | Qt Core, CBOR | 4.3 Medium | 6.8.10 | Not affected | No CBOR use, as above |
| [CVE-2025-5455](https://www.cve.org/CVERecord?id=CVE-2025-5455) | Qt Core, `data:` URLs | 8.4 High | 6.8.4 | Mitigated | R2 and R3: no document text and no network reply reaches that function |
| [CVE-2025-5992](https://www.cve.org/CVERecord?id=CVE-2025-5992) | Qt GUI, colour profiles | 2.3 Low | 6.8.4 | Fixed | Our code keeps HDR colours in range before Qt converts them: `src/app/hdr_color_range.hpp:11` |
| [CVE-2025-5683](https://www.cve.org/CVERecord?id=CVE-2025-5683) | Qt GUI, ICNS plugin (qtimageformats) | 5.1 Medium | 6.8.5 | Fixed | The plugin isn't shipped: `cmake/ImagePlugins.cmake` |
| [CVE-2026-124650](https://www.cve.org/CVERecord?id=CVE-2026-124650) | Qt GUI, colour fonts | 4.0 Medium | 6.8.10 | Not affected | R4 |
| [CVE-2025-12385](https://www.cve.org/CVERecord?id=CVE-2025-12385) | Qt Quick, rich text | 8.7 High | 6.8.6 | Mitigated | R2 |
| [CVE-2025-3512](https://www.cve.org/CVERecord?id=CVE-2025-3512) | Qt GUI, Markdown | 4.8 Medium | 6.8.4 | Not affected | No Markdown text: R2 |
| [CVE-2026-123706](https://www.cve.org/CVERecord?id=CVE-2026-123706) | Qt Quick Shapes | 1.7 Low | 6.8.10 | Not affected | Our only shapes are the icon paths written in `ui/UiIcon.qml:61-67`. The issue also needs a GPU without 32-bit indices |
| [CVE-2026-79616](https://www.cve.org/CVERecord?id=CVE-2026-79616) | Qt Quick, SVG path strings | 0.6 Low | 6.8.9 | Not affected | Needs an untrusted path. `ui/UiIcon.qml:67` uses constants, and the one `Canvas`, `ui/AnimationBar.qml:50`, sets no path string |
| [CVE-2026-105923](https://www.cve.org/CVERecord?id=CVE-2026-105923) | Qt Quick VectorImage | 4.0 Medium | 6.8.9 | Not affected | `VectorImage` is not used in `ui`, and the paths in `ui/UiIcon.qml:67` are constants |
| [CVE-2025-14576](https://www.cve.org/CVERecord?id=CVE-2025-14576) | Qt Quick VectorImage | 7.4 High | 6.8.7 | Not affected | `VectorImage` is not used in `ui` |
| [CVE-2026-105943](https://download.qt.io/archive/qt/6.8/) | Qt Network, NTLM | Not published | Patch only | Not affected | R3. The patch exists, but the advisory page and the CVE list have no entry |
| [CVE-2026-105946](https://www.cve.org/CVERecord?id=CVE-2026-105946) | Qt Network, NTLM | 5.3 Medium | 6.8.10 | Not affected | R3 |
| [CVE-2026-116337](https://www.cve.org/CVERecord?id=CVE-2026-116337) | Qt Network, HTTP | 0.6 Low | 6.8.10 | Not affected | R3 |
| [CVE-2026-96432](https://www.cve.org/CVERecord?id=CVE-2026-96432) | Qt Network, HTTP/2 | 2.1 Low | 6.8.10 | Not affected | R3 |
| [CVE-2026-76151](https://www.cve.org/CVERecord?id=CVE-2026-76151) | Qt Network, HTTP | 4.6 Medium | 6.8.9 | Not affected | R3 |
| [CVE-2026-95620](https://www.cve.org/CVERecord?id=CVE-2026-95620) | Qt Network, HTTP/2 | 2.1 Low | 6.11.3 | Not affected | 6.9.0 and later only |
| [CVE-2025-5991](https://www.cve.org/CVERecord?id=CVE-2025-5991) | Qt Network, HTTP/2 | 2.1 Low | 6.9.1 | Not affected | 6.9.0 only |
| [CVE-2025-14575](https://www.cve.org/CVERecord?id=CVE-2025-14575) | Qt Network, OpenSSL | 1.8 Low | 6.8.4 | Not affected | R3 |
| [CVE-2025-6338](https://www.cve.org/CVERecord?id=CVE-2025-6338) | Qt Network, Schannel | 9.2 Critical | 6.8.4 | Not affected | R3: the app opens no TLS connection |
| [CVE-2026-82292](https://www.cve.org/CVERecord?id=CVE-2026-82292) | Qt XML, QDom | 1.9 Low | 6.8.9 | Not affected | The app does not link or use Qt XML |
| [CVE-2026-19248](https://www.cve.org/CVERecord?id=CVE-2026-19248) | Qt XML, QDom | 7.1 High | 6.8.9 | Not affected | As above |
| [CVE-2026-15037](https://www.cve.org/CVERecord?id=CVE-2026-15037) | Qt XML, QDom | 2.9 Low | 6.12.0 | Not affected | As above. No 6.8 patch is listed |
| [CVE-2026-79680](https://www.cve.org/CVERecord?id=CVE-2026-79680) | Qt VNC platform plugin | 4.5 Medium | 6.8.9 | Not affected | Never loaded: the image sets `QT_QPA_PLATFORM=xcb` and serves its desktop with TigerVNC (`Dockerfile`) |

### Qt modules that we don't ship

Neither the `Dockerfile` nor `BUILDING.md` installs these modules.

| Identifier | Module | Severity | First fixed | Result | Why |
| --- | --- | --- | --- | --- | --- |
| [CVE-2026-101201](https://www.cve.org/CVERecord?id=CVE-2026-101201) | Qt5Compat, binary JSON | 4.3 Medium | 6.8.9 | Not affected | Module not shipped. The advisory says "JSON document parsing", but both patches change only `QBinaryJson` in Qt5Compat |
| [CVE-2026-107590](https://www.cve.org/CVERecord?id=CVE-2026-107590) | Qt5Compat | 1.9 Low | 6.8.9 | Not affected | Module not shipped |
| [CVE-2026-107479](https://www.cve.org/CVERecord?id=CVE-2026-107479) | Qt5Compat | 1.7 Low | 6.8.9 | Not affected | Module not shipped |
| [CVE-2026-107472](https://www.cve.org/CVERecord?id=CVE-2026-107472) | Qt5Compat | 4.3 Medium | 6.8.9 | Not affected | Module not shipped |
| [CVE-2026-105925](https://www.cve.org/CVERecord?id=CVE-2026-105925) | Qt5Compat | 8.2 High | 6.8.10 | Not affected | Module not shipped |
| [CVE-2026-103645](https://www.cve.org/CVERecord?id=CVE-2026-103645) | Qt5Compat | 1.1 Low | 6.8.9 | Not affected | Module not shipped |
| [CVE-2026-100140](https://www.cve.org/CVERecord?id=CVE-2026-100140) | Qt5Compat | 1.9 Low | 6.8.10 | Not affected | Module not shipped |
| [CVE-2026-97845](https://www.cve.org/CVERecord?id=CVE-2026-97845) | Qt5Compat | 4.3 Medium | 6.8.10 | Not affected | Module not shipped |
| [CVE-2026-9499](https://www.cve.org/CVERecord?id=CVE-2026-9499) | Qt5Compat | 6.3 Medium | 6.8.8 | Not affected | Module not shipped |
| [CVE-2026-95611](https://www.cve.org/CVERecord?id=CVE-2026-95611) | Qt SVG | 1.7 Low | 6.11.3 | Not affected | Module not shipped |
| [CVE-2026-8168](https://www.cve.org/CVERecord?id=CVE-2026-8168) | Qt SVG | 7.1 High | 6.8.9 | Not affected | Module not shipped |
| [CVE-2026-6210](https://www.cve.org/CVERecord?id=CVE-2026-6210) | Qt SVG | 8.7 High | 6.8.8 | Not affected | Module not shipped |
| [CVE-2025-10728](https://www.cve.org/CVERecord?id=CVE-2025-10728) | Qt SVG | 9.4 Critical | 6.8.5 | Not affected | Module not shipped |
| [CVE-2025-10729](https://www.cve.org/CVERecord?id=CVE-2025-10729) | Qt SVG | 9.4 Critical | 6.8.5 | Not affected | Module not shipped |
| [CVE-2026-114366](https://www.cve.org/CVERecord?id=CVE-2026-114366) | Qt WebSockets | 2.3 Low | 6.8.10 | Not affected | Module not shipped |
| [CVE-2026-114369](https://www.cve.org/CVERecord?id=CVE-2026-114369) | Qt WebSockets | 2.7 Low | 6.8.10 | Not affected | Module not shipped |
| [CVE-2026-105939](https://www.cve.org/CVERecord?id=CVE-2026-105939) | Qt WebSockets | 2.7 Low | 6.8.10 | Not affected | Module not shipped |
| [CVE-2026-111487](https://www.cve.org/CVERecord?id=CVE-2026-111487) | Qt 3D | 4.3 Medium | 6.8.10 | Not affected | Module not shipped |
| [CVE-2026-103653](https://www.cve.org/CVERecord?id=CVE-2026-103653) | Qt CoAP | 6.7 Medium | 6.8.9 | Not affected | Module not shipped |
| [CVE-2026-107457](https://www.cve.org/CVERecord?id=CVE-2026-107457) | Qt MQTT | 2.3 Low | 6.8.9 | Not affected | Module not shipped |
| [CVE-2026-120973](https://www.cve.org/CVERecord?id=CVE-2026-120973) | Qt NFC | 5.7 Medium | 6.8.10 | Not affected | Module not shipped |
| [CVE-2026-13326](https://www.cve.org/CVERecord?id=CVE-2026-13326) | Qt NFC | 6.9 Medium | 6.8.9 | Not affected | Module not shipped |
| [CVE-2026-110944](https://www.cve.org/CVERecord?id=CVE-2026-110944) | Qt HTTP Server | 2.7 Low | 6.11.3 | Not affected | Module not shipped |
| [CVE-2026-118968](https://www.cve.org/CVERecord?id=CVE-2026-118968) | Qt Multimedia | 1.0 Low | 6.12.1 | Not affected | Module not shipped; 6.11.0 and later only |
| [CVE-2026-124750](https://www.cve.org/CVERecord?id=CVE-2026-124750) | Qt WebEngine | 4.3 Medium | 6.8.10 | Not affected | Module not shipped; of 6.8, only 6.8.8 and 6.8.9. The fixed version is from Qt's advisory page; the linked CVE record names none |

### libtiff 4.7.2 (in the qtiff plugin)

The first review read version 4.7.0. We now ship 4.7.2, so every row with 4.7.1 or 4.7.2 under "First fixed" is also fixed by the version, according to its release notes. The older reasons still hold too. The plugin is Qt's 6.8.3 source with the changes listed in `cmake/TiffPlugin.cmake` (from batch 11 on). Our build compiles the same codecs as Qt's: no JPEG and no OJPEG. Items without an issue number link to the commit, the merge request or the release notes. Leak, build and wrong-output fixes with no memory error are left out, except #798.

| Identifier | Module | Severity | First fixed | Result | Why |
| --- | --- | --- | --- | --- | --- |
| [libtiff #753](https://gitlab.com/libtiff/libtiff/-/issues/753) | libtiff (qtimageformats) | None given | 4.7.2 | Fixed | We ship 4.7.2, and `decoderChecksTheSampledSize` tests it |
| [libtiff #79](https://gitlab.com/libtiff/libtiff/-/issues/79) | libtiff (qtimageformats) | None given | 4.7.1 | Fixed | We ship 4.7.2 |
| [libtiff #663](https://gitlab.com/libtiff/libtiff/-/issues/663) | libtiff (qtimageformats) | None given | 4.7.1 | Fixed | We ship 4.7.2 |
| [libtiff #670](https://gitlab.com/libtiff/libtiff/-/issues/670) | libtiff (qtimageformats) | None given | 4.7.1 | Fixed | We ship 4.7.2 |
| [libtiff #698](https://gitlab.com/libtiff/libtiff/-/issues/698) | libtiff (qtimageformats) | None given | 4.7.1 | Fixed | We ship 4.7.2 |
| [libtiff #755](https://gitlab.com/libtiff/libtiff/-/issues/755) | libtiff (qtimageformats) | None given | 4.7.2 | Fixed | We ship 4.7.2 |
| [libtiff #777](https://gitlab.com/libtiff/libtiff/-/issues/777) | libtiff (qtimageformats) | None given | 4.7.2 | Fixed | We ship 4.7.2 |
| [libtiff #789](https://gitlab.com/libtiff/libtiff/-/issues/789) | libtiff (qtimageformats) | None given | 4.7.2 | Fixed | We ship 4.7.2 |
| [libtiff #792](https://gitlab.com/libtiff/libtiff/-/issues/792) | libtiff (qtimageformats) | None given | 4.7.2 | Fixed | We ship 4.7.2 |
| [libtiff #854](https://gitlab.com/libtiff/libtiff/-/issues/854) | libtiff (qtimageformats) | None given | 4.7.2 | Fixed | We ship 4.7.2 |
| [libtiff merge request !897](https://gitlab.com/libtiff/libtiff/-/merge_requests/897) | libtiff (qtimageformats) | None given | 4.7.2 | Fixed | We ship 4.7.2. The first review called this issue #897 by mistake |
| [Commit 2878ab05](https://gitlab.com/libtiff/libtiff/-/commit/2878ab05) | libtiff (qtimageformats) | None given | 4.7.2 | Fixed | We ship 4.7.2 |
| [`DumpModeSeek`](https://libtiff.gitlab.io/libtiff/releases/v4.7.2.html) | libtiff (qtimageformats) | None given | 4.7.2 | Fixed | We ship 4.7.2 |
| [`_TIFFCheckRealloc`](https://libtiff.gitlab.io/libtiff/releases/v4.7.2.html) | libtiff (qtimageformats) | None given | 4.7.2 | Fixed | We ship 4.7.2 |
| [Commit 47d2f81e](https://gitlab.com/libtiff/libtiff/-/commit/47d2f81e) | libtiff | None given | 4.7.2 | Not affected | Only for files opened in libtiff's `O` mode. Qt opens with `rh`: [`qtiffhandler.cpp:293,1155`](https://github.com/qt/qtimageformats/blob/v6.8.3/src/plugins/imageformats/tiff/qtiffhandler.cpp) |
| [Commit 9b97b2ac](https://gitlab.com/libtiff/libtiff/-/commit/9b97b2ac) | libtiff | None given | 4.7.2 | Not affected | Only for files opened in libtiff's `O` mode. Qt opens with `rh`: [`qtiffhandler.cpp:293,1155`](https://github.com/qt/qtimageformats/blob/v6.8.3/src/plugins/imageformats/tiff/qtiffhandler.cpp) |
| [libtiff #764](https://gitlab.com/libtiff/libtiff/-/issues/764) | libtiff | None given | Not in a release | Not affected | Upstream marks the fix as for its development branch only |
| [`ChopUpSingleUncompressedStrip`](https://libtiff.gitlab.io/libtiff/releases/v4.7.2.html) | libtiff | None given | 4.7.2 | Mitigated | The allocation limit caps the memory, and we ship 4.7.2 |
| [`_TIFFPartialReadStripArray`](https://libtiff.gitlab.io/libtiff/releases/v4.7.2.html), [`TIFFAdvanceDirectory`](https://libtiff.gitlab.io/libtiff/releases/v4.7.2.html) | libtiff | None given | 4.7.2 | Not affected | 32-bit builds only. We ship 64-bit builds |
| [libtiff #699](https://gitlab.com/libtiff/libtiff/-/issues/699) | libtiff | None given | 4.7.1 | Not affected | Only for builds without `HAVE_IEEEFP`, which Qt's build defines |
| [PixarLog ABGR checks](https://libtiff.gitlab.io/libtiff/releases/v4.7.2.html) | libtiff | None given | 4.7.2 | Not affected | Same pixel format as #824 |
| [libtiff #5](https://gitlab.com/libtiff/libtiff/-/issues/5) | libtiff, writing | None given | 4.7.1 | Not affected | The app writes no TIFF |
| [libtiff #26](https://gitlab.com/libtiff/libtiff/-/issues/26) | libtiff, writing | None given | 4.7.1 | Not affected | The app writes no TIFF |
| [libtiff #648](https://gitlab.com/libtiff/libtiff/-/issues/648) | libtiff, writing | None given | 4.7.1 | Not affected | The app writes no TIFF |
| [libtiff #711](https://gitlab.com/libtiff/libtiff/-/issues/711) | libtiff, writing | None given | 4.7.1 | Not affected | The app writes no TIFF |
| [libtiff #749](https://gitlab.com/libtiff/libtiff/-/issues/749) | libtiff, writing | None given | 4.7.2 | Not affected | The app writes no TIFF |
| [`TIFFAppendToStrip`](https://libtiff.gitlab.io/libtiff/releases/v4.7.2.html), [`TIFFGrowStrips`](https://libtiff.gitlab.io/libtiff/releases/v4.7.2.html), [`_TIFFReserveLargeEnoughWriteBuffer`](https://libtiff.gitlab.io/libtiff/releases/v4.7.2.html), [`tif_dirwrite.c`](https://libtiff.gitlab.io/libtiff/releases/v4.7.2.html) | libtiff, writing | None given | 4.7.2 | Not affected | The app writes no TIFF |
| [libtiff #714](https://gitlab.com/libtiff/libtiff/-/issues/714) | libtiff, JPEG writing | None given | 4.7.1 | Not affected | Not compiled into the plugin |
| [libtiff #717](https://gitlab.com/libtiff/libtiff/-/issues/717) | libtiff, JPEG | None given | 4.7.1 | Not affected | Not compiled into the plugin |
| [tif_jpeg precision check](https://libtiff.gitlab.io/libtiff/releases/v4.7.2.html), [OJPEG endless loop](https://libtiff.gitlab.io/libtiff/releases/v4.7.2.html) | libtiff, JPEG and OJPEG | None given | 4.7.2 | Not affected | Not compiled into the plugin |
| Other fixes to tools in the [4.7.1](https://libtiff.gitlab.io/libtiff/releases/v4.7.1.html) and [4.7.2](https://libtiff.gitlab.io/libtiff/releases/v4.7.2.html) notes | libtiff, tools | None given | 4.7.1, 4.7.2 | Not affected | Command-line tool, not shipped |
| [CVE-2026-4775](https://www.cve.org/CVERecord?id=CVE-2026-4775), [libtiff #787](https://gitlab.com/libtiff/libtiff/-/issues/787) | libtiff | 7.8 High | 4.7.2 | Not affected | Needs an image far larger than the 256 MiB allocation limit lets through |
| [libtiff #830](https://gitlab.com/libtiff/libtiff/-/issues/830) | libtiff | None given | 4.7.2 | Not affected | Needs an image or a tile so wide that the allocation limit refuses the image or the tile's buffer |
| [libtiff #808](https://gitlab.com/libtiff/libtiff/-/issues/808) | libtiff | None given | 4.7.2 | Not affected | As for #830 |
| [libtiff #797](https://gitlab.com/libtiff/libtiff/-/issues/797) | libtiff | None given | 4.7.2 | Not affected | Needs a working buffer that the allocation limit refuses |
| [CVE-2026-12912](https://www.cve.org/CVERecord?id=CVE-2026-12912), [libtiff #824](https://gitlab.com/libtiff/libtiff/-/issues/824) | libtiff | 7.3 High | 4.7.2 | Not affected | The program has to choose a pixel format that Qt never chooses |
| [CVE-2025-9900](https://www.cve.org/CVERecord?id=CVE-2025-9900), [libtiff #704](https://gitlab.com/libtiff/libtiff/-/issues/704) | libtiff | 8.8 High | 4.7.1 | Not affected | Needs an output height that differs from the file's. Qt passes the file's own size |
| [Commit 68169402](https://gitlab.com/libtiff/libtiff/-/commit/68169402) | libtiff | None given | 4.7.1 | Not affected | Needs offsets or an output size that Qt never passes |
| [libtiff #805](https://gitlab.com/libtiff/libtiff/-/issues/805) | libtiff | None given | 4.7.2 | Not affected | Raw YCbCr decoding with a sample count that this reading path refuses |
| [libtiff #798](https://gitlab.com/libtiff/libtiff/-/issues/798) | libtiff | None given | 4.7.2 | Not affected | Wrong pixels, no memory error |
| [CVE-2026-36849](https://www.cve.org/CVERecord?id=CVE-2026-36849), [libtiff #781](https://gitlab.com/libtiff/libtiff/-/issues/781) | libtiff | Not published | 4.7.2 | Mitigated | The allocation limit caps the memory, and we ship 4.7.2 |
| [libtiff #831](https://gitlab.com/libtiff/libtiff/-/issues/831) | libtiff | None given | 4.7.2 | Mitigated | The allocation limit caps the memory, and we ship 4.7.2 |
| [libtiff #796](https://gitlab.com/libtiff/libtiff/-/issues/796) | libtiff, OJPEG | None given | 4.7.2 | Not affected | Not compiled into the plugin |
| [libtiff #826](https://gitlab.com/libtiff/libtiff/-/issues/826) | libtiff, JPEG | None given | 4.7.2 | Not affected | Not compiled into the plugin |
| [libtiff #892](https://gitlab.com/libtiff/libtiff/-/issues/892) | libtiff, JPEG | None given | 4.7.2 | Not affected | Not compiled into the plugin |
| [libtiff #782](https://gitlab.com/libtiff/libtiff/-/issues/782) | libtiff, directory printing | None given | 4.7.2 | Not affected | Qt never prints a directory |
| [libtiff #784](https://gitlab.com/libtiff/libtiff/-/issues/784) | libtiff, tiffcrop | None given | 4.7.2 | Not affected | Command-line tool, not shipped |
| [libtiff #788](https://gitlab.com/libtiff/libtiff/-/issues/788) | libtiff, writing | None given | 4.7.2 | Not affected | The app writes no TIFF |
| [libtiff #850](https://gitlab.com/libtiff/libtiff/-/issues/850) | libtiff, writing | None given | 4.7.2 | Not affected | The app writes no TIFF |
| [CVE-2026-52490](https://www.cve.org/CVERecord?id=CVE-2026-52490) | libtiff, tiffcrop | 9.8 Critical (3.1) | Not stated | Not affected | Command-line tool, not shipped |
| [CVE-2026-52491](https://www.cve.org/CVERecord?id=CVE-2026-52491) | libtiff, thumbnail | 8.4 High (3.1) | Not stated | Not affected | Command-line tool, not shipped |
| [CVE-2026-52492](https://www.cve.org/CVERecord?id=CVE-2026-52492) | libtiff, rgb2ycbcr | 7.8 High (3.1) | Not stated | Not affected | Command-line tool, not shipped |
| [CVE-2026-18495](https://www.cve.org/CVERecord?id=CVE-2026-18495) | libtiff, tiff2pdf | 6.1 Medium (3.1) | Not stated | Not affected | Command-line tool, not shipped |
| [CVE-2025-61143](https://www.cve.org/CVERecord?id=CVE-2025-61143) | libtiff, command-line tool, per Debian | 5.5 Medium (3.1) | 4.7.1 | Not affected | We ship 4.7.2. The CVE record names a file of the library, Debian a crash of a tool |
| [CVE-2025-61144](https://www.cve.org/CVERecord?id=CVE-2025-61144) | libtiff, command-line tool, per Debian | 9.8 Critical (3.1) | 4.7.1 | Not affected | Command-line tool, not shipped |
| [CVE-2025-61145](https://www.cve.org/CVERecord?id=CVE-2025-61145) | libtiff, tiffcrop | 5.5 Medium (3.1) | Not stated | Not affected | Command-line tool, not shipped |
| [CVE-2025-8176](https://www.cve.org/CVERecord?id=CVE-2025-8176) | libtiff, tiffmedian | 4.8 Medium | Not stated | Not affected | Command-line tool, not shipped |
| [CVE-2025-8177](https://www.cve.org/CVERecord?id=CVE-2025-8177) | libtiff, thumbnail | 4.8 Medium | Not stated | Not affected | Command-line tool, not shipped |
| [CVE-2025-8534](https://www.cve.org/CVERecord?id=CVE-2025-8534) | libtiff, tiff2ps | 2.0 Low | Not stated | Not affected | Command-line tool, not shipped |
| [CVE-2025-8851](https://www.cve.org/CVERecord?id=CVE-2025-8851) | libtiff, tiffcrop | 4.8 Medium | Not stated | Not affected | Command-line tool, not shipped |
| [CVE-2025-8961](https://www.cve.org/CVERecord?id=CVE-2025-8961) | libtiff, tiffcrop | 4.8 Medium | Not stated | Not affected | Command-line tool, not shipped |
| [CVE-2025-9165](https://www.cve.org/CVERecord?id=CVE-2025-9165) | libtiff, tiffcmp | 2.0 Low | Not stated | Not affected | Command-line tool, not shipped |

### libpng 1.6.47 (inside Qt GUI)

Qt's reader is [`qpnghandler.cpp`](https://github.com/qt/qtbase/blob/v6.8.3/src/gui/image/qpnghandler.cpp): `png_read_info`, `png_read_image`, `png_read_end`. Scores are CVSS 3.1 unless noted.

| Identifier | Module | Severity | First fixed | Result | Why |
| --- | --- | --- | --- | --- | --- |
| [CVE-2026-46675](https://www.cve.org/CVERecord?id=CVE-2026-46675) | libpng | 5.9 Medium | 1.6.59 | Not affected | Needs `png_read_end` before any row is read. Qt reads the rows first. [Advisory](https://github.com/pnggroup/libpng/security/advisories/GHSA-qvg3-h654-xq3j) |
| [CVE-2026-33416](https://www.cve.org/CVERecord?id=CVE-2026-33416) | libpng | 7.5 High | 1.6.56 | Not affected | Needs a program that sets or frees the palette or transparency again while reading. [Advisory](https://github.com/pnggroup/libpng/security/advisories/GHSA-m4pc-p4q3-4c7j) |
| [CVE-2026-34757](https://www.cve.org/CVERecord?id=CVE-2026-34757) | libpng | 5.1 Medium | 1.6.57 | Not affected | Needs a getter's result passed back to its setter. [Advisory](https://github.com/pnggroup/libpng/security/advisories/GHSA-6fr7-g8h7-v645) |
| [CVE-2026-33636](https://www.cve.org/CVERecord?id=CVE-2026-33636) | libpng, ARM NEON | 7.6 High | 1.6.56 | Not affected | ARM only. We ship x86-64 |
| [CVE-2026-25646](https://www.cve.org/CVERecord?id=CVE-2026-25646) | libpng, quantize | 8.3 High (4.0) | 1.6.55 | Not affected | Qt never calls `png_set_quantize` |
| [CVE-2025-64505](https://www.cve.org/CVERecord?id=CVE-2025-64505) | libpng, quantize | 6.1 Medium | 1.6.51 | Not affected | Qt never calls `png_set_quantize` |
| [CVE-2025-64506](https://www.cve.org/CVERecord?id=CVE-2025-64506) | libpng, simplified API | 6.1 Medium | 1.6.51 | Not affected | Simplified API, which Qt's PNG reader doesn't use |
| [CVE-2025-64720](https://www.cve.org/CVERecord?id=CVE-2025-64720) | libpng, simplified API | 7.1 High | 1.6.51 | Not affected | Simplified API, which Qt's PNG reader doesn't use |
| [CVE-2025-65018](https://www.cve.org/CVERecord?id=CVE-2025-65018) | libpng, simplified API | 7.1 High | 1.6.51 | Not affected | Simplified API, which Qt's PNG reader doesn't use |
| [CVE-2025-66293](https://www.cve.org/CVERecord?id=CVE-2025-66293) | libpng, simplified API | 7.1 High | 1.6.52 | Not affected | Simplified API, which Qt's PNG reader doesn't use |
| [CVE-2026-22695](https://www.cve.org/CVERecord?id=CVE-2026-22695) | libpng, simplified API | 6.1 Medium | 1.6.54 | Not affected | Simplified API, which Qt's PNG reader doesn't use; 1.6.51 to 1.6.53 only |
| [CVE-2026-22801](https://www.cve.org/CVERecord?id=CVE-2026-22801) | libpng, simplified API | 6.8 Medium | 1.6.54 | Not affected | Simplified API, which Qt's PNG reader doesn't use |
| [CVE-2026-40930](https://github.com/pnggroup/libpng/security/advisories/GHSA-c4v6-gxrq-6g2x) | libpng, APNG | 5.4 Medium | Not stated | Not affected | Only the 1.8 development branch and copies with the APNG patch |
| [CVE-2026-3713](https://www.cve.org/CVERecord?id=CVE-2026-3713) | libpng, `pnm2png` tool | 4.8 Medium (4.0) | Not stated | Not affected | Contributed tool, not built or shipped |
| [CVE-2025-28162](https://www.cve.org/CVERecord?id=CVE-2025-28162), [CVE-2025-28164](https://www.cve.org/CVERecord?id=CVE-2025-28164) | libpng | 5.5 Medium | Not stated | Not affected | 1.6.43 to 1.6.46 only |

### Other bundled libraries

libjpeg-turbo and most HarfBuzz and PCRE2 entries have no CVE number. Scores are CVSS 3.1 unless noted; a word alone is the project's own rating.

| Identifier | Module | Severity | First fixed | Result | Why |
| --- | --- | --- | --- | --- | --- |
| [CVE-2026-27171](https://www.cve.org/CVERecord?id=CVE-2026-27171) | zlib 1.3.1 | 2.9 Low | 1.3.2 | Not affected | `crc32_combine64`. Not called by our code, and Qt's PNG and TIFF readers only inflate |
| [CVE-2026-85091](https://www.cve.org/CVERecord?id=CVE-2026-85091) | zlib 1.3.1 | 8.3 High (4.0) | 1.4 | Not affected | `gzwrite`. Not called by our code, and Qt's PNG and TIFF readers only inflate |
| [CVE-2026-4738](https://www.cve.org/CVERecord?id=CVE-2026-4738) | zlib contrib, infback9 | 9.4 Critical (4.0) | Not stated | Not affected | Contributed code in GDAL's copy. Not part of the zlib library |
| [CVE-2026-22184](https://www.cve.org/CVERecord?id=CVE-2026-22184) | zlib contrib, untgz | 4.6 Medium (4.0) | 1.3.2 | Not affected | Demonstration tool, not shipped |
| [3.1.x and 3.2.x change log](https://github.com/libjpeg-turbo/libjpeg-turbo/blob/main/ChangeLog.md): `jpeg_skip_scanlines` | libjpeg-turbo 3.1.0 | None given | 3.1.2 | Not affected | R5 |
| [3.1.x and 3.2.x change log](https://github.com/libjpeg-turbo/libjpeg-turbo/blob/main/ChangeLog.md): size checks in TurboJPEG and Java | libjpeg-turbo 3.1.0 | None given | 3.1.3, 3.1.4 | Not affected | R5 |
| [3.1.x and 3.2.x change log](https://github.com/libjpeg-turbo/libjpeg-turbo/blob/main/ChangeLog.md): `jpeg_crop_scanline` and tools | libjpeg-turbo 3.1.0 | None given | 3.2.0 | Not affected | R5 |
| [3.1.x and 3.2.x change log](https://github.com/libjpeg-turbo/libjpeg-turbo/blob/main/ChangeLog.md): merged upsampling with cropping | libjpeg-turbo 3.1.0 | None given | 3.2.1 | Not affected | R5 |
| [3.1.x and 3.2.x change log](https://github.com/libjpeg-turbo/libjpeg-turbo/blob/main/ChangeLog.md): merged upsampling with enlargement, two-pass colour reduction | libjpeg-turbo 3.1.0 | None given | 3.2.2 | Not affected | R5 |
| [3.1.x and 3.2.x change log](https://github.com/libjpeg-turbo/libjpeg-turbo/blob/main/ChangeLog.md): RGB565 output, one-pass colour reduction with 12 bits | libjpeg-turbo 3.1.0 | None given | 3.2.1 | Not affected | R5. Qt never asks for RGB565 either |
| [CVE-2026-75466](https://www.cve.org/CVERecord?id=CVE-2026-75466) | libjpeg-turbo, TurboJPEG PNG loader | 6.5 Medium | 3.2.1 | Not affected | Qt uses the libjpeg interface, not TurboJPEG |
| None found | libwebp 1.5.0 (qtimageformats) |  |  | No advisory found | No security fix in the [release notes](https://github.com/webmproject/libwebp/blob/main/NEWS) up to 1.6.0, and none on [Debian's page](https://security-tracker.debian.org/tracker/source-package/libwebp) after 2023 |
| [CVE-2026-49919](https://www.cve.org/CVERecord?id=CVE-2026-49919) | FreeType 2.13.3 | 7.8 High | 2.14.2 | Not affected | R4 |
| [CVE-2026-23865](https://www.cve.org/CVERecord?id=CVE-2026-23865) | FreeType 2.13.3 | 5.3 Medium | 2.14.2 | Not affected | R4 |
| [CVE-2026-95512](https://www.cve.org/CVERecord?id=CVE-2026-95512) | FreeType 2.13.3 | 5.5 Medium | 2.15.0 | Not affected | R4 |
| [CVE-2026-50811](https://www.cve.org/CVERecord?id=CVE-2026-50811) | FreeType | 6.5 Medium | 2.15.0 | Not affected | The code came with 2.14.0, per [Debian](https://security-tracker.debian.org/tracker/CVE-2026-50811) |
| [GHSA-q4gc-p4hh-3765](https://github.com/harfbuzz/harfbuzz/security/advisories/GHSA-q4gc-p4hh-3765) | HarfBuzz 10.4.0 | Medium | 14.0.0 | Not affected | Needs an item offset past the text. Qt passes 0: `shapeTextWithHarfbuzzNG` in [`qtextengine.cpp`](https://github.com/qt/qtbase/blob/v6.8.3/src/gui/text/qtextengine.cpp) |
| [CVE-2026-22693](https://www.cve.org/CVERecord?id=CVE-2026-22693) | HarfBuzz 10.4.0 | 5.3 Medium | 12.3.0 | Not affected | R4. It also needs a failed allocation |
| [GHSA-r62p-jr5f-3mjm](https://github.com/harfbuzz/harfbuzz/security/advisories/GHSA-r62p-jr5f-3mjm) | HarfBuzz, subsetter | Medium | Not stated | Not affected | The app never subsets a font |
| [GHSA-p965-5rr7-9mhq](https://github.com/harfbuzz/harfbuzz/security/advisories/GHSA-p965-5rr7-9mhq) | HarfBuzz, debug messages | Medium | Not stated | Not affected | The app never turns on HarfBuzz debug messages |
| [GHSA-f6q6-4vjq-m6j7](https://github.com/harfbuzz/harfbuzz/security/advisories/GHSA-f6q6-4vjq-m6j7) | HarfBuzz, test fuzzer | Low | Not stated | Not affected | Not shipped |
| [CVE-2026-113679](https://www.cve.org/CVERecord?id=CVE-2026-113679) | HarfBuzz, WebAssembly | 7.3 High (4.0) | 15.0.0 | Not affected | Qt doesn't build that part ([build file](https://github.com/qt/qtbase/blob/v6.8.3/src/3rdparty/harfbuzz-ng/CMakeLists.txt)) |
| [CVE-2026-113680](https://www.cve.org/CVERecord?id=CVE-2026-113680) | HarfBuzz, WebAssembly | 6.8 Medium (4.0) | 15.0.0 | Not affected | As above |
| [CVE-2025-5222](https://www.cve.org/CVERecord?id=CVE-2025-5222) | ICU 73, `genrb` tool | 7.0 High | 77, per Debian | Not affected | A build tool for resource files. The app never runs it |

### PCRE2 10.45 (inside Qt Core)

Severity is the project's own rating, except for the last row.

| Identifier | Module | Severity | First fixed | Result | Why |
| --- | --- | --- | --- | --- | --- |
| [GHSA-c2gv-xgf5-5cc2](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-c2gv-xgf5-5cc2) (CVE-2025-58050) | PCRE2 | Medium | 10.46 | Not affected | R6 |
| [GHSA-43gg-c3xx-7w7g](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-43gg-c3xx-7w7g) | PCRE2 | Low | 10.47 | Not affected | ARM only. We ship x86-64 |
| [GHSA-rfj8-xwmg-p66r](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-rfj8-xwmg-p66r) | PCRE2 | Medium | 10.47 | Not affected | R6 |
| [GHSA-q7rw-r7qq-2hx6](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-q7rw-r7qq-2hx6) | PCRE2 | Low | 10.48 | Not affected | R6 |
| [GHSA-2p8c-ff85-vh9x](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-2p8c-ff85-vh9x) (CVE-2026-89156) | PCRE2 | Low | 10.48 | Not affected | R6 |
| [GHSA-3r4p-g7gg-ppmf](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-3r4p-g7gg-ppmf) (CVE-2026-86145) | PCRE2 | High | 10.48 | Not affected | R6 |
| [GHSA-q8g2-wprr-34m9](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-q8g2-wprr-34m9) (CVE-2026-89157) | PCRE2 | Medium | 10.48 | Not affected | R6 |
| [GHSA-9qww-pwc4-77qq](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-9qww-pwc4-77qq) (CVE-2026-89160) | PCRE2 | Low | 10.48 | Not affected | R6 |
| [GHSA-fmgr-6ggq-9859](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-fmgr-6ggq-9859) (CVE-2026-89158) | PCRE2 | Medium | 10.48 | Not affected | R6 |
| [GHSA-r9hj-j2rw-4q3m](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-r9hj-j2rw-4q3m) (CVE-2026-103111) | PCRE2 | High | 10.49 | Not affected | R6 |
| [GHSA-v3wh-xwxv-7vgr](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-v3wh-xwxv-7vgr) | PCRE2 | Medium | 10.50 | Not affected | R6 |
| [GHSA-x6q9-rrjj-fq64](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-x6q9-rrjj-fq64) | PCRE2 | Medium | 10.50 | Not affected | R6 |
| [GHSA-q7wc-m69v-h7mm](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-q7wc-m69v-h7mm) | PCRE2 | Medium | 10.50 | Not affected | 10.47 and later only |
| [GHSA-46fg-xrp3-pq67](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-46fg-xrp3-pq67) | PCRE2 | High | 10.50 | Not affected | R6 |
| [GHSA-pf7j-2p4h-chjw](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-pf7j-2p4h-chjw) | PCRE2 | Low | 10.50 | Not affected | R6 |
| [GHSA-vr8p-cpfq-gccg](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-vr8p-cpfq-gccg) | PCRE2 | Low | 10.50 | Not affected | R6 |
| [GHSA-9j6p-q2hq-x8g6](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-9j6p-q2hq-x8g6) | PCRE2 | Low | 10.50 | Not affected | R6 |
| [GHSA-xp6h-2mfg-88g9](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-xp6h-2mfg-88g9) | PCRE2 | High | 10.50 | Not affected | 10.47 and later only |
| [GHSA-x6g7-56qr-5xwv](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-x6g7-56qr-5xwv) | PCRE2 | Medium | 10.50 | Not affected | R6 |
| [GHSA-33wj-pvmj-x8j8](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-33wj-pvmj-x8j8) | PCRE2 | Medium | 10.50 | Not affected | R6 |
| [GHSA-q9x7-hgmq-fm6m](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-q9x7-hgmq-fm6m) | PCRE2 | Medium | 10.50 | Not affected | 10.48 and later only |
| [GHSA-mpcf-fc95-ww6h](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-mpcf-fc95-ww6h) | PCRE2 | Medium | 10.50 | Not affected | R6 |
| [CVE-2026-89161](https://www.cve.org/CVERecord?id=CVE-2026-89161) | PCRE2 | 7.4 High (3.1) | 10.48 | Not affected | R6. Qt never asks PCRE2 to copy the subject ([source](https://github.com/qt/qtbase/blob/v6.8.3/src/corelib/text/qregularexpression.cpp)) |

### SQLite 3.49.1 (in the Qt SQL plugin)

The Linux image has this plugin, because the whole Qt folder is copied. No code in the app opens a database, so the plugin is never loaded.

| Identifier | Module | Severity | First fixed | Result | Why |
| --- | --- | --- | --- | --- | --- |
| [CVE-2026-119371](https://www.cve.org/CVERecord?id=CVE-2026-119371) | SQLite | 6.8 Medium | 3.54.0 | Not affected | No code in the app opens a database |
| [CVE-2026-119372](https://www.cve.org/CVERecord?id=CVE-2026-119372) | SQLite | 6.8 Medium | 3.54.0 | Not affected | No code in the app opens a database |
| [CVE-2026-119373](https://www.cve.org/CVERecord?id=CVE-2026-119373) | SQLite | 8.5 High | 3.54.0 | Not affected | No code in the app opens a database |
| [CVE-2026-119374](https://www.cve.org/CVERecord?id=CVE-2026-119374) | SQLite | 8.5 High | 3.54.0 | Not affected | No code in the app opens a database |
| [CVE-2026-119375](https://www.cve.org/CVERecord?id=CVE-2026-119375) | SQLite | 6.8 Medium | 3.54.0 | Not affected | No code in the app opens a database |
| [CVE-2026-119376](https://www.cve.org/CVERecord?id=CVE-2026-119376) | SQLite | 6.8 Medium | 3.54.0 | Not affected | No code in the app opens a database |
| [CVE-2026-119377](https://www.cve.org/CVERecord?id=CVE-2026-119377) | SQLite | 2.0 Low | 3.54.0 | Not affected | No code in the app opens a database |
| [CVE-2026-119378](https://www.cve.org/CVERecord?id=CVE-2026-119378) | SQLite | 6.8 Medium | 3.54.0 | Not affected | No code in the app opens a database |
| [CVE-2026-119379](https://www.cve.org/CVERecord?id=CVE-2026-119379) | SQLite | 8.5 High | 3.54.0 | Not affected | No code in the app opens a database |
| [CVE-2026-119591](https://www.cve.org/CVERecord?id=CVE-2026-119591) | SQLite | 6.8 Medium | 3.54.0 | Not affected | No code in the app opens a database |
| [CVE-2026-11822](https://www.cve.org/CVERecord?id=CVE-2026-11822) | SQLite | 6.8 Medium | 3.53.2 | Not affected | No code in the app opens a database |
| [CVE-2026-11824](https://www.cve.org/CVERecord?id=CVE-2026-11824) | SQLite | 8.5 High | 3.53.2 | Not affected | No code in the app opens a database |
| [CVE-2025-70873](https://www.cve.org/CVERecord?id=CVE-2025-70873) | SQLite, zipfile | 7.5 High (3.1) | Not stated | Not affected | No code in the app opens a database |
| [CVE-2025-7709](https://www.cve.org/CVERecord?id=CVE-2025-7709) | SQLite, FTS5 | 6.9 Medium | Not stated | Not affected | No code in the app opens a database |
| [CVE-2025-6965](https://www.cve.org/CVERecord?id=CVE-2025-6965) | SQLite | 7.2 High | 3.50.2 | Not affected | No code in the app opens a database |
| [CVE-2026-156327](https://www.cve.org/CVERecord?id=CVE-2026-156327), [CVE-2026-156328](https://www.cve.org/CVERecord?id=CVE-2026-156328), [CVE-2026-156329](https://www.cve.org/CVERecord?id=CVE-2026-156329), [CVE-2026-156330](https://www.cve.org/CVERecord?id=CVE-2026-156330), [CVE-2026-156331](https://www.cve.org/CVERecord?id=CVE-2026-156331), [CVE-2026-156332](https://www.cve.org/CVERecord?id=CVE-2026-156332), [CVE-2026-156333](https://www.cve.org/CVERecord?id=CVE-2026-156333), [CVE-2026-156334](https://www.cve.org/CVERecord?id=CVE-2026-156334), [CVE-2026-156335](https://www.cve.org/CVERecord?id=CVE-2026-156335), [CVE-2026-154739](https://www.cve.org/CVERecord?id=CVE-2026-154739), [CVE-2026-154740](https://www.cve.org/CVERecord?id=CVE-2026-154740), [CVE-2026-154741](https://www.cve.org/CVERecord?id=CVE-2026-154741), [CVE-2026-154742](https://www.cve.org/CVERecord?id=CVE-2026-154742), [CVE-2026-152923](https://www.cve.org/CVERecord?id=CVE-2026-152923), [CVE-2026-145576](https://www.cve.org/CVERecord?id=CVE-2026-145576), [CVE-2026-145577](https://www.cve.org/CVERecord?id=CVE-2026-145577), [CVE-2026-119586](https://www.cve.org/CVERecord?id=CVE-2026-119586), [CVE-2026-50812](https://www.cve.org/CVERecord?id=CVE-2026-50812), [CVE-2026-50813](https://www.cve.org/CVERecord?id=CVE-2026-50813), [CVE-2026-39113](https://www.cve.org/CVERecord?id=CVE-2026-39113), [CVE-2025-7458](https://www.cve.org/CVERecord?id=CVE-2025-7458), [CVE-2025-71316](https://www.cve.org/CVERecord?id=CVE-2025-71316) | SQLite and its tools | Not looked up | Up to 3.55.0; some have no fixed release yet | Not affected | No code in the app opens a database, and the tools are not shipped. Listed on [Debian's page](https://security-tracker.debian.org/tracker/source-package/sqlite3) |

## The ICO reader

Qt's ICO plugin ships, and no advisory was found for it. In batch 11 a file with an icon's content already reaches it if it has a supported extension, because the content decides the reader. FMT-ICO ([PR 93](https://github.com/dvortsis/glancelot/pull/93), not in batch 11) will open `.ico` files by name. At its commit `9de13957`, `src/app/icon_picture.hpp` checks the file first and hands Qt one picture of at most 64 MiB. Reading it showed nothing that has to change for 1.0.

## Already fixed in 6.8.3

CVE-2025-4211, CVE-2025-23050, CVE-2025-30348 and CVE-2026-11573 are on Qt's page, but 6.8.3 already has their fixes. CVE-2025-3277, CVE-2025-29087 and CVE-2025-29088 are on Debian's SQLite page, but affect versions before 3.49.1 only.

## Not confirmed

- The real contents of a finished Windows package and of the Linux image, apart from the image plugins, which packaging checks.
- Whether the Linux build of Qt uses the bundled copies of these libraries or Ubuntu's, except for zlib, which is Ubuntu's ([TIFF handoff](../../handoff/TIFF-READER-UPDATE-HANDOFF.md)). The results above don't depend on it.
- ICU's minor version, and whether its archive contains the `genrb` tool.
- CVE-2026-105943 has a patch but no advisory text.
- Libraries outside this review: md4c, double-conversion, glslang and Qt's other small bundled parts. No advisory search was done for them.
- The Ubuntu packages in the Linux image, such as TigerVNC, noVNC, Openbox and Mesa. Ubuntu maintains those, and rebuilding the image takes in its fixes.

## Sources

Read on December 22, 2026: [Qt security advisories](https://www.qt.io/security-advisories), [Qt 6.8 patches](https://download.qt.io/archive/qt/6.8/), [CVE records](https://www.cve.org/), [libtiff releases](https://libtiff.gitlab.io/libtiff/releases/) and issues, the GitHub advisories of [libpng](https://github.com/pnggroup/libpng/security/advisories), [PCRE2](https://github.com/PCRE2Project/pcre2/security/advisories), [HarfBuzz](https://github.com/harfbuzz/harfbuzz/security/advisories) and [ICU](https://github.com/unicode-org/icu/security/advisories), the change logs of zlib, FreeType, libjpeg-turbo and libwebp, and [Debian's security tracker](https://security-tracker.debian.org/tracker/).

Read again on December 23, 2026: Qt's advisory page and 6.8 patch folder, the libtiff, libwebp and libjpeg-turbo release notes, the libpng, HarfBuzz and PCRE2 advisories (the first page only for PCRE2), and Debian's pages for libtiff, libwebp, zlib, FreeType, HarfBuzz and SQLite. Among these, only the added rows were new. There was no libtiff release after 4.7.2 and no open-source Qt 6.8 release after 6.8.6. Debian lists no new ICU entry either.
