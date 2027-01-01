# RAW-DATES: date taken for CR3, RAF, ORF and RW2

- Branch `claude/raw-dates`, PR 149 (draft). Base: `f4e12ffd4269d366a3b109b52006ebd97c2b7313` (`origin/main`), not stacked.
- Code and tests: `530b5e1a70d8a4e61167c74fd44afd66eadb6059`. Later commits change only this document.
- **Nothing has been compiled or run yet.** Two Linux runs of that commit wait in the line of the gate machine. Their output goes under "Test output" before the merge. `docs/verification/RAW-DATES-REVIEW.md` approved `57b2d65f` by reading. The runs of older commits were withdrawn before they started.

## What it does

A CR3, RAF, ORF or RW2 photo had no date taken: it went last in the order by date taken, and the information panel showed none. Both read it now. A date that is missing, blank, impossible or in a broken block stays unknown. No other time stands in for it.

| Format | Where the date is read |
|---|---|
| CR3 | boxes `moov`, Canon's `uuid`, `CMT2` (a TIFF block whose first directory is the Exif directory) |
| RAF | offset and length of the camera's JPEG at bytes 84 and 88 (big-endian), then that JPEG's Exif block |
| ORF | a TIFF file that begins with `IIRO`, `IIRS` or `MMOR`; its Exif directory |
| RW2 | a TIFF file that begins with `IIU`; the Exif block of the camera's JPEG (tag 0x002E), and the file's own Exif directory if that has no date, or only the blanks or zeros of a clock that was never set |

From each: DateTimeOriginal, its fraction of a second and its offset, always from one block.

**Cost of a file:** unchanged. The order opens it once and reads up to 64 KiB once. The panel opens it once and reads up to 256 KiB once. The new code looks at bytes that are in memory already. Scheduling, cancellation and generations are the existing ones.

**Limits:** 64 boxes on each of three levels, 1,024 entries in each of at most four directories, one pass over one JPEG's headers, 32 bytes of a text. No recursion, and no allocation by a length from the file. Offsets and lengths are 64-bit, and each is compared with its block before it is used.

**Damaged or unknown:** a header that leads out of its block, or back to itself, makes the file damaged (`MetaState::Failed`), as for the other formats. One that leads past the bytes that were read, or that looks different from what we know, gives no date (`Unavailable`).

## Files

Granted: `src/app/metadata_raw_date.hpp` (new), `src/app/metadata_keys.cpp`, `src/app/metadata_parser.cpp`, `tests/raw_dates_tests.cpp` (new), `cmake/RawDatesTests.cmake` (new), one line in the root `CMakeLists.txt`, the fuzz target (`tests/fuzz/metadata_fuzz.cpp`, `corpus/generate.py`, its README, four seeds `raw-*.bin`), this packet's queue row, this handoff.

Not named in the brief:

- `docs/SUPPORTED-CAPABILITIES.md`: the row about file order said that these files have no date.
- `tests/metadata_tests.cpp`: a comment only. The rows below it, files of zeros, stay.

## Where it meets D1B

D1B (PR 130, `0a52f319`) leaves the tag reader in the viewer's own process, and so does this packet: it adds no new place that parses files there. The reader takes bytes and depends on nothing in the app, so it can move with the others.

Both packets change `MetadataParser::parse` in `metadata_parser.cpp`. D1B turns it into `readMetadata`, and this packet adds six lines at the end of its `if (raw)` block. `git merge-tree` joins the two without a conflict. The joined code hasn't been compiled.

## Tests

`tests/raw_dates_tests.cpp` builds every file byte by byte:

- each format in both byte orders, against the same Exif block in a JPEG
- missing, blank, zero, impossible and short dates
- files that begin almost like one of the four (TIFF, BigTIFF, a camera profile, HEIC), which the reader leaves alone
- every file cut at every byte, once as the file's end and once as the read limit
- wrong offsets, huge lengths, loops and the limits on boxes and entries
- dates past the 64 KiB
- a folder of all four formats and others, sorted both ways with one read for each file

The reader works on bytes in memory and has no cancellation of its own. Cancelling between files is the existing code, which `meta_roles` covers.

### Fail-before evidence

A patch outside the repository builds in 44 faults, one at a time, and has 51 checks that must fail. Faults 1 and 2 switch the reader off, which is `main` today. The run is queued.

### Test output

Pending.

## Not verified

- **Real camera files: none was read.** The layouts come from public descriptions and not from samples. One or two files per camera are needed before the release.
  - CR3: [canon_cr3](https://github.com/lclevy/canon_cr3)
  - RAF: [libopenraw](https://libopenraw.freedesktop.org/formats/raf/)
  - ORF: [libopenraw](https://libopenraw.freedesktop.org/formats/orf/)
  - RW2: [ExifTool's tag list](https://exiftool.org/TagNames/PanasonicRaw.html) and [a change in another viewer](https://github.com/storytold/lightcraft/pull/3518)
- Whether real files have the date within the first 64 KiB. RAF and RW2 depend on where the camera puts its JPEG, and CR3 on `moov` being near the start. If it is further back, the order has no date and the panel may still show one.
- Where the date is expected in a real file, to compare with the user's samples:

  | Format | Expected place | Basis |
  |---|---|---|
  | CR3 | in the first few KiB: `moov` begins at byte 24, and `CMT2` at about byte 832 | the example in canon_cr3 |
  | RAF | in the first few KiB of the camera's JPEG, which is expected right behind the header of some hundred bytes | the header's layout is described; the JPEG's place is an assumption |
  | ORF | in the first few KiB: the main directory near the start, the Exif directory soon after | assumption |
  | RW2 | in the first few KiB of the camera's JPEG, which is expected soon after the main directory; the file's own Exif directory lies before it | assumption |

- The libraries in the project (Qt, libtiff) neither read nor describe these formats' dates.
- Windows, and the fuzz target with its new seeds.

## Decisions taken

- **One read, no second one.** The contract of the sort keys is one read of at most 64 KiB. The alternative is a second read at the JPEG's place.
- **Only the date.** Size and rating stay unknown, and the panel shows no other new row. The size in the JPEG's Exif block is the small picture's. Camera, lens, exposure and position would be new behaviour.
- **RW2: the JPEG's block first.** It is described as the fuller one. The alternative, the file's own directory first, would often lose the fraction of a second. If the JPEG has only blanks or zeros and the file's own directory has a real date, that one counts (review note 4).
- **RW2's main directory never goes to the general tag reader.** Its tags 1 to 7 are about the sensor, and that reader would take them for a GPS position.
- **A JPEG that is longer than the file** counts up to the file's end, so a file that was cut short keeps its date, as a JPEG file does.
- **A header-only reader**, so no target's list of sources changes.

## Answered by the lead

1. The order keeps its one read of up to 64 KiB. If the user's real files show the date further back, the lead decides again.
2. The panel shows only the date. Camera, lens, exposure and position for these formats belong to META-01-FULL.

## Open questions for the lead

None.
