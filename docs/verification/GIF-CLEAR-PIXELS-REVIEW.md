# GIF-CLEAR-PIXELS review

**Verdict: CHANGES REQUIRED**

- **PR:** [dvortsis/glancelot#113](https://github.com/dvortsis/glancelot/pull/113)
- **Reviewed:** `git diff c24483a630931fa382208c3512e7c1d1549b88a4 7994e8e587e177805706d8cf6a4bdd639c33dfe4` (7 files)
- **Reviewer:** fresh context, didn't implement any of it
- **Built on:** Windows 11, Qt 6.8.3, MSVC 2022, Release, with the include line from the handoff added locally

The approach works, and it changes nothing it shouldn't in 20,000 generated files. One finding blocks: the search in front of the first picture gives up on some files that need the extra frame. The fix is small.

## Blocking

### 1. Some opaque files with a small first frame don't get the extra frame

`FilledCanvasGif::search` returns nothing for these files, although Qt's reader opens them as opaque GIF files with a small first frame that has its own colour table. Their free area doesn't get the one defined colour value that the packet promises.

| In front of the first picture | What `search` does | What Qt's reader does |
| --- | --- | --- |
| A transparent control extension, then an opaque one | Stops at the first (`control[1] & 1`) | The last one counts: the picture is opaque |
| A control extension of 3 or 5 bytes | Stops (`control[0] != 4`) | Reads the flags from the first byte all the same |
| A control extension with a second block | Stops (`control[5] != 0`) | Skips the other blocks |
| More than 65,536 blocks | Stops at the limit | Reads the file |

The probe looks at the corner of the free area for each:

```text
no control extension                           front 1 pictures 1 corner = background
transparent, then opaque control extension     front 0 pictures 1 corner is another colour
control extension of 5 bytes                   front 0 pictures 1 corner is another colour
control extension of 3 bytes                   front 0 pictures 1 corner is another colour
control extension with a second block          front 0 pictures 1 corner is another colour
comment, 70000 blocks                          front 0 pictures 1 corner is another colour
```

The packet's test `damagedHeader` creates two of these cases, but it compares only the size of the picture, so it passes.

**Recommended fix.** One rule in place of the special cases: *the extra frame goes in front whenever the file has a table for all frames, and the first picture is opaque, has its own table and doesn't cover the canvas.* To find that out:

1. Treat every extension alike: two bytes, then blocks until one of length 0.
2. For a control extension, remember bit 0 of the first byte of its first block, whatever the length of that block. Each control extension replaces what the one before said. Without one, the picture is opaque.
3. At the first picture, decide with the remembered bit.

A control extension whose first block has length 0 has no flags. Qt's reader gave no picture for the one tried.

**More than 65,536 blocks.** Treating such a file as damaged is acceptable for safety, but it would refuse files that open today, and it isn't needed. The search always moves forward, so the size of the file limits it. The limit is there because each block costs a seek and a read of one byte (finding 2). Reading in pieces of, say, 64 KB makes the search cheap enough to drop the limit. If a limit stays, a file over it has to be refused, not read without the extra frame.

**Tests to add.** A row for each case in the table above, with the free area compared with the background colour, and the same comparison in `damagedHeader`: if the reader gives an opaque picture whose first frame is small and has its own table, the free area has the background colour. That catches any case that the search and the reader see differently.

## Not blocking

### 2. The search is slow for files with very many small blocks

```text
60000 comment blocks of 1 byte        120104 bytes: search 328.69 ms, the reader's own scan 0.29 ms
65000 comment blocks of 255 bytes   16640104 bytes: search 408.99 ms, the reader's own scan 17.81 ms
300000 empty extensions               900101 bytes: search 956.23 ms, the reader's own scan 1.69 ms
300000 control extensions            2400101 bytes: search 763.43 ms, the reader's own scan 5.70 ms
```

It is bounded, and an ordinary file takes 0.16 ms. Reading in pieces solves this together with finding 1.

### 3. The new test takes 26 to 32 seconds, nearly all of it in two functions

`photo` takes 10.3 s and `playedFrames` 12.7 s; the other functions together take about 4 s. `photo` starts six decoder processes per row, and `playedFrames` loads 12 files per row and polls for each. Two colour seeds for `photo` and three for `playedFrames`, with `loaded.wait()` in place of polling, should bring it under 10 s. `thumbnail` takes 2.2 s and can stay as it is.

### 4. A row is missing: a first frame as large as the canvas, but not at its corner

Of 16 mutations, the packet's tests catch 14. Two survive:

| Mutation | Failed tests |
| --- | --- |
| Extra frame right in front of the first picture | 3 |
| Scaled size not restored | 2 |
| `size()` without the extra frame | 7 |
| **No limit for the search** | **0** |
| Position of the source not restored | 50 |
| Canvas check with `>` for `>=` | 2 |
| Last row left out in `withPlainClearPixels` | 22 |
| Extra frame counted as a picture | 15 |
| Transparent control extension not looked at | 5 |
| Animation without `withPlainClearPixels` | 8 |
| Other formats changed too | 1 |
| Extra frame not passed over | 31 |
| Short answer at the boundary | 7 |
| **Place of the first frame not looked at** | **0** |
| Own table of the first frame not looked at | 1 |
| Read position not kept after a seek | 29 |

A row such as `{{10, 10, 100, 60}}` on the canvas of 100 by 60 catches the second; the code itself is right. The first goes away with the limit, or needs a test if the limit stays (finding 1).

## What was checked

| Question | Result |
| --- | --- |
| Other GIF files stay the same | 20,000 generated files, 59,891 pictures: no difference in pixels, format, size, count, delays, loops or `canRead`. 4,464 of them get the extra frame, 3,769 have a first frame partly outside of the canvas. Interlaced, disposal 0 to 3, transparency with and without a table for all frames, indexes outside the table, one to five frames |
| The free area | In 3,323 of those files it is the same as if the background had been drawn as a real frame, in every picture |
| Values the callers ask for | `imageCount` only through `pictureCount`; `size`, `loopCount`, `supportsAnimation`, `nextImageDelay` and `canRead` as for the plain file. `currentImageNumber` is one higher with the extra frame; no caller reads it for a GIF except `passFrontFrame` |
| Any byte of a file changed | 76,800 files, 74,661 with the extra frame: no difference in count, size, delay, loops or format |
| Wrapper | 200,000 random calls of `seek`, `read`, `peek`, `getChar`, `skip`, `reset` and `readAll` on two wrappers over one source, against a buffer with the same bytes: no difference in data, `pos`, `atEnd` or `bytesAvailable` |
| File changes while open | Renaming away and deleting work. After shrinking or growing the reader ends normally |
| Lifetime | The wrapper is a child of the source, and in every caller the reader is declared after the source |
| Header search | Every length is checked and nothing is read past the end |
| Other formats | `withPlainClearPixels` returns at once unless the format is ARGB32 and the reader's is GIF. PNG and WebP keep the colour values of transparent pixels |
| Canvas of 0, or one that Qt doesn't believe | Same size and pictures as with the plain reader |
| Linux | No code that depends on the platform. Not run |

```text
equal: 20000 files, 59891 pictures; with the extra frame 4464 (3323 against a drawn background), transparent 4959, opaque unchanged 10577, first frame partly outside 3769; differences 0
200000 random operations on two wrappers over one source: 0 differences
any byte of the file changed, 76800 files, 74661 with the extra frame: 0 differences in count, size, delay, loops, format
```

### The packet's tests

```text
run 1 exit 0  Totals: 91 passed, 0 failed, 0 skipped, 0 blacklisted, 31847ms
run 2 exit 0  Totals: 91 passed, 0 failed, 0 skipped, 0 blacklisted, 26309ms
```

No fixed sleeps.

### Cost

On performance cores; other builds ran at the same time, so the numbers are rough.

```text
opaque GIF picture, 60 megapixels 0.0000 ms; JPEG 0.0001 ms
1920 x 1080, nothing to change 0.944 ms, all to change 3.241 ms
GIF 1920 x 1080, per picture, plain reader / after:
  opaque                            19.64 / 18.52 ms
  small frames, cleared in between   3.08 /  4.14 ms
  dots of transparency              20.93 / 21.60 ms
```

This fits the author's 0.4 to 1.0 ms per picture. Opaque pictures pay nothing.

## Not from this change

An animation with more than 64 pictures shows only the first 64. Tried through `AnimationController` with a GIF and an animated WebP file of 100 small pictures each; both behave the same:

- Played or stepped in order, pictures 65 to 100 all show picture 64, while the label goes on to "Frame 100 / 100".
- After a direct jump there, the picture shown before stays: from picture 11 to 81, picture 11 stays under the label "Frame 81 / 100".
- Pictures 65 to 100 also all have the delay of picture 64.
- `jumpToImage` returns false in Qt's readers for both formats. Reading one after the other gives all 100.

For a GIF of 1920 x 1080, one file per process:

| Pictures | First picture from the controller | First picture alone, as the decoder reads it | Peak working set |
| --- | --- | --- | --- |
| 64 | 1178 ms | 56 ms | 529 MB |
| 100 | 1051 ms | 50 ms | 529 MB |

The controller reports the first picture only after it has read 64. The generated pictures are simple, so real files take longer. A packet of its own covers this.

## Unverified

- Linux: nothing was built or run there, and the PR has no hosted checks on this head.
- The full suite, and the window itself.
