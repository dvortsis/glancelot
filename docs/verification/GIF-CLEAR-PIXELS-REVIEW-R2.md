# GIF-CLEAR-PIXELS review, round 2

**Verdict: APPROVED** at `3826c8ee2ff0b6470a05732ff9abd172086a8499`, see [Confirmation of the fix](#confirmation-of-the-fix). The review below is of `5a9fc77f`, with CHANGES REQUIRED.

- **PR:** [dvortsis/glancelot#113](https://github.com/dvortsis/glancelot/pull/113)
- **Reviewed:** `git diff 7994e8e587e177805706d8cf6a4bdd639c33dfe4 5a9fc77f2877cc8b1e38c9f0df5ee80739cec16b` (3 files), against the findings of [round 1](GIF-CLEAR-PIXELS-REVIEW.md)
- **Reviewer:** fresh context, neither implemented nor reviewed it before
- **Built on:** Windows 11, Qt 6.8.3, MSVC 2022, Release, with the include line from the handoff added locally

All four findings of round 1 are fixed, and the reading in pieces is right. One case of the same kind as finding 1 is left: an extension whose first block is empty. The fix is small.

## Blocking

### 1. A control or application extension with an empty first block

`search` takes a block of length 0 as the end of every extension. Qt's reader doesn't do that for the first block of a control extension (`F9`) or an application extension (`FF`): it goes on and takes the next byte as the length of another block. From there the two read the file differently. An empty control extension also makes the reader use a flag from earlier in the file.

There was no copy of Qt's GIF reader source on this machine, so this comes from experiments. A copy of `search` that goes on after such a block agrees with the reader in all the cases below.

```text
in front of the first picture      plain reader    extra frame    free area has the background colour
empty control + 00                 opaque          0              0
opaque, empty control + 00         opaque          0              0
empty application + 00             opaque          0              0
empty control                      no picture      1              -
empty application                  no picture      1              -
```

In the first three the reader gives an opaque picture with a small first frame that has its own table, and the free area has another colour. The opposite happens too: a few files that are transparent get the extra frame, and then the pictures have another format than with the plain reader.

36,000 generated files with extensions built by chance, in three runs. The third has more empty first blocks:

```text
12000 files;
  opaque 7578, transparent 2918, no picture 1504 (no empty or stray 0, with an empty first block 1163, stray 341);
  extra frame 8327 (12 for a transparent one);
  plain reader has another colour there in 7572;
  misses: 0 ordinary, 24 with an empty first block, 0 with stray bytes;
  count/delay/size/format/loops differ 12
12000 files;
  opaque 7644, transparent 2958, no picture 1398 (no empty or stray 0, with an empty first block 1038, stray 360);
  extra frame 8313 (10 for a transparent one);
  plain reader has another colour there in 7640;
  misses: 0 ordinary, 18 with an empty first block, 0 with stray bytes;
  count/delay/size/format/loops differ 10
12000 files;
  opaque 6349, transparent 1863, no picture 3788 (no empty or stray 0, with an empty first block 3584, stray 204);
  extra frame 8875 (51 for a transparent one);
  plain reader has another colour there in 6348;
  misses: 0 ordinary, 68 with an empty first block, 0 with stray bytes;
  count/delay/size/format/loops differ 51
```

Every miss and every difference has an empty first block in a control or application extension. Without one there are none. A miss is a wrong free area or, more rarely, a frame that the reader put somewhere else.

`damagedHeader` can't find this: `random.bounded(1, 4)` and `random.bounded(1, 8)` leave out extensions without blocks and blocks of length 0. The sentence in the handoff that the free area is right "whenever the reader gives an opaque picture" isn't true yet.

**Recommended fix.** Don't try to follow the reader here. Refuse the file: if a control or application extension in front of the first picture has an empty first block, `selectFormat` returns false for it. In its ordinary form, with the picture right behind it, the reader gives no picture for such a file anyway. It gives one only if the bytes that follow happen to fit. Following the reader was tried and isn't enough: going on after the empty block and keeping the earlier flag still left 4 of 12,000 files (13 with more empty blocks), because the kept flag has more sources than the one modelled.

`search` then needs a third answer besides "extra frame" and "none".

**Tests to add.** In `extensionsInFront`, the first three rows of the table above, each expecting no picture. In `damagedHeader`, `random.bounded(4)` blocks, with the expectation: no picture, or a right free area. The comparison with the plain reader has to leave out the refused files.

## Not blocking

### 2. The check for a short piece has no test

`return count <= pieceAt + piece.size() - at` can be replaced with `return true` and all 105 tests pass. The check matters if the file gets shorter while it is read; it is right (see below). A small `QIODevice` whose `size()` says more than it holds would cover it.

### 3. The allowance in `damagedHeader` is wider than needed, but hides nothing

The author's claim is right: if the header makes the first frame smaller than its data, the reader draws the surplus pixels below the frame. They stay inside the picture. In 26,395 opaque files with other places and sizes of the first frame, no pixel was anything but drawn or background, and the surplus pixels filled no more rows than 400 pixels need, except for interlaced files, which leave rows out.

The test allows the whole strip down to the lower edge. For the headers it tries, columns 0 to 4 are always left to compare, so a missing extra frame is always seen. `(400 + width - 1) / width` rows would be exact.

## The findings of round 1

| Finding | Result |
| --- | --- |
| 1, files without the extra frame | Fixed for all cases listed there; the case above is left |
| 2, slow search | Fixed |
| 3, slow test | Fixed: 7.4 and 9.8 s |
| 4, missing row | Fixed; the mutation fails 4 tests |

## What was checked

| Question | Result |
| --- | --- |
| Borders of the pieces | 8,904 files with the control extension, its flags, the frame header and the block lengths at every place around six borders: right answer each time, and the source is back at its position |
| Cut off, shorter or longer than its size says | 5,667 cases: an answer exactly when all needed bytes are there |
| Unusual devices | Empty, sequential, seek that fails, few bytes for each read, a size of 2^60: always ends, no wrong answer |
| Work | Bytes read are at most the file size plus a few hundred; the size is asked once |
| Ordinary files | 5,000 files, 14,975 pictures: no difference in pixels, format, size, count, delays or loops |
| NETSCAPE extensions with blocks of 0 to 5 bytes, control blocks of 1 to 255 bytes | Same reading as Qt's |

```text
borders: 8904 files, 0 wrong
cut off, shrunk while read, grown while read: 5667, 0 wrong
plain                        found 1, reads 3, bytes 70078 of 70105, size() asked 1
empty                        found 0, reads 0, bytes 0 of 0, size() asked 1
sequential                   found 0, reads 0, bytes 0 of 70105, size() asked 1
seek fails                   found 0, reads 0, bytes 0 of 70105, size() asked 1
100 bytes for each read      found 1, reads 275, bytes 27481 of 70105, size() asked 1
7 bytes for each read        found 0, reads 1, bytes 7 of 70105, size() asked 1
size says 2^60               found 1, reads 3, bytes 70078 of 70105, size() asked 1
30 MB of 255 byte blocks     found 1, reads 459, bytes 30000070 of 30000097, size() asked 1
9 MB of empty extensions     found 1, reads 139, bytes 9000234 of 9000097, size() asked 1
equal: 5000 files, 14975 pictures; with the extra frame 1145 (855 against a drawn background), transparent 1219, opaque unchanged 2636, first frame partly outside 923; differences 0
```

### Cost of the search, median of 9

```text
ordinary                                 105 bytes: search 0.007 ms
60000 blocks of 1 byte                120100 bytes: search 0.437 ms
65000 blocks of 255 bytes           16640097 bytes: search 5.380 ms
300000 empty extensions               900097 bytes: search 4.302 ms
300000 control extensions            2400097 bytes: search 8.540 ms
```

### The packet's tests

```text
run 1 exit 0  Totals: 105 passed, 0 failed, 0 skipped, 0 blacklisted, 7382ms
run 2 exit 0  Totals: 105 passed, 0 failed, 0 skipped, 0 blacklisted, 9781ms
```

No fixed sleeps. 13 mutations of the search, 11 caught:

| Mutation | Failed tests |
| --- | --- |
| The first control extension decides, not the last | 3 |
| One transparent control extension is enough | 2 |
| Only control extensions of 4 bytes count | 1 |
| The last block of a control extension decides | 2 |
| Every extension decides | 2 |
| At most 65,536 blocks | 2 |
| Start of the piece not kept | 2 |
| Piece taken as one byte longer | 2 |
| **A short piece taken as whole** | **0** (finding 2) |
| **Size of the file not looked at** | **0**, no change in behaviour: the short piece is seen |
| Place of the first frame not looked at | 4 |
| Extensions with a second block given up | 42 |
| Own table of the first frame not looked at | 1 |

## Unverified

- Linux: the installed system has no Qt or CMake, so nothing was built or run there. The PR has no hosted checks on this head. The changed code doesn't depend on the platform.
- The full suite, and the window itself.

## Confirmation of the fix

**APPROVED**

- **Reviewed:** `git diff 5a9fc77f2877cc8b1e38c9f0df5ee80739cec16b 3826c8ee2ff0b6470a05732ff9abd172086a8499` (`gif_clear_pixels.hpp`, `selectFormat` in `image_formats.hpp`, tests, handoff)
- **Finding 1:** fixed. A file with a table for all frames and, in front of the first picture, a control or application extension with an empty first block is refused.
- **Finding 2:** fixed with `fileThatShrinks`. **Finding 3** needed no change.

Generated files of three frames each, with many empty blocks, transparency, every disposal, and first frames with and without their own table:

| | With a table for all frames | Without one |
| --- | --- | --- |
| Files | 12,000 | 8,000 |
| Refused | 3,923, each with an empty block or a stray byte | 0 |
| Of these, the reader alone has a picture for | 439 | - |
| Read | 7,800, 5,886 of them opaque | 5,516, 4,178 of them opaque |
| Without one defined colour in the free area | 0 | 0 |
| Count, delay, size, format or loops not as with the plain reader | 0 | 0 |

**Files without a table for all frames** are right to be left alone: the free area is black in every opaque file without an empty block or stray byte, whatever the header says about the background, and has one defined colour in the 306 files read with an empty first block too.

**Ordinary files:** 3,000 files, 8,960 pictures, no difference to the plain reader.

**Callers of `selectFormat`** (read, not run): each treats the refusal as any other file it can't read.

| Caller | Result |
| --- | --- |
| Decoder, photo | The message about supported formats, as for any file it can't read |
| Decoder, thumbnail | "Unsupported format for thumbnails." |
| Metadata | Name and size of the file stay, format and dimensions are empty |
| Animation, loading and single frames | Nothing to play |

The packet's tests:

```text
run 1 exit 0  Totals: 113 passed, 0 failed, 0 skipped, 0 blacklisted, 7992ms
run 2 exit 0  Totals: 113 passed, 0 failed, 0 skipped, 0 blacklisted, 8997ms
```

| Mutation | Failed tests |
| --- | --- |
| Empty application extension not refused | 3 |
| Empty control extension not refused | 4 |
| Every empty extension refused | 3 |
| Refusal not looked at in `selectFormat` | 6 |

Still unverified: Linux, the full suite, and the window itself.
