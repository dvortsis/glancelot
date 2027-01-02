# READER-FOLLOWUP review: PR 57

**Verdict: CHANGES REQUIRED** at `9e1300fa0ad438c602e6de409d7c25c0061e0a41`. One finding blocks: some TGA files that now open show a wrong picture. The rest of the packet is right.

- **Reviewer:** a fresh-context local Opus subagent on the lead's Windows PC. I implemented none of this packet. I reviewed PR 52, below it.
- **Reviewed:** `git diff 216379fe650766dab07fcb64a0bb95558ef02c92 9e1300fa0ad438c602e6de409d7c25c0061e0a41` on `claude/reader-followup`.
- **Environment:** detached worktree at that head, Windows 11, MSVC 2022, Qt 6.8.3, Release, offscreen, in a build slot.

## Blocking

### B-1: some TGA files now open with a wrong picture

*Where:* `src/app/image_formats.hpp:28`.

*What:* ordinary TGA files failed with "Unable to read image data" before and open now. I built 20x12 files with known colours and compared every pixel. Top-down and bottom-up gave the same results.

| Ordinary TGA file, no image ID | Before | Now |
| --- | --- | --- |
| 24 bits | error | right, every pixel |
| 32 bits with an alpha channel | error | right, every pixel |
| **16 bits** | error | **far too dark**: a pixel that should be `#e4dcb4` is `#1c1b16` |
| **16 or 32 bits, header says no alpha, alpha bits 0** | error | **invisible**: every pixel has alpha 0, so only the background shows |

Qt's TGA reader causes both. It leaves the 5-bit colours of a 16-bit file at 0 to 31 of 255, and it uses the alpha bits even when the header says there are none. For a photo viewer a wrong picture is worse than the old error.

*Why the tests pass:* the rows "TGA, 16 bits" and "TGA, 32 bits" in `testFormatByFirstBytes` check that the file opens, not its colours.

*Fix:* either refuse these files again, or show them right. Refusing means leaving out 16 bits, and 32 bits when the alpha-bit count (the low four bits of header byte 17) is 0. For 32 bits, making the picture opaque in that case also works. Then compare pixels in the TGA rows, top-down and bottom-up.

*Related, and already so before this packet:* a TGA with an image ID opens with its pixels read too late, by the length of the ID (checked with 1, 3 and 17 bytes), so its colours are wrong. The row "TGA with an image ID" doesn't notice. I suggest settling it with the same change.

## What I checked

| Question | Result |
| --- | --- |
| Files that opened before | 300,000 files with changed headers, from 23 kinds: PNG, JPEG, WebP, GIF, TIFF, BigTIFF, BMP with 1, 8 and 24 or 32 bits, ICO, cursor, WBMP, TGA and unsupported kinds. None that gave a picture before is refused now, and the format is the same for all that both versions read. 10,447 more open now, all TGA |
| Undamaged files | The same picture from the old and new format choice for every kind except ordinary TGA. The thumbnails of 15 ordinary files, with P3, 16-bit, grey and transparent ones, are the same byte for byte from the old and new decoder |
| JPEG with bytes in front, RLE and version 1 TGA | Refused before and now |
| Does anything still try other formats? | No. With a format given and detection off, Qt 6.8.3 creates only that format's reader (from a summary of its source). All seven readers, four in the decoder and three in the viewer, go through `selectFormat` |
| Colour conversions | The decoder's four conversions all call `keepHdrColorsInRange` first. The viewer converts no photo or frame itself |
| HDR values | Compared with my own PQ and HLG formulas, up to SDR white the worst difference is 1 of 255, old and new. Brighter PQ colours sit on steep clipped edges: 212 of 16,384 pixels are off by more than 6 now, 206 before. The result is by design what a 16-bit file with the same values gives |
| Infinite, huge and not-a-number values | Become 0 or 255; no crash |
| Grant | Nine files, all granted |

## Tests at `9e1300f`

```
metadata_tests         Totals: 78 passed, 0 failed, 0 skipped, 0 blacklisted, 342ms
metadata_safety_tests  Totals: 96 passed, 0 failed, 0 skipped, 0 blacklisted, 413ms
animation_tests        Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 831ms
format_tests           Totals: 47 passed, 0 failed, 0 skipped, 0 blacklisted, 2711ms
thumbnail_tests        Totals: 36 passed, 0 failed, 0 skipped, 0 blacklisted, 5834ms
```

PR checks on this head: `ci-ok`, `guard`, both `core` jobs, `viewer` and `linux-viewer` pass.

## Each part removed in turn

| Removed | Result |
| --- | --- |
| HDR: HLG; only floating point; photo call; thumbnail call | `format_tests` fails for each |
| Format: TGA; cursor; the icon's picture count | `format_tests` fails for each |
| `jumpToFrame`: format check | `testFileReplacedOnDisk` fails |
| RAW header: directories already seen | "an empty directory last" fails |
| Format: BigTIFF signatures; big-endian TIFF signature | **no test fails**, for each |
| Format: the reader confirms the file (`canRead`); the reader is reset between tries | **no test fails**, for each |

## Time

Under the gate lock, on performance cores.

- **Choosing the format** (median of 2,000): faster or equal for eight of nine kinds, for example JPEG 15.9 to 11.9 µs and PNG 23.9 to 11.9 µs. TGA goes from 15.6 to 17.1 µs.
- **Decoder, per thumbnail:** no cost shows. Over 16 paired rounds, new minus old was between -20 and +16 µs for five small files that take 0.4 to 1 ms. A second copy of the old decoder differed by 11 to 40 µs. For a 24 MP JPEG (19 ms) it was +0.09 ms, and the old copy +0.5 ms.
- **Decoder, whole photo:** from start to the size of a 24 MP JPEG, 28.8 ms before and 26.7 ms now (25 runs each, not alternated).
- **Colour helper:** about 20 ns for an ordinary picture. For a 12 MP floating-point PQ picture it takes about 45 ms, and the conversion after it drops from about 630 to 270 ms, so such a picture is ready sooner (measured in a build slot, not under the gate lock).

## Notes, not blocking

1. **Add tests for the four parts above that have none.** A big-endian TIFF, a BigTIFF, and a file whose first bytes fit ICO or TGA but which is a valid WBMP would cover them.
2. **The handoff's list of changes** should name what 16-bit and no-alpha TGA files look like, or that they are refused.

## Unverified

- Real HDR photos and TGA files from other programs. All files here are generated.
- Linux on this PC (the hosted `linux-viewer` job passes), this change together with PR 54, and the full gate.
