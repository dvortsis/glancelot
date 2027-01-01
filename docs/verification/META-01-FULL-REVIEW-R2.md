# META-01-FULL review, round 2: PR 160 and PR 161

| Part | Head | Verdict |
|---|---|---|
| 1, PR 160 | `61a3783819efa721555698e88045ffd90663c23a` | **CHANGES REQUIRED** (B-1) |
| 2, PR 161 | `aa7b3e72abb0cb76532349c3d9869931ebe6c027` | **CHANGES REQUIRED** (B-2, and B-1 through part 1) |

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
