# RAW-DATES review: PR 149

**Verdict: APPROVED.** Nothing blocks. Five notes, none needed before the merge.

- **Reviewer:** a fresh-context Opus subagent. I implemented none of this packet.
- **Reviewed:** `git diff f4e12ffd4269d366a3b109b52006ebd97c2b7313 57b2d65f544a3b475a46889dc3340caafd30ab96` on `claude/raw-dates`.
- **How:** by reading. I compiled and ran none of the packet's code. To check the reasoning I wrote a model of the reader in Python, outside the repository; what it showed is marked below. It is no substitute for the packet's own test runs, which are still waiting.
- **Taken as decided by the lead:** one read only, only the date, no real camera files at hand, the reader stays in the viewer's process.

## Safety of the reader (`src/app/metadata_raw_date.hpp`)

| Question | Result |
| --- | --- |
| Bounds | Every access to the bytes goes through `has()` or follows a successful `reach()` or `startsWith()`. `fits()` compares and subtracts, and never adds two values from the file. Offsets and counts are 32-bit values held in 64 bits |
| Parts within parts | `part()` refuses what lies outside of its parent's stated length and cuts `here` to what was read. So a part can't reach past the buffer, nor past the box, JPEG or segment around it |
| 64-bit box sizes | Read unsigned and compared with what is left before the change to a signed number. Size 1 needs 16 bytes, size 0 means up to the end of the parent, and anything smaller than the box's own start or larger than the rest is damage |
| Offsets relative to what | CR3: the start of `CMT2`'s content. RAF and RW2's JPEG: the TIFF block behind `Exif\0\0`. ORF and RW2's own directory: the start of the file. All as expected |
| Loops | At most 64 boxes on each of three levels and 1,024 entries in each directory. A box moves on by 8 bytes at least, a JPEG segment by 1. No recursion. The main directory leads to one Exif directory, which leads nowhere, so nothing can go round |
| Memory | Only three texts of at most 32 bytes |
| Byte order | Set by each TIFF block itself. Box sizes, the RAF header and JPEG lengths are always read big-endian, also inside the little-endian RW2 |
| Cut off or lying | Past the file or the block: damaged, and all three texts are dropped. Past the read limit: no date, or a date without its fraction or offset if only those are out of reach. The date's text itself is never given in part |
| A wrong date | `wallClock()` checks each number and the calendar day. Date, fraction and offset come from one block. CR3's `CMT1`, which has the time of the last change, isn't read |

**Model:** the files of `readsTheDate`, `everyCutIsSafe` and `badHeaders`, rebuilt in Python, gave the date in each row of the first and the result that each of the 51 bad-header rows names, and the cuts at every byte behaved as the test expects. 150,000 randomly damaged files gave no access outside of the bytes, and never a text together with "damaged".

## The layouts

| Format | What the code expects | How sure |
| --- | --- | --- |
| CR3 | `ftyp` with `crx `, then `moov`, Canon's `uuid` `85c0b687-820f-11e0-8111-f4ce462b6a48`, `CMT2`: a TIFF block whose first directory is the Exif directory | Very sure. The box order, the id and the places agree with the canon_cr3 description: `moov` at byte 24, Canon's box first in it, `CMT2` at 0x340 and so far within 64 KiB. That each CMT box begins with a TIFF header is from my own knowledge; the page as I read it doesn't say so |
| RAF | 16 bytes of signature; offset and length of the JPEG at 84 and 88, big-endian; the date in that JPEG's Exif block | Very sure of the layout, which agrees with the libopenraw description. Fairly sure that the JPEG is near the start, so within the 64 KiB |
| ORF | `IIRO`, `IIRS`, `MMOR`; otherwise TIFF, with tag 0x8769 in the main directory | Sure of the three signatures (libopenraw names the same) and of the structure. Fairly sure that the Exif directory's texts are within the 64 KiB |
| RW2 | `II`, 0x55; the main directory where byte 4 says; 0x002E is the camera's JPEG with a full Exif block (ExifTool says the same); 0x8769 is the file's own Exif directory | Sure of the tags. Fairly sure that the JPEG begins within the 64 KiB. If not, the file's own directory is asked, so the date depends on one of the two only |

If one of the "fairly sure" points is wrong, the photo has no date in the order, as on `main`, and not a wrong one.

## Other files

- In the sort keys the new reader is asked last, after every format that was known before. It answers only to the six full signatures. TIFF (`II*`, `MM`, 0, `*`) and the other types of `ftyp` files don't match any, and neither do BigTIFF (`II+`) and DCP profiles (`IIRC`).
- In the panel it is asked only for RAW extensions and gives nothing for TIFF-based ones, so no second date row appears.
- The fraction of a second moved into a function of its own. It does what it did.
- New, and the same as for a JPEG: a damaged header of these formats is `Failed` and no longer `Unavailable`. Such a photo still goes last.

## Tests, build and other pull requests

- The rows can fail for the reasons they name: each bad header has one fault, and each limit has a row on both sides (box 64 and 65, entry 1,024 and 1,025, read limit). No sleeps and no deadlines.
- I looked for compile errors in the header, the two callers, the test and the fuzz target against the Qt 6.8.3 headers and found none. There is no Windows-only code. The test links `glancelot_platform`, which holds `metadata_keys.cpp`, `metadata_parser.cpp`, `raw_preview.cpp` and `io_scheduler.cpp`; the other helpers that these and the test call are inline in their headers.
- `generate.py --check` passes: the four new seeds are what the script writes. `pr_guard.py` reports no errors.
- Grant: the two files that the brief didn't name, a row of the capability page and a comment in `tests/metadata_tests.cpp`, are right to change here.
- Merged in memory with PR 130, 131 and 134, which change the same source files: no conflict in code.

## Notes, not blocking

1. **No test says that the reader leaves other files alone.** `rawDate()` is never called with a near miss, so a signature check that became too wide would add a second date row to the panel of a NEF or DNG, and no test would notice. A few rows that expect `std::nullopt` would do: `II*\0`, `MM\0*`, `II+\0`, `IIRC`, `ftypheic`.
2. **The cut test can't see a read past the end** in an ordinary build, because a few bytes too far give no error. Only the fuzz target, which has the address checker, can. So its run with the new seeds should be green before the batch's gate.
3. **The real files decide three places.** When the user's samples come, look first at where the JPEG of the RAF and the RW2 and the Exif texts of the ORF stand, compared with 64 KiB.
4. **RW2: a date in the JPEG that is no date hides a good one in the file's own directory.** `rw2Date()` takes the JPEG's result as soon as its text isn't empty, so blanks or `0000:00:00 00:00:00` there count as found (the model shows it). The handoff says that the own directory counts if the JPEG has no date. The result is "no date" and not a wrong one, a camera with an unset clock will write the same in both places, and no row covers it.
5. **`aFolderIsSortedByDate` keeps the app's limit of 4 s for the first order.** On a machine under heavy load the seven files could miss it, and the order would then be partial. `ReadGate` takes a longer limit as its third argument.

## Not verified

- Nothing was compiled or run: not the new test, not the 42 faults of the handoff, not the fuzz target, on neither system.
- No real camera file was read.

## Confirmation of the fix: `22fac22f`

**Verdict on `22fac22ff84de72d0e756c8de47f779554067234`: APPROVED.** Same reviewer. Only `git diff 57b2d65f544a3b475a46889dc3340caafd30ab96 22fac22ff84de72d0e756c8de47f779554067234` was read: the reader, its test and the handoff. Again nothing was compiled or run, apart from the Python model.

- **Note 1, done.** `otherFilesAreLeftAlone` expects nothing for TIFF in both byte orders, BigTIFF, a camera profile and HEIC.
- **Note 4, done. This changes behaviour.** In an RW2, a date in the JPEG without a digit from 1 to 9 no longer hides a date in the file's own directory that has one. Date, fraction and offset still come from one block. If neither has a real date, the result is the JPEG's text, as before. An impossible date with digits still hides the other one, which the lead accepts. The two new rows fail without the fix. The model, with the fix built in, gave the expected result for both and for six other pairs, and the earlier 55 rows and the random damage are unchanged.
- **Note 5, done.** The folder test gives the first order 600 s in place of 4 s.

Notes 2 (the fuzz run) and 3 (the real files) stay open, as does all under "Not verified".
