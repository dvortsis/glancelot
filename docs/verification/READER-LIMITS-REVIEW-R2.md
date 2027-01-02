# READER-LIMITS review, round 2: PR 75

**Verdict: APPROVED** at `15792eb6d69b5497d8849cb5ef204b9c2dead8f3`, see [Confirmation](#confirmation). The review below is of the head before:

**CHANGES REQUIRED** at `9a6264cd5ebc379b41edeee676e44c24c4a24f45`. Two findings block. The three findings of round 1 are closed.

- **Reviewer:** a fresh-context local Opus subagent on the lead's Windows PC. I implemented none of this packet and didn't write round 1.
- **Reviewed:** `git diff dbdc82f19e1d94e88c73cac116f44cc0ccb2619d..9a6264cd5ebc379b41edeee676e44c24c4a24f45`; the fixes are what changed after `2b4553ff4a06e754a00a868fbf003cc2a65f8678`. `raw_preview.cpp` and `image_formats.hpp` read in full.
- **Base for comparisons:** `raw_preview.cpp` of `main` at `7a75bc0563cb55e147c42ffb7527ccd601b85bab`, in the same program as the new one.
- **Environment:** detached worktree, Windows 11, MSVC 2022, Qt 6.8.3, Release, offscreen, in a build slot. Generated files only.

## Blocking

- **B-1: a RAW file whose only linked directory holds its sensor data as lossless JPEG loses its preview** (`src/app/raw_preview.cpp`, `checkPreview` and `extractPreviewFromData`). `checkPreview` keeps a picture even if `readSize` finds no size in it, as with lossless JPEG (SOF3). Any picture kept stops the scan. The base misread a single link, found nothing in the directories, and the scan found the real preview. Now the link is read, the sensor data is kept as a picture of 0 by 0, the scan doesn't run, and the result doesn't open.
  - Measured with an uncompressed thumbnail in the main directory, sensor data of 32 KiB and 12 MiB in the linked one, and a 640 by 480 preview elsewhere in the file, in both byte orders:

    | Linked directories | Base | PR |
    | --- | --- | --- |
    | 1 | 640 by 480, opens | 0 by 0, doesn't open |
    | 2 | 0 by 0, doesn't open | 0 by 0, doesn't open |

  - Fix: don't keep a picture without a size from a directory, or run the scan also when the best picture has no size. Either one repairs the second row too. Add a test with one linked directory and with two.
- **B-2: `longLengthIsNoPreview` also passes without the limit it is there for.** With the limit taken out, as on the base, all 68 tests pass. Its files are small, so the check against the file's size refuses the lengths first. That check has no working test either: without it, all 68 tests and all 94 of `format_tests` pass, because every length in the test is over the limit as well. Each check hides the other. Two cases close this:
  - A file that really is that long. I tried a sparse file with a small preview in the first directory, so that the scan doesn't run, and the long one in the next. That test fails with the limit removed and passes with this PR. The file takes 64 KiB on disk, and reading it 31 ms.
  - A length below the limit that ends just behind a small file.

## Not blocking

- **N-1:** a large preview with a few bytes between its headers now loses to a small one without. With a 160 by 120 and a 640 by 480 preview, the second with two extra bytes, which Qt still opens, the base shows 640 by 480 and the PR 160 by 120. I know of no camera that writes this, and the rule prevents many wrong hits (see below). The handoff names the rule but not this effect.
- **N-2:** three of 150 files with 48 MiB of random data behind a 1600 by 1200 preview still give a wrong picture. With the base it was 52 of 75. Checking that a size header is well formed (8 bits, 1, 3 or 4 components, matching length) would remove nearly all of the rest.
- **N-3:** `previewSearchEnds` ("directories") passes even if directories are read again, because the scan finds the preview afterwards. The search still ends then, through the limit of 256, which has its own test. A small preview in the main directory would keep the scan out. The handoff's sentence that this limit was shown at `d6cc102` no longer holds at this head.
- **N-4:** three more changes fail no test and do no harm that I could find; they are marked in the mutations.

## Round 1's findings

| Finding | Result |
| --- | --- |
| B-1, one linked directory | Closed. The same 240 files: no large preview lost, by base or PR, with one or two links and in both byte orders. `linkedDirectoriesAreRead` and `otherDataIsNoDirectory` hold it |
| B-2, limit on entries | Closed. `entriesAreLimited` has both sides of each limit |
| B-3, one answer for two cases | Closed. The first picture is dropped before the second read, and without a second read there is no picture and no device |
| N-1, memory | Closed: 8000 by 8000 now peaks at 492 MiB, before 736 MiB |

## What I checked

| Question | Result |
| --- | --- |
| Animated WebP | 6,000 generated and changed files, some with frames whose picture has another size than stated, each read twice through `readImage`, `readImage` with scaling, and the animation bar's loop: the same pixels both times |
| Sources that fail | 11,474 runs in which the source fails, is cut off, changes into another file or can't seek, at any of its first reads, each done twice: the same picture both times, or none |
| Ordinary WebP | 1,237 files: pixels, format and colour profile the same as with a plain read |
| RAW fixtures | All 15 give the same or a larger preview than the base. Cut off at every byte (417,529 pieces, the fixtures' pixel files included): never worse than the base, 600 times better |
| RAW directories | 40,000 generated files without damage, up to six directories. In 1,920 the base gives a larger preview. In 1,916 of them the PR gives the largest one that a directory leads to, so the base came to its larger one through a misread link or the scan. The other four, and six more in which the PR misses the largest, come from the plausibility rule: I looked at three, and each had a directory with over half unknown types, which I had filled at random. The PR gives a larger preview in 5,978 |
| Reads past the end | 150,000 changed files placed at the edge of readable memory: no fault, at most 0.5 ms each |
| Time of the RAW search | Files built to be slow, up to 200 MiB: at most 1.3 s |
| Capabilities page and `format-fixtures.json` | They match the app: `format_fixture_tests` passes with both new fixtures |

Median times. RAW: nine alternating pairs over 80 MiB in memory with a preview near the end. WebP: 41 alternating pairs of a plain read, as on `main`, and `readImage`.

| Data | Base | PR |
| --- | --- | --- |
| Random | 23.8 ms | 14.2 ms |
| Zeros | 18.9 ms | 5.8 ms |
| 14-bit samples | 17.9 ms | 8.1 ms |
| All bytes 255 | 23.1 ms | 20.3 ms |
| As inside a JPEG picture | 22.8 ms | 14.3 ms |
| Still WebP, 1200 by 900 | 7.08 ms | 7.08 ms |
| Animated WebP, 600 by 400 | 1.85 ms | 1.89 ms |

```
reader_limits_tests    Totals: 68 passed, 0 failed, 0 skipped, 0 blacklisted, 9825ms
format_fixture_tests   Totals: 175 passed, 0 failed, 0 skipped, 0 blacklisted, 12997ms
format_tests           Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted, 9833ms
animation_tests        Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 831ms
```

Not checked: real camera files, Linux, and the full suite, which hosted CI and the gate run.

## Mutations

One change at a time, restored afterwards. `reader_limits_tests` after each.

| Change | Result |
| --- | --- |
| No upper limit on a preview | **none fails** (B-2); the sparse file does |
| A length isn't checked against the file's size | **none fails**, nor in `format_tests` (B-2) |
| Types of the entries not looked at | `otherDataIsNoDirectory` fails |
| Next directory read before the linked ones | none fails; it matters only when a limit is reached (N-4) |
| Missed bytes not counted | `previewSearchEnds` fails |
| Header steps not counted | `previewSearchEnds` fails |
| First preview kept, not the largest | 43 fail |
| First picture returned when the second read fails | `fileThatCannotBeReadGivesNoPicture` fails |
| The copy may have another size | `fileThatCannotBeReadGivesNoPicture` fails |
| Animation bar reads the first frame plainly | both rows of `playedCanvasIsFilled` fail |
| Directories read again | none fails (N-3) |
| A directory's entries need not fit into the file | none fails; every read has its own check (N-4) |
| Animation bar goes on without a device | none fails; the frames are then empty (N-4) |

## Confirmation

**APPROVED** at `15792eb6d69b5497d8849cb5ef204b9c2dead8f3` (code tip `013b1588efc34b41f211a6e17f1adbd93fb2f120`). I read the diff since `9a6264cd5ebc379b41edeee676e44c24c4a24f45` without the content of `main`, which is merged in at `ae63f0558cf7a29762f4fbb64b61e964b8cfbe45` without conflicts or edits. The only change to the app is one line in `keep`; the rest is tests and the handoff. These are the fixes described above, so they count as mechanical.

| Finding | Result |
| --- | --- |
| B-1 | Closed. The eight files of the table above now all show the 640 by 480 preview, with one linked directory and with two. `sensorDataIsNoPreview` covers both |
| B-2 | Closed. Each check of a stated length has its own test, which fails when only that check is removed. The test makes sure that the long file is sparse, and removes it after a failure too |
| N-1 | Named in the handoff |
| N-2 | Open, not blocking |
| N-3 | Closed: `previewSearchEnds` fails if directories are read again |
| N-4 | The order of directories now has a test, `linkedDirectoriesComeFirst`. The other two do no harm |

Ordinary files: 40,000 generated RAW files without damage give the same preview as at `9a6264c`. Of 40,000 damaged ones none is worse and 21 are better. The WebP code didn't change. The times are as before: over 80 MiB, 5.6 to 19.3 ms, with the base 17.0 to 22.2 ms; still WebP 5.70 ms and a plain read 5.65 ms, animated 1.55 ms both.

`reader_limits_tests` passed 20 of 20 runs with 72 tests each, none skipped. `format_fixture_tests` passed with 175 and `format_tests` with 94.

| Change | Result |
| --- | --- |
| A picture without a size is kept | both rows of `sensorDataIsNoPreview` fail |
| No upper limit on a stated length | `statedLengthHasALimit` fails |
| A stated length isn't compared with the file's size | `statedLengthFitsIntoTheFile` fails |
| Directories read again | `previewSearchEnds` fails |
| Next directory read before the linked ones | `linkedDirectoriesComeFirst` fails |
| Copy without the alpha flag, 20 runs | the same 6 tests fail in every run |
| The canvas is never filled, 20 runs | the same 7 tests fail in every run |
| First picture returned when the second read fails, 20 runs | `fileThatCannotBeReadGivesNoPicture` fails in every run |

Not checked: Linux, where the test of the long file skips itself if the file system can't make a sparse file.
