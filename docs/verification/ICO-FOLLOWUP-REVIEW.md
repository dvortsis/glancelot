# ICO-FOLLOWUP review (PR 169)

**Verdict: APPROVED, by reading.** Nothing blocking was found in the code. No test has run yet, and one behaviour needs the lead's word before the merge (D-1).

| | |
| --- | --- |
| Reviewer | Fresh Claude Code (Opus 5.6) subagent. It implemented no part of this packet |
| Scope | `git diff bc77769a c8c4cef1`. The later commits up to `117e62d7` only add the handoff, which was read too |
| Code tip | `c8c4cef190e0d3d3c54b5a7741a5f99e5f984e8d` |
| Method | Reading only. Nothing was built or run for this review |

## For the lead to decide

### D-1: a damaged small picture now takes away a good large one

`src/worker/icon_picture.hpp:49` and `:104`. An icon holds a whole picture of 256 by 256 and a PNG of 16 by 16 with one wrong byte in its width, depth or checksum. Before this packet it opened at 256 by 256, which was right. Now it is refused with "This file isn't a photo Glancelot can read". The handoff says so in its table and under "Decisions taken".

The queue row covers it: "A damaged PNG header inside an icon gives an error, not a smaller picture." It also follows the rule that `main` has for a picture that doesn't say its size (FMT-ICO-REVIEW-R2, R2-4). So it isn't counted as a fault here. But it goes against the aim that a file which was shown rightly is still shown, and against the aim that a damaged entry doesn't take away a good one. Both can't hold together with this rule. Two tests fix the rule in place: the two rows "of a smaller one" in `testDamagedIcon`, and the 16 by 16 half of `testIconWithDamagedHeader`.

If the other aim should win: pass over a PNG with a damaged header when the directory gives it a smaller size than the largest whole picture, with 0 read as "256 or more". The case of the row (400 by 300 that says 8) is still refused. What remains is a file with two faults, a damaged header and a wrong directory, which would open at a smaller size.

## Notes, not blocking

- **N-1: one change has no test.** The line in `src/worker/main.cpp:353`, `fail()` to `failDecode()`, can be taken back and every test stays green. The handoff says so and why. By reading it is right: the revision is compared first, and the message then contains "changed while decoding", which the viewer tries again.
- **N-2: the capabilities page is no longer complete** (`docs/SUPPORTED-CAPABILITIES.md:98`). A small picture with a wrong checksum does say how large it is, and the file is still refused. The sentence proposed in the handoff settles it. It should land with the packet, in the form that D-1 ends in.
- **N-3: a fault run of its own for the checksum would say more.** The fault takes away the checks of the length and of the checksum together. `testIconWithDamagedHeader` then stops at byte 8, the length, and shows nothing about the checksum. The rows with a wrong width do show it, so the fault is caught.
- **N-4: bitmaps.** A largest bitmap whose header is damaged into a smaller size still gives way to a smaller picture. It has no checksum. This is as before, and the handoff says so.

## What was checked

**Bounds.**

| From the file | Limit |
| --- | --- |
| Number of pictures | 1 to 1,024, before the directory is read |
| Offset and length | 32-bit numbers, compared with the file's size in 64 bits. A read gives all its bytes or none. An offset inside the directory is refused |
| Length of the chosen picture | 16 MB, before it is read |
| Size of a PNG | At most 2147483647 a side, so the area fits in 64 bits. Then 32,768 a side and 256 MiB before any pixel is read |
| Size of a bitmap | At most 256 a side before its rows are calculated. A negative, zero or lowest height is refused |
| Colours of a bitmap | At most 256 |

Overlapping or repeated entries cost one read of 40 bytes each. The packet allocates nothing new and uses no number from the file before the check. `pngHeaderIsWhole()` reads 33 bytes, and its caller has made sure of 40. The checksum covers the right 17 bytes, and its polynomial, start and end are those of PNG. Every change of a single byte in those 33 is found.

**Which picture.** The photo in both steps, the thumbnail, the information panel and the animation check all go through `selectFormat()`, so they choose the same picture or refuse the same file. The thumbnail doesn't compare the revision when no reader takes the file. Its message is only passed on, and nothing the user sees depends on it.

**Files without damage** take the same path as before: size, colours, mask and transparency are untouched.

**The tests against their faults.** The four faults are in one patch. By reading, none hides another:

| Test | Turns red through |
| --- | --- |
| `testDamagedIcon`, 3 new rows | The missing check of the header. Each then opens at the whole 64 by 64, so the second fault plays no part |
| `testIconWithDamagedHeader` | The missing check of the header |
| `testIconReplacedWhileItIsRead` | The missing second look at the header. All its headers are whole, so the first fault plays no part |
| `testIconLargerThanItsDirectoryCanSay` | The missing limit: the message is another one |
| `aLargeIconIsRaisedToFullDetail` | The size that stays at 1024 by 768 |

The last three pass on `main` as well, as the handoff says. The replaced file counts its reads and uses no time. There are no fixed sleeps and no short deadlines.

**A simpler way.** Qt's PNG reader gives no size from the 40 bytes that are read, because it goes on to the pixel data first. Letting it judge would mean reading each picture as a whole. The decoder doesn't link zlib itself. The small checksum function is the simpler way.

**Grant and merge.** The files are those named in the handoff, and the queue change is the packet's own row. The tip merges with `main` at `192e78bd` and with the open integration branches without a conflict. The hosted `guard` and `core` jobs passed; `ci-ok` is red because the pull request is a draft.

## Runs

| Run on the Linux test machine, at the code tip | Result |
| --- | --- |
| Compile: the decoder and nine test programs | Built |
| `format`, `decode_tier`, `format_fixtures`, `format_gaps`, `gif_clear_pixels`, `metadata`, `reader_limits`, `thumbnails`, `fs_watch` | None yet |
| The four faults, with `format` and `decode_tier` | None yet |

Before the merge, the first of the two open runs has to pass, and the fault run has to fail in the tests named above.

## Not verified

- Every test result, on both systems. On Windows the decoder and the changed tests haven't been compiled.
- Real icons. None with a wrong checksum is known.

# Second round

**Verdict: APPROVED.** Nothing blocking in `git diff 117e62d7 2652790b`. The code is `2ddcac19`; `2652790b` only changes the handoff. By reading, as before; the same reviewer. The two fault runs are still open.

The lead has decided D-1: a PNG with a damaged header gives an error if that picture could be the largest, and a damaged smaller one doesn't matter. This round checks that the code does so.

| From the first round | Now |
| --- | --- |
| D-1 | Done. The damaged PNG is passed over if the directory lists it as smaller than the largest whole picture. A side of 0 counts as any size, and the same size isn't smaller |
| N-1: `failDecode()` without a test | Done for Linux: `aFileReplacedWhileItsFormatIsReadCanPass`, with a fault. It is skipped on Windows |
| N-2: the capabilities page | Done |
| N-3: length and checksum in one fault | Done: a fault and a row for each |
| N-4: bitmaps | As before, nothing to do |

## What was checked

- **Bounds.** The two looks at a PNG header get 40 bytes or none, and without bytes the first one says no. The listed size is two single bytes, so the largest product is 65,025, or the highest 64-bit number for a side of 0. It is only compared, never added to or multiplied. The number of pictures, the offsets and the lengths are limited as before.
- **Made-up sizes.** No size from a damaged header is used any more. A whole header with a made-up size meets the same limits as before: 32,768 a side and 256 MiB, before any pixel is read. Nothing new is allocated.
- **Order.** The comparison comes after all pictures, so the place of the damaged one plays no part. If no picture is whole, the file is refused: a listed size is at least 1, and so is the area of "none yet".
- **Good icons.** With no damaged PNG header in the file, each step is the one from `main`, and so are the size, the colours and the transparency. No good icon can become smaller or blurred through this.
- **The choice is the same everywhere,** because it is still made in one function.
- **The test with the pipe** depends on no time. The decoder looks at the file without opening it, then opens it and waits there for the other end. The test gets that end only then, replaces the file, and lets go. The wait has a deadline of 20 s.

## Notes, not blocking

- **R2-1: one kind of damaged file is worse off than on `main`.** A PNG of 400 by 300 is listed as 144 by 44, because the program that wrote it cut the numbers off at one byte. A wrong byte in its checksum or its colours gave an error on `main`. Now it is passed over beside a whole picture of 256 by 256, and that one is shown without a word. It takes two faults in one file, and the handoff names the case, though not that `main` gave an error. To close it: if the damaged header states a size whose last bytes are the listed ones, count the stated size too.
- **R2-2: the handoff still says that no test has run.** It needs the results once the fault runs are in.

## Runs

On the Linux test machine at `2652790b`, all 10 passed: `format`, `decode_tier`, `format_fixtures`, `format_gaps`, `gif_clear_pixels`, `metadata`, `reader_limits`, `thumbnails`, `diagnostics`, `fs_watch`. The hosted `guard` and `core` jobs passed. The tip merges with `main` without a conflict.

**What the fault runs have to show.** These follow from reading the two patches:

| Patch | Has to be red | Has to stay green |
| --- | --- | --- |
| `fault1`, `format` | `testDamagedIcon`: the 4 rows that begin with "PNG:". `testIconWithDamagedHeader`: `length`, `size and colours`, `checksum`. `testIconReplacedWhileItIsRead`. `testIconLargerThanItsDirectoryCanSay`. The older `testBitmapOverSizeLimit` | `testIconWithDamagedHeader`: `signature`, `kind`. `testIconWithDamagedSmallerPicture` |
| `fault1`, `decode_tier` | `aLargeIconIsRaisedToFullDetail`: `icon`, `cursor`. `aFileReplacedWhileItsFormatIsReadCanPass`: `replaced`. The older `theAdmissionMayOnlyRaiseAFit` | `aFileReplacedWhileItsFormatIsReadCanPass`: `the same`. `aSmallIconIsTheSameInBothSteps` |
| `fault2`, `format` | `testDamagedIcon`: "PNG: damaged, listed as 256 or more" and "PNG: damaged, listed as large as the whole one". `testIconWithDamagedSmallerPicture`. `testIconWithDamagedHeader`: `length`, `kind`, `size and colours`, `checksum` | `testDamagedIcon`: "PNG: the largest is damaged" and "PNG: all damaged". `testIconWithDamagedHeader`: `signature` |

A row that should be red and is green means that its test doesn't catch its fault, and the packet goes back.

## Not verified

- The two fault runs.
- Windows: neither the decoder nor the changed tests have been compiled there.
- Real icons with a damaged header. None is known.
