# READER-FORMATS review: PR 52

**Verdict: APPROVED.** Nothing blocks. Five notes, none needed before the merge.

- **Reviewer:** a fresh-context local Opus subagent on the lead's Windows PC. I implemented none of this packet.
- **Reviewed:** `git diff 681aed9b92ae4e6749340852bbab3ab4d5cc8f7d 216379fe650766dab07fcb64a0bb95558ef02c92` on `claude/reader-formats`. PR 49 below it is approved separately and was not reviewed again.
- **Environment:** detached worktree at `216379f`, Windows 11, MSVC 2022, Qt 6.8.3, Release, offscreen, in a build slot.

The packet puts one supported-format list in both processes and takes a RAW photo's size from its header.

## What I checked

| Question | Result |
| --- | --- |
| Same list as before | `src/app/image_formats.hpp:12` holds the 11 names of the two old checks in `src/worker/main.cpp`. The order of calls there is equivalent |
| All readers in the viewer | The three `QImageReader` uses in `src/app` (two in `animation_controller.cpp`, one in `metadata_parser.cpp`) use the list. The QML `Image` items show thumbnails from the decoder process or built-in artwork |
| RAW names | The 12 names in `RawPreviewExtractor` and in `src/core/navigation.cpp` are the same. Upper case works. The last extension counts: `x.nef.jpg` is a JPEG and `x.jpg.nef` is a NEF. A PNG without an extension is still read by content |
| A file that changes on disk | Page 70 of a 70-page TIFF is read again when shown. When an unlisted format has replaced the file, the new code keeps the last image |
| Header reading | From reading: every access is bounds-checked, offsets are 64-bit, a side over 1,000,000 is refused, and it stops at 32 directories and 4,096 entries |
| Damaged headers | 18 built files: eight kinds in both byte orders and two cut short (directories that point at themselves, offsets at the 32-bit limit, 65,535 entries, 200 chained directories, zero divisors), and 60,000 random ones (469 of them gave a size), under AddressSanitizer with the read limit set to the file size: no report, no crash, no hang. In the Release build the slowest built file took 1.1 ms |
| Turned photo | 6000x4000 with orientation 6 displays as 4000x6000, in both byte orders |
| Grant | Eight files, all granted |

## Tests at `216379f`

```
metadata_tests         Totals: 68 passed, 0 failed, 0 skipped, 0 blacklisted, 293ms
metadata_safety_tests  Totals: 96 passed, 0 failed, 0 skipped, 0 blacklisted, 514ms
animation_tests        Totals: 17 passed, 0 failed, 0 skipped, 0 blacklisted, 743ms
format_tests           Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 269ms
thumbnail_tests        Totals: 36 passed, 0 failed, 0 skipped, 0 blacklisted, 5720ms
```

PR checks on this head: `ci-ok`, `guard`, both `core` jobs, `viewer` and `linux-viewer` pass.

## Each check removed in turn

| Removed | Result |
| --- | --- |
| Pane: RAW check | 13 `metadata` rows fail |
| Pane: list check | 1 `metadata` row fails |
| Frames, `load`: RAW check | 3 `animation` rows fail |
| Frames, `load`: list check | 1 `animation` row fails |
| Frames, `jumpToFrame`: both checks | **no test fails** |
| Decoder, whole photo: list check | `format_tests` fails |
| Decoder, thumbnail: list check | **no test fails** |
| Header: reduced images skipped; DNG crop; Exif size; single SubIFD offset | one `metadata` row fails for each |
| Header: turned display size | `metadata` rows fail |
| Header: directories already seen; 32-directory limit; 4,096-entry limit | **no test fails**, for each |

## Time

40 rounds of three programs: old, new, and a second copy of old as a control. The order changed each round. Performance cores, under the gate lock, one minute. Microseconds; differences are paired by round, as median [quartiles].

| Pane, median load | Old | New | New minus old | Old copy minus old |
| --- | --- | --- | --- | --- |
| JPEG, 24 MP | 186 | 195 | +6.9 [-22.6, +45.4] | +9.8 [-5.6, +86.9] |
| PNG | 117 | 130 | +7.8 [-16.8, +46.5] | +10.4 [-7.0, +58.2] |
| TIFF, 24 MP | 152 | 150 | -2.2 [-27.3, +31.7] | -4.0 [-26.2, +11.3] |
| WebP | 164 | 121 | -7.1 [-65.5, +13.0] | +1.2 [-52.1, +37.9] |
| TIFF named NEF | 147 | 81 | -67.6 [-87.9, -53.6] | +0.9 [-20.2, +9.7] |

The JPEG difference is noise: two copies of the same old program differ by as much. For the first four files the animation check differs by 1.2 µs or less. For the RAW name it is 107 µs faster.

## Notes, not blocking

1. **`jumpToFrame` can be tested.** The handoff says no test reaches the check at `src/app/animation_controller.cpp:208`. Only the first 64 frames are kept (`predecodeCount`), so page 70 of a file replaced on disk does reach it. The code is right; add the test and correct the handoff.
2. **The thumbnail list check has no test** (`src/worker/main.cpp:102`). It had none before either.
3. **The header parser's stops have no test** (`src/app/metadata_parser.cpp`, `rawPhotoSize`). The one that matters most is `visited.contains`: from reading, without it an empty directory chained to itself would loop for ever.
4. **After a file is replaced, the page number and the image can differ.** The bar says page 70 while the last image stays. This is an old limit of the bar.
5. **The listed losses are acceptable for 1.0.** I know of no common camera that puts its directories beyond the first 256 KiB, but no camera file was available to check. A 24 MP TIFF written by Qt and named `.dng` does lose its size, so files written by other software can be affected.

## Unverified

- Real camera files. All RAW-shaped files here and in the packet are generated.
- Symbolic links: from reading, the link's own name decides, in both processes.
- ICO files, and the orientation of non-RAW files beyond the existing tests.
- Linux on this PC (the hosted `linux-viewer` job passes), and the full gate.
