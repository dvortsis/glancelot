# FMT-ICO review, second round (PR 93)

**Verdict: APPROVED**

The blocking finding of the first review (B-1) is fixed: an icon whose largest picture is cut off gives an error, whatever the order of its pictures, and never a smaller one. The four notes are settled too. Nothing blocking was found in the fix.

| | |
| --- | --- |
| Reviewer | Fresh Claude Code (Opus 5.6) subagent on the lead's Windows PC. It implemented no part of this packet and did not write the first review |
| Scope | `git diff 9de13957 793541a5`: the code is `462f9b7d` |
| Tip | `793541a5dc5748e88971feed18fc1882dd941210` |
| Environment | Windows 11, MSVC 2022 Release, Qt 6.8.3, offscreen, through `scripts/build-slot.ps1` |

`7bbd8254` merges `main` without a conflict or an edit of its own. It brings documents only, `README.md` among them.

## Notes, not blocking

- **R2-1: a damaged header can still make the largest picture count as a small one.** With a width of 8 written into the header of a 400 by 300 PNG, beside a whole one of 64 by 64, the file opens at 64 by 64. That was so before the fix as well. The header of a PNG has a checksum, and it lies in the 40 bytes that are read anyway, so `iconHeader` could refuse such a picture. A bitmap has no checksum, so nothing can be done there.
- **R2-2: no test replaces the content of the file.** `testIconThatChangesWhileItIsRead` only makes it shorter. The check that covers a replacement (`iconHeader(picture) != best`) works, as shown below, but see the first mutation.
- **R2-3: the sizes of the reads in the handoff are what the code asks for, not what the disk sees.** `QFile` has a buffer of 16 KB, so each header costs up to that much: at most 16 MB for 1,024 pictures. That is bounded, and only a slow network drive would show it.
- **R2-4: one unreadable header refuses the whole icon.** This is a decision in the handoff and on the capabilities page. No real icon tried here is affected.

## What was checked

**Bounds.** The number of pictures is checked before the directory is read, and the length of the chosen picture before that is read. Offsets and lengths are added and compared in 64 bits. A read gives all its bytes or none. Width and height of a bitmap are at most 256 before its rows are calculated, and the number of colours at most 256. The size of a PNG is at most 2147483647 a side, so the area fits in 64 bits.

**One copy.** `largestIconPicture` reads the chosen picture into one buffer, takes the header from that buffer again and compares it with the one that won. The rest of the function uses that buffer only. `selectFormat` gives the reader a `QBuffer` with the result, never the file. All callers go through it: the decoder and the thumbnail (`src/worker/main.cpp`), the information panel (`metadata_parser.cpp`) and the animation bar (`animation_controller.cpp`). Qt's icon reader gets a file with one picture, whose directory is written from the checked header. The panel reads the start of the file once more for EXIF and XMP, but has no parser for icons, so it takes nothing from it.

**Choice.** Size and depth come from each picture's own header. Of two with the same area, the deeper one wins; if the depth is the same too, the first.

**EXIF.** The walk through the chunks advances at least 12 bytes each time and stops at a length that runs past the end. In 48 files with `eXIf` chunks in front of the pixels, behind them and after the end, with lengths of 0, 1, 30, 5000 and four above 2 GB, none was left.

**Tools made for this review.** A program with the two headers of this branch, built with AddressSanitizer:

```text
swap total 1600 given 882 inconsistent 0, given though the header changed before the last read 0
fuzz 60000 runs, 18805 accepted, 10753 with pixels, 0 wrong size
fuzz 60000 runs, 18698 accepted, 10558 with pixels, 0 wrong size
fuzz 60000 runs, 18507 accepted, 10579 with pixels, 0 wrong size
exif 48 files, left in 0
```

"Swap" replaces the content of the file with another icon after 0 to 7 reads. AddressSanitizer reported nothing; Qt itself is not built with it.

**Real icons.** 189 icon files of installed programs open with the same size and the same pixels at `9de13957` and at this tip. None is refused by either.

**Cost.** The most chunks that fit in 16 MB, 1.4 million empty ones, take 0.33 to 0.44 s on a busy PC, on a worker thread.

## With PR 85 and batch 11

This branch merges with `lead/integrate-11` at `06180fa4`, which holds PRs 85, 91 and 92, without a conflict. With PR 85 alone, `CMakeLists.txt` and the capabilities page conflict, as the handoff says.

The two work together. PR 85 looks for the orientation in the device of the reader, which is the buffer here, and the `eXIf` chunks are gone from it. Both walk the chunks the same way, so no chunk is seen by one and missed by the other. Pictures of up to 256 pixels go to the icon reader, which PR 85 doesn't turn. The merged tree was read, not built.

## Tests

On `793541a5`, with other builds running:

```text
metadata .........................   Passed    0.78 sec
format ...........................   Passed   33.51 sec   169 passed, 0 failed
reader_limits ....................   Passed    7.73 sec
format_fixtures ..................   Passed   22.03 sec
100% tests passed out of 4
```

**Do the tests fail without the fix?** Six changes to `icon_picture.hpp`, one at a time, with the icon tests in `format_tests` (the decoder stayed as it is):

| Change | Result |
| --- | --- |
| The chosen picture's header is not compared again, only its length | 76 passed, 0 failed (R2-2) |
| A picture with an unreadable header is passed over | 60 passed, 16 failed: `testCutShortIcon` (10 rows), `testDamagedIcon` (4), `testIconCutAnywhere`, `testIconThatChangesWhileItIsRead` |
| EXIF data stays | 75 passed, 1 failed: `testIconIsNeverTurned` |
| No limit on pictures | 75 passed, 1 failed: `testIconLimits` |
| No limit on bytes | 75 passed, 1 failed: `testIconLimits` |
| The first of two with one size wins, whatever its depth | 72 passed, 4 failed: `testCutShortIcon` (2), `testDamagedIcon`, `testIconShowsLargestPicture` |
| None | 76 passed, 0 failed |

There are no fixed sleeps, and all files are generated.

**Run time of `format`.** Its limit is 60 s. The hosted Windows runner took 6.34 s and 8.61 s in two recent runs of other branches without this change. All icon tests together, decoder processes included, take 7 to 9 s on this PC. Even at twice that on a hosted runner, `format` stays near 25 s, so the risk is low, and a failed test is run once more there. No hosted run on this tip had got to it: the last one was cancelled. On this PC under load it took 33.5 s here; the 41.5 s in the handoff is from before the author cut the number of processes. The gate runs alone. A slower test added here later should raise the limit.

`check_capabilities.py`: the page matches, 43 variants. `pr_guard`: `code=True, 0 error(s)`.

## Not verified

- Linux, and the hosted `viewer` job on this tip: the run was cancelled.
- The merged result with batch 11 was not built.
- Slow network drives, and icons in the installed application on a real screen.
