# META-01-FULL review, part 1: PR 160

**Verdict: CHANGES REQUIRED at `12be91060d0c9602073d2f7e62babecaaf264ae7`.** Six findings block. One is a small file that can keep the metadata reader busy for minutes. The other five are lines in the new list that say something untrue about ordinary photos. Each fix is small and stays in files that the packet already changes.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this packet.
- **Reviewed:** `git diff 07f691a4e9c0ef6ba869a141d84db09a093d46e9 12be91060d0c9602073d2f7e62babecaaf264ae7`, with the handoff, the queue row and META-01. The base (PR 158) and part 2 (PR 161) are outside this review.
- **How:** by reading. Nothing was built or run. I ran two scripts of the repository: `tests/fuzz/corpus/generate.py --check` (the seeds match) and `pr_guard.py` against the base (no error). A short script found the three tables of tag names sorted and without doubles, as the binary search needs.

## Blocking

### B-1. One block can be parsed once for every directory entry

`src/app/metadata_parser.cpp:409-415`. This packet is the first to read XMP (0x02BC) and IPTC (0x83BB) out of a TIFF directory. Both cases run for each entry that has the number, and nothing remembers that a block was already read. Entries may all point at the same bytes.

- A TIFF file whose directory lies right behind the first 256 KiB gets a second read. So the parser has a 262,136-byte block and a directory with up to 16,384 entries (`kMaxTiffEntries`) at once. The file is about 460 KB.
- If each entry names that block as XMP, the parser decodes it, checks it, and parses it twice, 16,384 times. That is 4.3 GB of XML text, each part twice. By estimate this takes minutes.
- The caps don't stop it. `xmpWithinLimits` counts attributes and namespaces, and elements without either cost nothing. `itemsFull` needs rows, and such a packet makes none. For IPTC, `listIptc` has no limit on its work at all: past 512 tags it still decodes each field and only leaves out the row.
- The parser runs in the viewer process, one photo at a time (`viewer_controller.cpp`, `startMetadata`). Until it ends, no other photo gets its details. It can't be cancelled, and it runs on Qt's global thread pool, which the application waits for when it quits. So the window closes and the process stays.

This is what SAFETY-02's limit on the work per file is there to prevent. Wanted: each kind of block is read once per payload, or the bytes given to the XMP and IPTC readers are counted per file against a limit. Also a test with many entries on one block that checks the work (for example `rawTagCounts`), not the time, and a fuzz seed of that form.

### B-2. "Position" drops the decimals of the minutes

`src/app/metadata_parser.cpp:589` and `:610`, shown by `src/app/metadata_inspector_model.cpp:128`. The text is made from `trunc(deg)`, `trunc(min)` and `sec`. Many GPS units and programs store the minutes with decimals and the seconds as 0, which EXIF allows.

- 51°, 30.56', 0" is shown and copied as `51° 30' 0.0" N`. That is about 1 km from where the photo was taken. `record.latitude` is right.
- Seconds from 59.95 on are shown as `60.0"`.
- A file without the N/S or E/W tag gets "N" and "E", which the file doesn't say.

The text is older than this packet, but this packet puts it under the label "Position" as the photo's place. Wanted: degrees, minutes and seconds from the whole value, rounded once; no hemisphere that the file doesn't give (leave the line out, and the raw tags still show the numbers). The reference needs a field of its own: it is now kept in `gpsLatitudeStr`, and a reference that comes after the value replaces the whole text with "S". Rows for decimal minutes, for 59.96 seconds and for a missing reference.

### B-3. "Date taken" can be the date of the last change

`src/app/metadata_parser.cpp:429` puts DateTime (0x0132) into `dateTimeOriginal` if there is nothing else. EXIF defines that tag as the time when the file was changed. `src/app/metadata_inspector_model.cpp:121-122` shows it as "Date taken".

A scan, or an export without DateTimeOriginal, then says that it was taken on the day it was last saved. The Overview names the same value "Date / Time", which is true. Wanted: "Date taken" only from DateTimeOriginal, and DateTime under its own name, such as "Date changed". A row in `valuesReadAsOnACamera` with only 0x0132.

### B-4. IPTC text that isn't UTF-8 is broken in the labelled lines

`src/app/metadata_parser.cpp:928` still uses `QString::fromUtf8` for title, keywords, author, copyright and caption. The new `listIptc` (`:244`) uses `fileText`, which falls back to Latin-1.

For a photo from an older program, with the author "Müller" in Latin-1, the list says "Author: M�ller" and, in the raw tags of the same list, "Byline: Müller". City and headline are right, title and caption aren't. Copying the line copies the broken name. Wanted: `fileText` there too, and a test with such a dataset for one of the five fields.

### B-5. A PNG is said to have no details when they just weren't read

`src/app/metadata_parser.cpp:1031-1034`. When the picture data (`IDAT`) goes on past the first 256 KiB, the loop ends and sets nothing. PNG allows `eXIf`, `iTXt` and `tEXt` behind the picture, and common programs write them there. Most photos saved as PNG are larger than 256 KiB.

Such a file shows "This photo has no EXIF, IPTC or XMP." (`metadata_inspector_model.cpp:110`), which is false. The handoff promises the opposite: the list says when more is in the file than is read. WebP and TIFF got a second read for just this case. Wanted: either step over the chunks by their headers within the second 256 KiB, as `webpDetails` does, or a true sentence for a file whose rest wasn't looked at. And a PNG row in `detailsBehindThePicture`.

### B-6. The small picture's orientation replaces the photo's

`src/app/metadata_parser.cpp:398-404` runs for every main directory in the chain, so IFD1, which describes the small picture, overwrites IFD0. Programs that turn a photo often set the orientation in IFD0 to 1 and leave the old value in IFD1.

For a photo with 1 in IFD0 and 6 in IFD1, the new line says "Orientation: Rotated 90° CW (6)". `setRecordOrientation` also swaps the display size, so "Size" shows width and height the wrong way round. The other way, an upright small picture hides the line of a photo that is turned. Make, model and software come from the last directory in the same way.

The overwriting is older than this packet, but the line "Orientation" is new, and "Size" stands beside it. Wanted: the fields of the photo only from IFD0 and its Exif and GPS directories; the other directories only in the raw tags. A row with a different orientation in IFD1 that checks both lines.

## Not blocking

1. **A file that can't be opened** has `known == false`, so a JPEG without read permission says "EXIF, IPTC and XMP aren't read from this type of file."
2. **A long EXIF text is cut without a mark.** `TiffReader::string` stops at 4,096 bytes, so `displayText` never sees that there was more and adds no "…". IPTC and XMP do show it.
3. **The position in a block of 512.** `known(tag("GPS", …))` and the sign of the altitude come from the list of raw tags. If 512 tags come before the GPS directory, a place below the sea reads as above it. No ordinary file does that. A field in the record would be safer.
4. **Altitude in the two views.** The Overview still shows a place below the sea without saying so, and the list shows it right.
5. **Exposure compensation 0/0** is shown as `+0.0 EV`. Every other value with a zero below the line has no line.
6. **One decimal** isn't enough for f/0.95 and f/1.25, which read as about f/0.9 and f/1.2. As before this packet.
7. **The scroll position is lost after a photo that lacks the line.** The line that was chosen is kept (`rowKey`). The line at the top isn't: when the list leaves such a photo it stands at its beginning, and `onAboutToRefill` (`ui/MetadataInspector.qml:29-31`) then empties `topKey`. With the focus in the list, the chosen line is at least brought back into view. Someone who scrolled with the mouse starts at the top again. The test checks only `inView` on the way back.
8. **Which source wins.** The first one in the file does, field by field. City can come from IPTC, where it ends after 32 bytes, and the country from an XMP that says something else. The usual guidance (MWG) prefers XMP unless the IPTC block was changed later. Worth a line under "Decisions taken".
9. **IPTC lengths in the extended form** (from 0x8000 on) are read as a plain length, so a sound file is called damaged. They are rare. Memory is safe.
10. **A blank time offset** (`"   :  "`) leaves a ":" behind the date.
11. **Cameras' own descriptions** such as "SONY DSC" don't end in "DIGITAL CAMERA" and are shown as the caption.
12. **The rider in the queue row** (F-123, a deadline for a stalled metadata read) is neither done nor named in the handoff. It is the lead's decision. A read that hangs on a dead network drive has the same effect as B-1.

## Looked at and found right

- **Bounds.** Offsets and lengths are 64-bit and compared without adding. That holds for the second part of a TIFF file, the Photoshop resources, the colour profile, the PNG and WebP chunks and the IPTC fields. Directory cycles end through `visited`, and each loop moves forward. A count of 0xFFFFFFFF fits. Raw tags take at most 512 per block and 4,096 characters each.
- **XMP.** A DTD is refused, so there are no entities of its own. Depth, path length, attributes and namespaces are limited for one pass.
- **Text.** All new text elements are plain text. Names and values are cleaned in both views and on the clipboard. Nothing new writes to a log or to the diagnostics text.
- **Values.** 1/0 and 0/0 give no shutter, aperture or focal length. Times from 0.3 s on read as seconds. An ISO above 65535 comes from the tag that has it. The sign of the exposure compensation is right.
- **Viewing first.** One read at a time on a worker, only the newest photo waits, and a result of an older photo is dropped. The list has rows only while it is on the screen, and its work on the UI thread is bounded by the caps.
- **Keys.** The list takes its own keys before the window's shortcuts and leaves Left and Right alone. The chosen line is found again behind a photo that doesn't have it, and it keeps its place on the screen between two photos that have it (but see note 7).
- **The panel in its own window.** The panel is moved there as it is, so its list and its state stay. That window's shortcuts are ordinary ones, so the list's own keys come first there too, and Left and Right go to the photo while it has the keys. By reading only: the new tests use the docked panel.
- **SAFETY-02's check.** `everyTextElementIsLiteral` reads every QML file in `ui/`, so the new file is covered, labels included.
- **The shared header.** The additions are fields and one property. The grid keeps `MetaKeys` for its files, not `MetadataRecord`, so 100,000 photos cost nothing more.
- **Building.** I found no compile, MOC or QML error for GCC or MSVC. Part 1 doesn't name anything of part 2. The new sources join `glancelot_platform` also without tests. `metadata_fuzz` needs no new source, because the two new headers it uses have no source file.
- **Tests.** No fixed sleep outside the pictures, and deadlines of 15 s. By reading, each test can fail for the reason it names.

## Unverified

- Everything that needs a compiler or a run: the build of part 1 alone, the fuzz target, the tests, and the 39 faults (none has been seen to fail yet).
- The time in B-1 is an estimate from the sizes. The sizes come from the code.
- The list in the panel's own window, and its keys there.
- 540x360 at 200 percent has a test for cut-off text, also right to left. High contrast is tested only at 1280x800 and 100 percent, not together with the small window.
- The look of the list, a screen reader, real camera files, and Windows.
