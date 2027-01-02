# READER-FOLLOWUP review, round 2: PR 57

**Verdict: APPROVED** at `9e87c931d1b0ad56d4a90064613213950d8158e2`. B-1 of round 1 is fixed, and nothing new blocks.

- **Reviewer:** the same local Opus subagent as in round 1 (`docs/verification/READER-FOLLOWUP-REVIEW.md`). I implemented none of this packet.
- **Reviewed:** `git diff 9e1300fa0ad438c602e6de409d7c25c0061e0a41 9e87c931d1b0ad56d4a90064613213950d8158e2` (code `ebf2618`, tests `6b4eba9`, then the handoff).
- **Environment:** detached worktree, Windows 11, MSVC 2022, Qt 6.8.3, Release, offscreen, in a build slot.

## B-1: TGA pictures are right or refused

I compared every pixel with a TGA reader written for this review, on files from my own generator with random colours and alpha.

| Files | Result |
| --- | --- |
| 16, 24 and 32 bits, top-down and bottom-up, with and without alpha bits, with no extension area or one of type 0 to 4, from 1x1 to 300x257 | Every pixel right, and opaque where the file declares no alpha. Refused: files that declare alpha while the extension area says none or premultiplied |
| Image ID of 1, 5, 26 and 255 bytes, at each depth | Refused |
| Colour-mapped, grey and RLE | Refused |
| 200,000 files with changed headers, footers or lengths | 42,315 open. 71 differ from my reader. In the 12 I looked at, the last bytes of the footer were damaged; my reader then ignores the extension area and this code still uses it. Both are defensible |

## The rest of the change

| Question | Result |
| --- | --- |
| Other formats | PNG, JPEG, WebP, TIFF, ICO, WBMP and BMP with 1, 8, 16, 24 and 32 bits: whole files give the same picture as in round 1, at full size and scaled down |
| BMP from an empty picture | Through the decoder, a file cut in half gives the same picture six times out of six, with the missing part black |
| Tests for the four survivors of round 1 | Each of the four mutations now makes a test fail |
| Together with PR 54 (`6249d3c`) | They merge without a conflict. The merge builds, and all six test programs pass on it |
| Hosted jobs | All pass on this head, `viewer` and `linux-viewer` included |

## Tests

```
9e87c93 alone:
metadata_tests         Totals: 78 passed, 0 failed, 0 skipped, 0 blacklisted
metadata_safety_tests  Totals: 96 passed, 0 failed, 0 skipped, 0 blacklisted
animation_tests        Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted
format_tests           Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted
thumbnail_tests        Totals: 36 passed, 0 failed, 0 skipped, 0 blacklisted

merged with PR 54: the same totals, and
tiff_plugin_tests      Totals: 21 passed, 0 failed, 0 skipped, 0 blacklisted
```

Mutations in `src/app/image_formats.hpp`, one at a time, with `format_tests`:

| Part changed | Tests that fail |
| --- | --- |
| BigTIFF signatures | 2 |
| Big-endian TIFF signature | 1 |
| The reader confirms the file | 11 |
| The reader is reset between tries | 1 |
| TGA: direction and interleaving | 2 |
| TGA: file long enough for its pixels | 1 |
| TGA: opaque without alpha | 9 |
| TGA: full range for 16 bits | 5 |
| BMP: empty picture | 5 |
| BMP: second read | 1 |

## Notes, not blocking

- **N-1:** BMP files stored top-down (negative height) give "Invalid or unsupported image dimensions", as they did before this packet, because Qt's BMP reader reports no valid size for them. If they are supported later, `readImage` (`src/app/image_formats.hpp:108`) needs the positive height too, or it skips its empty picture.
- **N-2:** after both PRs land, the TGA line in `docs/SUPPORTED-CAPABILITIES.md` ("no decode test") is out of date. The handoff has the new text.

## Unverified

- The author's time for a 24 MP BMP was not measured again.
- TGA and BMP files from other programs. All files here are generated.
