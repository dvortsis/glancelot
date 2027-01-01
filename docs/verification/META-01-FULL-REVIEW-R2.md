# META-01-FULL review, round 2: PR 160 and PR 161

| Part | Head | Verdict |
|---|---|---|
| 1, PR 160 | `61a3783819efa721555698e88045ffd90663c23a` | **CHANGES REQUIRED** (B-1) |
| 2, PR 161 | `aa7b3e72abb0cb76532349c3d9869931ebe6c027` | **CHANGES REQUIRED** (B-2, and B-1 through part 1) |

These verdicts are for the heads above. The last section, "Confirmation", has those for the fixed heads.

Both findings are small, and each needs a line or two and a test row. The six findings of the first round are fixed, except for one remainder of the first of them, which is B-1 here.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this and didn't write the first review.
- **Reviewed:** part 1, `git diff 12be9106 61a37838`; part 2, `git diff 61a37838 aa7b3e72`. `src/app/metadata_parser.cpp` was read as a whole, as someone who wants to break it. PR 149 (`22fac22f`) is approved already; of it I read only what the merges changed.
- **How:** by reading. Nothing was built or run. I ran `tests/fuzz/corpus/generate.py --check` (the seeds match), `pr_guard.py` for both parts (no error but the known one about the queue row of RAW-DATES), and short scripts for the numbers below.
- Line numbers are those of `aa7b3e72`.

## Blocking

### B-1 (part 1). Photoshop resources are searched without counting against the budget

`src/app/metadata_parser.cpp:321-336`. `readPhotoshop` counts 12 bytes for each resource that begins with `8BIM`. Its last line then looks through all that is left, byte by byte, and that isn't counted. A block that doesn't begin with `8BIM` costs nothing at all and is looked through from end to end.

- `firstTime` remembers a block by its place. Entries that each start one byte further on are all "first".
- A TIFF file of 458,758 bytes is enough: behind the header its first 256 KiB are zeros, and its directory lies right behind them with 16,384 entries of 0x8649, each from one byte further on. That is 4,160,626,688 bytes looked at, about 4,000 times the budget.
- By estimate this takes seconds, not minutes, and the stop still works, because each entry asks for it. So it is much milder than B-1 of the first round. It is the same gap, though, and the handoff and `metadata_payload.hpp:31` promise one budget for all blocks "whatever its directories say".

Wanted: count the whole block when `readPhotoshop` begins, as `readIptc` and `parseXmpPayload` do (`spend(record, work, size, 0)`). The IPTC block inside it then counts twice, which an ordinary file can afford: at most half of 1 MiB. And a row in `theWorkHasALimit` with `namedOften(0x8649, QByteArray(60000, '\0'), 300, 1)` that expects `leftOut`. It fails today, because nothing but the directory is counted.

### B-2 (part 2). A RAF file can be said to have no details when its picture wasn't found

`src/app/metadata_parser.cpp:1027-1032`. The header of a RAF file says where the camera's JPEG is. There are two cases in which nothing is read and nothing is noted: the place can be read but no JPEG begins there, and the header gives a length of 0. `known` is then true, there are no raw tags, and no note is set.

The list says "This photo has no EXIF, IPTC or XMP." (`metadata_inspector_model.cpp:107`), although the file goes on for megabytes that nobody looked at. No real RAF file has been read yet, so a layout that we don't know is the likely way to get here.

Wanted: after the blocks, `record.unseen = true` if there are no raw tags and the file is longer than what was read (`file.here < file.length`). The note then says that only the beginning was read. And rows for both cases in `aRawFileThatIsDamagedOrTooLong`, which check the note too. The helper `raf` there puts the picture where the header says, so a row has to overwrite the place (byte 84) or the length (byte 88) in a good file, and give a file size beyond the bytes it has.

## The questions of this review

**1. The parser under attack.** Apart from B-1 I found no work that grows out of proportion.

- *XML.* Both passes over a packet are linear in its size, and the packet is counted before it is decoded. The path of a property is limited to 256 characters before the next level is added. Names, attributes and namespace lookups have their limits over the whole file. Deep nesting isn't recursive.
- *IPTC* joined over segments is at most one read long, and is counted once as a whole and once for each field. The checksums are made once for each block.
- *PNG.* The second read takes at most 256 KiB beside the headers, looks at no more than 4,096 chunks, moves forward by at least 12 bytes, and asks for the stop before each.
- *CR3.* A size of 0 (up to the end) and of 1 (a 64-bit size follows) are read as the format means them. A size smaller than the box's own start, a 64-bit size with the top bit set, and a box longer than the one around it end the search as damage. Each box moves it forward by 8 bytes or more, and there are at most 64 on each level.
- *RAF, RW2, ORF.* Each place is compared with the length of its block without adding first. The length of a picture is cut to the file before it is used, and a negative length gives an empty block. Both byte orders go through the same checks.
- *Recursion.* A RAW file leads to a JPEG at most once. A JPEG whose bytes 4 to 11 read `ftypcrx ` would be taken for a CR3, which leads to no JPEG, so it ends there.
- *The stop* is looked at before each entry, field, resource, chunk of the second read and XML token. The loops without it (steps over JPEG segments, zeros behind IPTC) pass over one read at most.

**2. Values and labels.** Right, as far as reading can tell.

- *Positions* are rounded once: 51° 30.56' is `51° 30' 33.6"`, 59.96 seconds are the next minute, and 50° 59' 59.96" is 51°. Without both directions there is no `hasGps`. In the main directory of an RW2, tags below 0x20 are only listed.
- *Dates.* "Date taken" comes only from DateTimeOriginal, and DateTime is "Changed". For the four RAW formats the date and its offset are overwritten with what PR 149's reader chose, also when it chose none.
- *Encodings.* The table for Windows-1252 agrees with Python's in all 32 places; the five undefined bytes become a visible mark. For 1:90 see note 2.
- *IPTC and XMP.* The code does what the handoff says in all three cases: no checksum, one that fits, one that doesn't. It is a sensible order. That it is the Metadata Working Group's own, above all without a checksum, I couldn't confirm from a source.
- *The small picture.* IFD1 and what follows it is only listed. For the RAW formats the orientation is reset and the size never set.

**3. The changed tests** say what is right, not only what the code does. `xmpPrecedence` now has the same answer for both orders in the file, which is the order that the handoff sets for a file without a checksum, and better than an answer that depends on the order of the blocks; `whoseValueCounts` has the case that turns it round. In `metadata_safety`, 4,294,967,295 degrees are no place on earth.

**4. The controller.** The stop can't cost the photo on screen its details. `loadMetadata` and `cancel` count `metadataGeneration` up before they ask for the stop, and a record is shown only if its number is the current one. So a read that is stopped would have been dropped anyway. Each new read gets a stop of its own. The third place is the destructor.

**5. A large PNG with its details at the front.** Easy, and true as silence. The condition is in `metadata_inspector_model.cpp:104`. I would leave the note out only if EXIF or XMP was found: `record.unseen && record.rawTagCounts[0] + record.rawTagCounts[2] == 0` (EXIF and XMP).

- Not for any text field. Many programs write a field such as "Software" at the front, and the EXIF behind the picture would then be missing without a word.
- The list then says nothing about the rest, and it still never says "none". It doesn't say that it is complete either.
- It needs one row each way: EXIF at the front and more than 4,096 chunks, without the note; only a text field at the front, with it.

**6. `display_text.hpp` for other names.** Emoji sequences, skin tones, flags, Arabic, Persian and Indic joining all survive: the joiners U+200C and U+200D and the variation selectors aren't touched. Overrides and control characters become a visible mark. Before it is used elsewhere:

- No test row holds this. Add a family emoji, a Persian word with U+200C and a Hebrew name with digits.
- The comment "nothing hides in a name" isn't true for U+200B, U+2060, U+00AD and U+206A to U+206F, which stay and can't be seen.
- Isolates and embeddings (U+2066 to U+2069, U+202A to U+202C) also become marks. They are legal in Arabic and Hebrew text, which stays readable but gets boxes in it.
- Right-to-left marks are dropped, blanks at both ends are cut, and long names are shortened. So the result is for showing only. It must never be used or copied as the name of the file.

**7. The merge by hand** was compared with both parents. The reader of PR 149 keeps its behaviour; only the step that finds Canon's box became a function. The old lines that set the date in `readMetadata` are gone, and `parseCameraRaw` does the same for the same files. The switch `sensorTags` was replaced by part 1's rule for tags below 0x20, which covers it. One `ParseWork` now goes through all blocks of a RAW file, so the budget and the stop hold there too. The fuzz target and its corpus have both sides.

**8. Compile errors:** none found for GCC or MSVC, in the code or in the tests.

## Not blocking

1. **CR3 and XMP** (part 2). A CR3 file keeps its XMP in a box of its own at the top level (`uuid` be7acfcb-97a9-42e8-9c71-999491e3afac). It is neither read nor mentioned, while the handoff says that the list names what isn't read. Reading it is `findBox` and `parseXmpPayload`; otherwise it belongs under the limits in the handoff. The same goes for the XMP in an RW2's main directory, which is skipped if the JPEG has Exif.
2. **IPTC that says UTF-8 but isn't** (`:288`). `fromUtf8` then shows broken characters. `fileText` tries UTF-8 first and gives the same for good text, so it can be used for this case too.
3. **"Has more" where "may have" is meant.** `:1037` sets `leftOut` if Canon's box wasn't found, and `:1122` if the read ended before the picture. Nobody knows whether there is more, so `unseen` fits better.
4. **Stepping over a PNG reads it.** `:1264` uses a file with Qt's buffer of 16 KiB. With chunks of 8 KiB each refill brings in the next two headers and nearly all between them, so up to 32 MiB of the picture are read once more. That counts on a slow network drive. An unbuffered open would read only the headers. The stop works in between.
5. **XMP that breaks off before its first element** (`:388`) is neither damaged nor listed, so a photo with nothing else "has no EXIF, IPTC or XMP".
6. **Filling bytes in a JPEG** (`:1085-1095`). A marker may have more than one 0xFF in front of it. The parser takes the second one for the marker and the next two bytes for its length, so it reports damage or jumps about 64 KiB ahead, past the EXIF. `jpegDate` steps over them. The row "RAF, other segments and padding first" in `raw_dates_tests.cpp` has such a file, but checks only the date: by reading, its camera would be missing and the list would say "damaged". Wanted: `if (marker == 0xFF) { ++pos; continue; }` and a row that checks the camera. Such files are rare.
7. **A comment that is out of date:** `tests/metadata_tests.cpp`, at the rows for ORF to CR3, says that only the date of these files is read.

## Unverified

- Everything that needs a compiler or a run: both builds, all tests, the fuzz target, and the faults.
- The time in B-1. The number of bytes comes from the limits in the code.
- The Metadata Working Group's order for IPTC and XMP.
- Files of real cameras. The places of the blocks were compared with what is publicly known of the formats, not with files.
- The look of the list, a screen reader, and Windows.

## Confirmation

| Part | Head | Verdict |
|---|---|---|
| 1, PR 160 | `7003ffbe279c4e346c3db04fbba2a624bf7dc426` | **APPROVED** |
| 2, PR 161 | `8301d4e6421632040fa7a0d48649fee749374c64` | **APPROVED** |

Both blocking findings and all seven notes are fixed. I found no new blocking problem.

- **Reviewed:** part 1, `git diff 61a37838 7003ffbe`; part 2, `git diff aa7b3e72 8301d4e6`, with the merge `858ba089` compared with both parents. Line numbers are those of `8301d4e6`.
- **How:** by reading. Nothing was built or run. `generate.py --check` passes. `pr_guard.py` has no error for part 1, and for part 2 only the known one about the queue row of RAW-DATES.

**B-1 is fixed.** `readPhotoshop` gets its block from `takeBlock`, which counts all of it first. The new 0x8649 row has a control with a tag that isn't a block: by my count about 880,000 bytes, which is under the limit. So the row fails if only the entries count.

**B-2 is fixed.** If no raw tag was found and the file goes on behind the read, `unseen` is set (`:1103`). That covers all four formats. Both RAF cases have a row, and the rows check the note too.

### The five points

**1. Counted blocks.** I found no way left to look at a block without counting it.

- The readers of EXIF, IPTC, Photoshop resources, XMP and colour profiles take a `CountedBlock` and stay within its size. Its constructor is private, and only `takeBlock` uses it. A PNG text is counted before its keyword is looked for.
- The IPTC inside Photoshop resources, and the XMP inside a PNG text, are counted again when they are read again. The XML reader goes over its text a fixed number of times.
- Each value in a directory is counted up to 8,192 bytes, whatever its type. The code reads about as much of one: at most ten bytes more, for a comment in two-byte characters.
- Two things are limited in another way: the steps from one header to the next, which pass over one read at most, and the second part of a TIFF file, which isn't counted as a block although every value and block in it is.
- The class can't stop someone from using a pointer from `TiffReader::at` directly. No code does that beyond those 8 KiB. So "a block that isn't counted doesn't compile" in the handoff is true for these readers, not for every possible line.

The budget of 1,048,576 bytes is not too tight for ordinary photos. Worked out from sizes that I assumed, not from files:

| Photo | Counted |
|---|---|
| JPEG from a phone: EXIF of 64 KiB with a maker's note of 40 KiB, XMP of 64 KiB, a small profile | about 142,000 |
| JPEG from Lightroom: EXIF of 30 KiB, a full XMP segment with history, 40 KiB of Photoshop resources that are nearly all IPTC, a profile of 3 KiB | about 191,000 |
| TIFF with a profile of 1 MiB, XMP of 200 KiB and IPTC of 30 KiB | about 531,000 |
| The most for a TIFF whose blocks don't lie over each other | about 820,000 |

A profile of 1 MiB fits into neither read of 256 KiB. So it isn't read, it costs 12 bytes, and it takes nothing from the other blocks. Its name isn't shown, as before. In a JPEG, PNG, WebP or CR3 file each byte of a block counts at most about twice, so one read stays near half of the budget. Extended XMP in a JPEG isn't read and isn't counted; the list says that there is more.

**2. Marks of direction.** The pairing is right. What begins a part goes on a stack, an end counts only for the last one that is open, and all others become a visible mark. So each line of the result has complete pairs, one inside the other. That also holds after the cut at 4,096 characters and after the 64th line break, and `displayLine` may join the lines. The cost is linear. The expected texts of the new rows agree with the code, followed by hand.

**3. `parseCameraRaw`.**

- *CR3.* The XMP box is looked for at the top level and by its full id. A box that goes on behind the read is "has more", and no box so far is "may have more".
- *RW2.* If the JPEG has Exif, only the XMP is taken from the main directory; otherwise the whole directory is read, XMP included. Many entries for the same packet count each time, so they end at the budget.
- *Notes.* They follow from what was really read. The rows agree with the code.
- *The merge.* The conflict was in `parseTiffPayload` and the steps beside it. Both sides are there: the counted block, and the name of the directory with the mark of its own.
- *The date of PR 149 still wins.* It and its offset are set after all blocks, XMP included, also when that reader chose none. Nothing after that changes them. Orientation is reset at the same place.

**4. `shared_file_read.hpp`.** The mode has a default, which is the old value, and no other caller gives one. On Windows the mode goes to `QFile::open` with the descriptor; the sharing flags of `CreateFileW` are untouched. The three lines are justified in the handoff.

**5. Filling bytes.** Each step goes forward by one byte, and the loop ends with the bytes that were read. So it is bounded by one read and can't stand still. The date reader of PR 149 does the same.

**Compile errors:** none found for GCC or MSVC, in the code or in the tests.

### Not blocking

1. `display_text.hpp:12-16` drops the usual hidden characters, but not all: U+115F, U+3164, U+FFA0 and U+E0100 to U+E01EF stay, and so does any number of tag letters behind a black flag. The comment at `:23` says that characters that can't be seen are dropped. Either name these as exceptions or drop them before the function is used for other names. It does no harm here: the text is shown or copied, and never used as the name of a file.

### Still unverified

- Everything that needs a compiler or a run, as above. The test of the PNG headers runs on Linux only, so how little is read on Windows is not measured.
- Files of real cameras, above all the place of XMP in CR3 and RW2.
- The Metadata Working Group's order. The handoff now says so itself.
