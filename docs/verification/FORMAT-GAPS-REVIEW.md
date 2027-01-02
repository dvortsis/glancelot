# FORMAT-GAPS review

- **Verdict:** CHANGES REQUIRED
- **PR:** [dvortsis/glancelot#85](https://github.com/dvortsis/glancelot/pull/85), stacked on PR 75
- **Reviewed head:** `fd7e8e480ba69abb74ffc1679263abf15222c792`
- **Base:** `15792eb6d69b5497d8849cb5ef204b9c2dead8f3` (PR 75, approved)
- **Reviewer:** a fresh session on Windows 11 with Qt 6.8.3 and MSVC 2022, which had no part in the packet

`git diff 15792eb..fd7e8e4` holds three commits of this packet and nothing else. The 11 files are those the handoff lists.

## Blocking

1. **Some unusual TIFF and BMP files still need handling.** The lead has the details and passes them on.
2. **CMYK JPEG with stray bytes in front of Adobe's marker: light and dark are swapped.** `hasAdobeMarker` stops at the first byte that isn't `FF`. Qt's reader skips such bytes, finds the marker, and shows the file right. `readPage` then takes the ink for plain and turns it back. With three zero bytes in front of the marker, white paper came out black.
   - Fix: look for the next `FF` as the reader does, with a limit.
   - Test: that file, and one with several `FF` bytes in front of the marker. The second is right today, but no test fails when its line is taken out.

3. **A PNG that is saved again while it is opened gets the wrong error.** Hosted `linux-viewer` failed twice in `fs_watch`, `decodeRejectsSameTupleEditAfterAdmissionProbe`. This is from reading the code, not from a run here.
   - `readImage` calls `transformation` after the decoder has announced the size. That moves the position in the file, so the bytes read ahead are dropped, and Qt's reader goes on with the new file's bytes. The decode fails, and `src/worker/main.cpp` reports that before it compares the revisions.
   - PNG files too long to be read ahead whole could already fail this way on the base.
   - Fix: after the size is announced, every failure compares the revision first, the ones for the pixel format and the size included. A thumbnail compares its size and time before it reports a failed decode.

## Should be fixed

4. **A 16-bit colour TIFF that calls itself a palette file but has no colour map** opened with the right colours on the base, because libtiff corrects the label. Now it doesn't open: `tiffRowsAreWhole` goes by the label in the file. The file breaks the standard, so this alone would not block.

## Notes

5. A CMYK TIFF with a fifth channel opens, with or without a profile, but its profile isn't used. The colours are those of ideal inks, at most 1 of 255 off, as on the base. The capabilities page says that the profile is used if there is one, so it could say "four inks".
6. CMYK JPEG without the marker as plain ink is a choice, as the handoff says. Programs differ.
7. **The plan for PR 69 is right.** Its `src/worker/main.cpp` asks `reader.transformation()` in one place, which gives both the announced size and the turned one. `glancelot::detail::transformation(reader)` belongs there, and it gives Qt's answer for every format but PNG, RAW previews included. The test of a turned PNG through both steps is needed.

## What was checked

**Colours.** Pictures of 15 inks, against values calculated apart from the packet's code. Largest difference 0 of 255 unless noted:

- JPEG: Adobe's ink; plain ink; the marker behind 2 MB of other segments, behind the tables, and after fill bytes; EXIF orientations 1 to 8
- JPEG and TIFF with a CMYK profile, against the profile's own formula; with an RGB profile or one cut off, shown as without a profile
- TIFF: InkSet 1; orientations 1 to 8; a fifth channel of each kind (at most 1). InkSet 2 doesn't open, as on the base

**PNG orientation.** Values 0 to 10, in front of the pixels and behind them, pixel by pixel; a block of 3 MB; a block with a wrong checksum; 40,000 chunks in front of it. All right, and turned once. Info goes by the same function, and its size for orientation 7 is right now.

**BMP.** Heights of -1, -20, -32768, -32769, -65536 and the two lowest numbers; widths out of range; 1 to 32 bits; run-length with the top row first; files cut off at 17 places and with changed bytes. No crash and no endless loop. The limits hold.

**Other files.** 53,200 generated TIFF files and 5,472 others, whole, cut off or changed, through the readers of the base and of this head, for the photo, a scaled picture and pages. No crash. Every difference is a CMYK file, a BMP with its top row first, a turned PNG, a TIFF kind that is now refused, or belongs to finding 1.

**The packet's own tests** at the reviewed head:

```
format_gaps_tests      Totals: 81 passed, 0 failed, 0 skipped, 0 blacklisted, 585ms
format_fixture_tests   Totals: 192 passed, 0 failed, 0 skipped, 0 blacklisted, 12904ms

docs/SUPPORTED-CAPABILITIES.md matches tests/format-fixtures.json: 43 variants.
pr_guard: code=True, 0 error(s)
```

**BMP rows.** 8, 24 and 32 bits with the top row first, and 0, 1, 5,000 and 70,000 bytes between the header and the pixels: every pixel right.

**Mutations.** One change at a time; both test programs of the packet were run on each.

| Change | Result |
| --- | --- |
| TIFF planes accepted | 3 tests fail |
| Orientations 5 and 7 swapped | 17 tests fail |
| Only the first page of a TIFF looked at | `inkOnALatePage` fails |
| A late page read plainly | `inkOnALatePage` fails |
| Position in the PNG not put back | 88 tests fail |
| PNG chunk limit lowered to 64 | `longPngIsTurned` fails |
| Info leaves out orientation 7 | `infoSaysHowThePngIsTurned` fails |
| Plain ink not turned back | `jpeg-cmyk-plain.jpg` fails |
| Fill bytes in front of Adobe's marker not skipped | no test fails: finding 2 asks for one |
| BigTIFF directories read as those of plain TIFF | no test fails. Files of 16-bit colour and grey and of CMYK in both byte orders open here; please add one |
| Lowest BMP height accepted | no test fails; the file is still refused by its size |
| Older BMP header taken for a signed one | no test fails; its number can't be negative there |
| BMP device doesn't note the new position | no test fails; the check of BMP rows above covers the real code |
| A failed profile conversion ends the read | no test fails; profiles that can't be read never get that far |

The lead has the result of one more.

**Speed.** Whole pictures of 3000 by 2000 pixels, median of 9 alternating pairs with 5 reads each, in ms. Other work ran on the PC, so differences of a few ms mean nothing. For PNG, three more rounds of 15 pairs gave 117.4 to 117.0, 124.3 to 137.5 and 134.6 to 133.0: no steady difference.

| File | Base | Now |
| --- | --- | --- |
| PNG, 9.6 MB | 124.6 | 133.8 |
| JPEG | 45.0 | 44.2 |
| BMP | 26.9 | 27.8 |
| TIFF | 17.0 | 17.0 |
| TIFF, 16 bits | 40.8 | 39.2 |

A CMYK JPEG of 8100 by 8100 pixels without a profile, near the size limit, opens with a peak of 254 MB in the process.

## Not checked

- Linux and Docker
- Real files from print programs
- Finding 3 by a run of its own
