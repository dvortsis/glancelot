# READER-LIMITS review: PR 75

**Verdict: CHANGES REQUIRED** at `2b4553ff4a06e754a00a868fbf003cc2a65f8678`. Three findings block.

- **Reviewer:** a fresh-context local Opus subagent on the lead's Windows PC. I implemented none of this packet.
- **Reviewed:** `git diff bb02e8efaf60ecbf6310455ceaf7e2e411f7b8b9..2b4553ff4a06e754a00a868fbf003cc2a65f8678`
- **Environment:** detached worktree, Windows 11, MSVC 2022, Qt 6.8.3, Release, offscreen, in a build slot. Generated files only.

## Blocking

- **B-1: a RAW file with one linked directory can lose its larger preview** (`src/app/raw_preview.cpp`, `readDirectory`). For tag 0x014A with count 1, the value is the directory's own offset. The code takes it for the offset of a list and reads the directory's first four bytes as an offset. In a file of ordinary size that often lands in picture data. The base does this too, but then still reads the next directories. Now the linked directory comes first, and one with a random entry count can use up the 16,384 entries for the whole file. The next directories are not read, and because the main directory already gave a small preview, the scan doesn't run either.
  - Measured with 24 MiB files: a 160 by 120 preview and one linked directory in the main directory, a 640 by 480 preview in the third. 60 files per row, random picture data:

    | Byte order | Linked directories | Large preview lost, base | Large preview lost, PR |
    | --- | --- | --- | --- |
    | little-endian | 1 | 0 | 38 |
    | little-endian | 2 | 0 | 0 |
    | big-endian | 1 | 0 | 42 |
    | big-endian | 2 | 0 | 0 |

  - Fix: with count 1, use the value itself as the directory's offset. Also keep one implausible directory from using up the entries of the others, for example by skipping a directory whose entries don't fit a plausible count. Add a test with this layout and a file large enough for the misread offset to lie inside it.
- **B-2: no test covers the limit on entries.** With either check of `kMaxEntries` removed, or the limit lowered to 100, all 17 tests pass. The limit also bounds the list of directories still to read, so it needs a test.
- **B-3: `restartOnFilledCanvas` gives one answer for two cases** (`src/app/image_formats.hpp`). False means "nothing to do" and also "the file could not be read again". In the second case both callers keep the first picture; they should have none. `AnimationController::load` needs this most, because it doesn't compare the file's size and time afterwards as the decoder does. Fix: tell the cases apart, and return an empty picture when a restart was needed and didn't happen. Add a test with a source that can't be read again.

## Not blocking

- **N-1:** `readImage` holds the first picture while it reads the second. A canvas of 8000 by 8000 with a small first frame peaked at 736 MiB of committed memory. Releasing the first picture before the second read saves one canvas.
- **N-2:** undeclared alpha in a file with an open canvas. The container specification says when to set the flag, but not what a reader does if flag and frames disagree. Its blending rules work per frame, so the new result is reasonable. The same frames stay opaque when the first frame covers the canvas, as before; the difference is worth a line in the handoff. I did not compare with a browser.
- **N-3:** lowering the limit on bytes searched in vain to 1 MiB fails no test. A test for a preview that comes after many missed bytes would hold the lower side.

## What I checked

| Question | Result |
| --- | --- |
| Animated WebP | 6,000 generated and changed files (cut off, repeated headers, frames outside the canvas, all blending and disposal modes), each read twice through `readImage`, `readImage` with scaling, and a copy of the animation bar's loop: the same pixels both times. The author's 402 files gave the same result each time in the thumbnail server |
| Other paths | The metadata reader takes only sizes. RAW previews are JPEG only. `jumpToFrame` never reads WebP itself: the reader can't jump (checked with 80 frames). The branch of PR 69 reads through `readImage` |
| Ordinary WebP files | 1,237 still and animated files: pixels, format and colour profile are the same as with a plain read. They are read once, and only a few header fields are compared |
| Ordinary RAW files | 20,000 generated and changed files, 16,648 with a preview: base and PR gave the same bytes, size and error. These files are small and don't have the layout of B-1 |
| Time of the RAW search | Files built to be slow, up to 200 MiB: at most 552 ms |
| Offsets and sizes | Sums are 64-bit and checked against the file's size. I found no read past the end in the changed code |
| Files still being copied | The small preview of a file cut off is found, as at the base |
| Memory of the copy | It lives as long as the reader uses it in both callers, and the reader gets its own source back |

`reader_limits_tests`: 17 passed, 0 failed.

Not checked: real camera files; the author's comparison of 1,222 files, for which I had no base decoder; a separate speed measurement; the full suite, which hosted CI and the gate run. `format_tests` and `animation_tests` were built, not run.

## Mutations

One change at a time, restored afterwards.

| Change | Result |
| --- | --- |
| Copy without the alpha flag | 4 rows fail |
| `readImage` keeps the first picture | `thumbnailCanvasIsFilled`, `pictureCanvasIsFilled` fail |
| Animation bar keeps the first frame | `playedCanvasIsFilled` fails |
| Unreadable first frame not looked at | `playedCanvasIsFilled` fails |
| Reader doesn't get its source back | `pictureCanvasIsFilled` fails |
| Only the size of the first frame compared, not its place | none fails; the two mean the same, because frames lie inside the canvas |
| Directories read again | `previewSearchEnds` fails |
| Entry limit removed inside a directory | **none fails** (B-2) |
| Entry limit removed between directories | **none fails** (B-2) |
| Entry limit 100 | **none fails** (B-2) |
| Missed bytes not counted | `previewSearchEnds` fails |
| Limit on missed bytes 1 MiB | none fails (N-3) |
| Header steps not counted | `previewSearchEnds` fails |
| End marker looked for inside the header | `previewSearchEnds` fails |
| Smallest preview kept | `directoriesAreLimited` fails |
