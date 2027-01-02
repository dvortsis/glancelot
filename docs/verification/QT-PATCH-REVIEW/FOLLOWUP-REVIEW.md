# Review of the Qt patch review follow-up (PR 99)

**Verdict: APPROVED at `96279c14`**, after the corrections in [Round 2](#round-2). Round 1, below, reviewed `630d7622`.

**Round 1 verdict: CHANGES REQUIRED.** Two statements are wrong as written, and each needs a one-line correction. Neither changes a result: all 16 closed rows hold.

- **Date:** December 23, 2026
- **Reviewed:** `630d762251b460f0ac4196fa17495d3dd4546c3d` against `98fa2dcccabc80116ae14548e2b4ce872b60bd51` (`main`); one file, `docs/verification/QT-PATCH-REVIEW/README.md`
- **Code read:** `06180fa453159f248a71bdca843f2eea49bee674` (`lead/integrate-11`)
- **Reviewer:** fresh context, took no part in the document
- **Method:** reading only. Nothing was built, run or tested, because a full gate was running

## What was checked

| Check | Result |
| --- | --- |
| Commits | All nine named commits are on `main` and in the head that the batch 9 gate ran, `f326ef58` |
| Tests | The named tests exist and check what the rows say. `tiff_plugin`, `own_plugins`, `image_plugin_list`, `packaging_checks` and `format` passed in the batch 9 evidence, in both Windows runs and in Docker |
| libtiff rows | All 14 were read, not only five, in the 4.7.2 archive and in Qt's 4.7.0 copy. Both archives match the checksums in `cmake/TiffSources.cmake`. Each named place has the described check in 4.7.2, and the same function in 4.7.0 lacks it |
| Codecs | Qt's configuration, which our build uses, leaves out JPEG and OJPEG |
| CVE-2025-5992 | `keepHdrColorsInRange` comes before each of the four conversions in `src/worker/main.cpp`. That is the right place: in the 6.8.3 source, reading a profile only stores the PQ or HLG function. The conversion applies it, and only floating-point pictures can bring values out of range. The CMYK sentence holds: `inkToRgb` acts only on `Format_CMYK8888`, and Qt 6.8.3's `qicc.cpp` reads the `cicp` tag only from RGB profiles |
| CVE-2025-5683, Windows | The deploy step leaves out Qt's `qicns` and `qtiff`, installs our `qtiff`, then compares the folder with the list |
| CVE-2025-5683, Linux | The `qt-runtime` stage deletes both of Qt's files, copies ours in and runs the same comparison. The final image copies from that stage |
| Choice of reader | Each `QImageReader` in the app and the decoder is set up by `selectFormat`, which turns off Qt's own detection. The QML `Image` items show only the app's own pictures and the `image://thumb` provider, never a photo's address |
| Totals | Counted by script: 170 + 6 + 16 = 192, with the libwebp line ("No advisory found") outside the count. Every row has the right number of columns, and the relative links resolve |
| Coverage | Each 2025 and 2026 entry for Qt on Qt's advisory page is in the document. Qt for MCUs was left out |
| Disclosure | Nothing describes an open weakness beyond the published entries that the document assesses |

New rows compared with the official pages:

| Row | Result |
| --- | --- |
| CVE-2026-40930 | Matches the libpng advisory: 5.4, only 1.8 and copies with the APNG patch |
| CVE-2026-3713 | Matches the CVE record: 4.8 (4.0), `contrib/pngminus/pnm2png.c` |
| CVE-2025-28162, CVE-2025-28164 | Match the CVE records: 5.5, 1.6.43 to 1.6.46 |
| CVE-2026-124750 | Score and affected versions match. First fixed doesn't: finding 1 |

## Findings, blocking

1. **CVE-2026-124750, "First fixed: Not stated".** Qt's advisory page, one of the document's sources, gives 6.8.10. The linked CVE record states no fixed version, which may be where the cell comes from. Put 6.8.10 in the cell. The result stays, because the module isn't shipped.
2. **"The 4.7.0 source in Qt's own archive has none of these lines."** Some of them are there. `sp->read_error = 1;` (#698) is at `tif_lzw.c:746` and `:753` in 4.7.0, in other branches, and most of `tif_dir.c:738-755` (#663) is there with the count raised too early. What is true, and was checked for all 14 rows, is that 4.7.0 lacks each of these checks at that place. Suggested: "The 4.7.0 source in Qt's own archive lacks each of these fixes."

Both corrections are mechanical, so a look at the fix diff is enough to confirm them.

## Note, not blocking

- **R1 and the two XML reader rows** cover the only XML reader in the app today. `src/app/xmp_engine.cpp` has a second one, but only tests and the fuzz target link it. Read these rows again when the app starts to use it.

## Not verified

- The contents of a finished Windows package or Linux image. The document says the same of itself.
- The gate of batch 11, which was still open.
- New rows other than those above, apart from a partial look at the libjpeg-turbo change log, and the severity scores of the older rows.
- Web pages were read through a tool that summarizes them.

## Round 2

**Verdict: APPROVED.** December 23, 2026. Reviewed `630d762251b460f0ac4196fa17495d3dd4546c3d..96279c14a3b5c3c305926824ca6ec270fb80d988`: the README only, by the same reviewer, because the fix is mechanical. Reading only.

| Change | Result |
| --- | --- |
| Finding 1, CVE-2026-124750 | Closed. The cell says 6.8.10, and the row names its source |
| Finding 2, the 4.7.0 sentence | Closed. It now says that 4.7.0 lacks each of these fixes |
| #663, `tif_dir.c:740-754` | Correct. 4.7.2 raises the count at line 754, after the allocation succeeded. 4.7.0 raises it at its line 726, before the allocation |
| #698, `tif_lzw.c:733-736` | Correct. In 4.7.0 the same branch (lines 733-741) doesn't set the mark, and two other branches do (746 and 753) |
| #755, `tif_dirinfo.c:649-651` | Correct. 4.7.0 returns at its lines 593-597 without resetting the count |
| R1, second XML reader | Correct, and takes up the note from round 1 |
| The plugin's source and `cmake/TiffPlugin.cmake` | Correct: that file states what it changes, from batch 11 on |

No new findings. The limits under "Not verified" still apply.
