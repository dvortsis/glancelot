# FMT-ICO review (PR 93)

**Verdict: CHANGES REQUIRED**

An icon whose largest picture is a PNG of more than 256 pixels a side opens at its 256-pixel picture, with no error, if that PNG is cut off (B-1). The packet promises that this never happens. Otherwise the choice and the pixels are right: of 63 icon files made for this review, 41 open with the expected pixels and 15 damaged or oversized ones give no picture. Of the other seven, three show B-1 and four were read without a comparison of pixels. The lead has the full list of findings.

| | |
| --- | --- |
| Reviewer | Fresh Claude Code (Opus 5.6) subagent on the lead's Windows PC. It implemented no part of this packet |
| Scope | `git diff a0e7617d 9de13957`; the parent `a0e7617d` (PR 91) has its own review |
| Tip | `9de13957fb86a879c17c977ddc7265875d730d49`, code tip `a9f14d53` |
| Environment | Windows 11, MSVC 2022 Release, Qt 6.8.3, offscreen, through `scripts/build-slot.ps1` |

## Blocking

### B-1: a cut-off PNG above 256 pixels gives way to the 256-pixel picture

`src/app/icon_picture.hpp:44-59`. If an entry's length runs past the end of the file, the header of its picture is not read, even where it is still there. The entry then counts with the size in the directory, which ends at 256 by 256, and with a depth of 0. A whole picture of 256 by 256 has the same area and more colours, so it wins.

To reproduce: a 256 by 256 PNG and a 400 by 300 PNG listed as 256 by 256, which is the layout of `testIconLargerThanItsDirectoryCanSay`, without the last 100 bytes. The order of the entries makes no difference. The real decoder announces the smaller picture:

```text
cut400-last  : {"bytes":262144,"height":256,"phase":"probe","width":256}
cut400-first : {"bytes":262144,"height":256,"phase":"probe","width":256}
cut400-whole : 400x300, every pixel right
```

The information panel says 256 by 256 too. A download that stopped early has this shape. The tests miss it because every cut file in them has a largest picture of 256 pixels or less.

The same tie hides a damaged picture beside a whole one of the same size: a cut-off 32-bit picture of 32 by 32 next to a 4-bit one opens with 4 bits (`same-size-32cut`). That one isn't smaller, so it would not block by itself, but one change can settle both.

Suggested: read the header whenever its 40 bytes are in the file, and take the size and depth from it even if the length is wrong. An entry whose header can't be read at all should win a tie on area. Decide what an unsupported picture, such as one with 16 bits, does in a tie, and write it down. Tests: the 400 by 300 file cut off, in both orders, and the pair of 32 by 32.

## Notes, not blocking

- **N-1: cost in the viewer.** The information panel and the animation check run `largestIconPicture` in the viewer's process, on worker threads and never on the UI thread. An icon with 65,535 entries takes 1.3 s there and 1.8 s in the decoder, from a local disk; each entry is a read of its own, so a slow network drive takes longer, and the viewer's readers have no time limit. A picture of 63 MB raises the peak memory by about 190 MB, though the panel needs only the header. A limit on entries and a much lower one on bytes would cost no real icon anything.
- **N-2: orientation, with PR 85.** That PR turns PNG files by their EXIF orientation. An embedded PNG above 256 pixels goes to the reader as a PNG and is turned; one of 256 or less goes as an icon and is not. In the merged build, a panel shows 150x300 for a 300 by 150 PNG with orientation 6, and 200x100 for one of 200 by 100. Such icons are very rare. Choose one behaviour once both are on `main`.
- **N-3: the decoder's own message** (`src/worker/main.cpp:239`) doesn't name ICO. Users don't see it for a listed extension. `README.md` line 3 doesn't name ICO either.
- **N-4: `testDamagedIcon` has no PNG with damaged pixels.** The code is right: a changed byte in the pixel data, a missing end and a short length all give an error, for 64 and 300 pixels.

## What was checked

**The directory.** Offsets and lengths are added in 64 bits and compared with the file size. The directory is at most 1 MB, a picture at most 64 MiB. Width and height 0 mean 256. Width and height of a bitmap are limited to 256 before anything is allocated. Overlapping entries are harmless. PNGs that claim 2147483647, 9000 by 9000, 40000 by 10 or 0 by 5 pixels give an error; the 256 MiB limit and the 32,768 pixel limit apply before any pixel is read. The decoder has its 15 s limit. Two decodes of one file choose the same picture.

**The largest picture.** Bitmaps of 1, 4, 8, 24 and 32 bits at 1x1, 33x7, 256x1, 255x256 and 256x256, with random pixels, palettes and masks, and PNGs in six colour types at 64 and 300 pixels: every pixel is right. For 32 bits, the alpha channel counts and the mask doesn't unless the alpha channel is empty; colours there differ by less than one step after premultiplying. A thumbnail is made from the same picture. Copying uses the pixels on the screen (`viewer_controller.cpp:1464`).

**WBMP.** The new check refuses only a height of 0 after a width of one byte, which no picture has. Icons and cursors have 1 or 2 in that place and 0 after it, so none of them passes as WBMP now. A width of 0x80 or more still passes, because its second byte belongs to the width.

**Lists.** The Open filter, folder listing, diagnostics, XMP names, capabilities page and runbook agree. Drag and drop and the Open dialog open a path without a list of their own. The XMP engine only names sidecars, which always end in `.xmp`; nothing writes into the icon. `.cur` stays unlisted.

**Tests fail without the change.** With `src` of `a0e7617d` and the new tests: `Totals: 106 passed, 27 failed`. These are 3 rows of `testIconPictures`, 21 of `testDamagedIcon`, and `testIconShowsLargestPicture`, `testIconLargerThanItsDirectoryCanSay` and `testIconCutAnywhere`. There are no fixed sleeps, and all files are generated.

**Run time.** `format` takes 13.4 s here, of a limit of 60 s. On the hosted Windows runner it took 5.8 s and 12.5 s before this change. No hosted time with the change was available.

Targeted tests on `9de13957`:

```text
reader_limits ....................   Passed    3.46 sec
format ...........................   Passed   13.42 sec
xmp_engine .......................   Passed   37.10 sec
diagnostics ......................   Passed   36.04 sec
format_fixtures ..................   Passed   11.69 sec
open_filter_ui ...................   Passed    9.60 sec
100% tests passed out of 8 (with navigation and metadata)
```

## Merging

- **PR 85** (`4196be2e`): one conflict, in `CMakeLists.txt`, between the include lines of PR 91 and PR 85. Keep both. `image_formats.hpp` merges by itself, and the only conflict in meaning is N-2.
- **`lead/integrate-10`** (`c0970c74`): no conflict with this branch. PR 85 and the batch conflict with each other in `docs/SUPPORTED-CAPABILITIES.md`, with or without this PR.
- All three together were built once:

```text
metadata .........................   Passed    0.40 sec
format ...........................   Passed   12.30 sec
reader_limits ....................   Passed    3.32 sec
format_fixtures ..................   Passed   12.54 sec
format_gaps ......................   Passed    0.94 sec
100% tests passed out of 5
```

B-1 is there in the merged build too.

## Not verified

- Linux. In the hosted run on this tip, `guard` and the two core builds passed; `viewer`, `linux-viewer` and `fuzz-smoke` were still waiting.
- Icons in the installed application on a real screen, and files on a slow network drive.
- The handoff's check of 14 icons from installed programs was not repeated.
