# META-01-FULL: all details of a photo

| | Part 1 | Part 2 |
|---|---|---|
| What | the list of all details, for JPEG, TIFF, PNG, WebP and TIFF-based RAW files | camera, lens, exposure and position of CR3, RAF, ORF and RW2 |
| Branch and PR | `claude/meta-01-full`, PR 160 (draft) | `claude/meta-01-raw`, PR 161 (draft), on part 1 |
| Base | `07f691a4e9c0ef6ba869a141d84db09a093d46e9` (`claude/d2-capability`, PR 158) | `e6792697ce9e388ade0dd8155281bc016242ee89` (part 1), with `22fac22ff84de72d0e756c8de47f779554067234` (`claude/raw-dates`, PR 149) merged in |
| Code and tests | `e6792697ce9e388ade0dd8155281bc016242ee89` | `13c204461e3473b6e13720e1abb855f8da54c6b8` |
| Reviewed before | `12be91060d0c9602073d2f7e62babecaaf264ae7`, changes required | not yet |

Later commits change only this document and the queue row.

**Nothing has been compiled or run yet.** Five Linux runs wait in the line of the gate machine; they are listed under "Output".

Part 2 is a branch of its own because both parts together are over 2,500 lines.

## What a person sees

The information panel (**I**) has a switch with two parts, "Overview" and "All details". The first is the panel as it was. The second is a list:

1. Photo: camera, lens, focal length, aperture, shutter speed, ISO, date taken, size
2. Place, author and rights, caption and keywords, colour, more
3. Raw tags, folded, in up to four blocks (EXIF, IPTC, XMP, text). Each tag has its number, name and value.

- Values read as on a camera: `1/250 s`, `f/2.8`, `35 mm`. What a file doesn't say has no line.
- Up, Down, Home, End, Page Up and Page Down move. Enter or Space copies the line, or folds and unfolds a heading of raw tags. Ctrl+C copies a line, or the whole section on a heading. Left and Right still change the photo.
- The next photo shows the same line at the same place, with the same blocks unfolded.
- The list says so when a block is damaged, when more is in the file than is read or listed, when only the beginning of a file was read, when a file can't be read, when a photo has no details, and when this type of file isn't read.
- "Date taken" is only that. The date of the last change has a line of its own, "Changed", if it differs.
- A position without N or S, E or W shows its numbers with "(direction not given)".

## Limits and safety

- The panel reads on the existing background worker, one file at a time, after the photo is shown. Only the newest photo is waiting. Photos that were only passed aren't read.
- One read of at most 256 KiB. A WebP, PNG or TIFF file whose details lie behind the picture gets more reads, within a second 256 KiB. On the way there, at most 64 chunks of a WebP and 4,096 of a PNG are stepped over by their headers.
- **One budget for the whole file:** 1 MiB of blocks and texts looked at, and 16,384 entries of EXIF, IPTC, Photoshop and PNG text together. A block that is named again is read once. Blocks that lie over each other count each time. The camera's JPEG inside a RAW file uses the same budget. Over it, the list says that there is more.
- A read ends when its photo is passed: the controller asks it to stop, and the parser looks at each entry and block. A read that the system itself holds, as on a dead network drive (F-123), can't be ended this way. **F-123 is done in E1B, PR 153.**
- 512 raw tags for each block; what comes after them is counted. The caps of SAFETY-01 on entries, directories and XMP stay.
- A value has at most 4,096 characters and 64 line breaks. Control characters, and characters that turn the direction of text, become a visible replacement mark. All text is shown as plain text.
- The position is shown as it is in the file. No map, no network. Nothing of the details goes into a log or the diagnostics text.
- The model makes no rows while the list isn't on the screen, and the view makes only the rows that are visible.

## Part 2: where the details are

It uses the block finder of `src/app/metadata_raw_date.hpp` (PR 149) and the panel's own tag reader.

| Format | Place |
|---|---|
| CR3 | Canon's boxes `CMT1` (main), `CMT2` (Exif) and `CMT4` (position) |
| RAF | the camera's JPEG, read like any JPEG |
| ORF | the main directory and what it leads to |
| RW2 | the camera's JPEG; the file's own directories if that has no Exif |

- In an RW2, the lowest tags of the main directory are about the sensor. They are listed as raw tags. Only a GPS directory gives a position.
- The size and the orientation in these blocks are about the small picture. They stay unused.
- The date is the one that PR 149 chooses, always DateTimeOriginal.

## Files

Granted and changed: `ui/MetadataInspector.qml`, `ui/MetadataHud.qml`, `src/app/metadata_inspector_model.*`, `src/app/metadata_parser.cpp`, `include/glancelot/metadata_model.hpp` (added fields only), `tests/metadata_inspector_ui_tests.cpp`, `cmake/MetadataInspectorTests.cmake`, one line in the root `CMakeLists.txt`, `translations/glancelot_en_XA.ts`, the fuzz target with its corpus, this packet's queue row, this document. `ui/Main.qml` and `cmake/ViewerSources.cmake` were granted and aren't changed.

Not named in the grant:

| File | Why |
|---|---|
| `src/app/metadata_model.cpp` | the new property `details`, and the switch for its work |
| `src/app/metadata_payload.hpp` | declares what the parser reads behind the first bytes |
| `src/app/display_text.hpp` | new: makes text from a file safe to show. It depends on nothing else here, so that other places can use it later |
| `src/app/metadata_text.hpp`, `src/app/metadata_tag_names.hpp` | new: decoding of text fields, and the names of tags |
| `src/app/viewer_controller.cpp`, 7 lines | the stop for a read whose photo was passed; asked for by the lead after the review |
| `tests/metadata_inspector_tests.cpp`, `tests/metadata_inspector_test_support.hpp` | tests without a window, and the generated files |
| `tests/metadata_tests.cpp`, `tests/metadata_safety_tests.cpp` | expected texts: exposure time and focal length read as on a camera; XMP before IPTC; no position for 4294967295 degrees |
| `src/app/metadata_raw_date.hpp` (part 2) | the step that finds Canon's box is a function of its own now; the date reader calls it |

## Where it meets other open branches (`git merge-tree`, part 1)

- PR 153 (E1B): no conflict.
- PR 134 (C2A) and PR 157 (C3 view): conflicts only in files that already conflict with the base PR 158. This packet adds none.
- PR 149 (RAW-DATES): conflicts in `metadata_parser.cpp` and the fuzz files. They are resolved in part 2, so **land PR 149 before part 2**. A conflict resolution in code needs a reviewer.
- PR 24 (GPS hand-off, an old base): conflicts in `CMakeLists.txt`, `cmake/ViewerSources.cmake`, the command registry and `metadata_parser.cpp`. Its position comes from `latitude` and `longitude`, which are set only together with `hasGps`.

Until PR 149 is on the base, `guard` is red on PR 161: it reports the queue row of RAW-DATES, which is PR 149's own change.

## The review of part 1 (`docs/verification/META-01-FULL-REVIEW.md` on `claude/review-meta1`)

| Point | What changed | Test, in `metadata_inspector` |
|---|---|---|
| B-1 | the budget, blocks read once, the stop | `aBlockIsReadOnce`, `theWorkHasALimit`, `aReadOfAPassedPhotoEnds`; with a window `photosThatAreOnlyPassedAreNotRead` |
| B-2 | the position is rounded once from the whole value; no direction that the file doesn't give | `valuesReadAsOnACamera` (8 rows), `aPositionNeedsBothDirections` |
| B-3 | DateTime is "Changed" | `valuesReadAsOnACamera` (3 rows) |
| B-4 | one reader for both lists: the coding that 1:90 names, else UTF-8, else Windows-1252 | `iptcText`, `longIptcBlocks` |
| B-5 | PNG files are searched behind the picture; two new notes; packed PNG text and unknown Photoshop resources count as "more" | `detailsBehindThePicture`, `aPngFileThatGoesOn`, `aFileThatCannotBeRead` |
| B-6 | the photo's fields come only from the main directory and its Exif and GPS directories | `theSmallPictureChangesNothing` |

Of the notes: 1 to 10 and 12. Note 11 (descriptions such as "SONY DSC") stays as it is.

**Who else uses the date of B-3:** sorting and grouping by date taken don't. They read DateTimeOriginal themselves (`metadata_keys.cpp`), so their order doesn't change. Only the "Date:" line of "Copy summary" used the old fallback. It now has no date for a file that gives only the last change.

Part 2 follows the same six points: `rawFilesFollowTheSameRules`.

## Tests

- `metadata_inspector` (no window): order of the sections, each type of value, the blocks of each format, limits, damaged files, cleaned text, copying, folding, the same line in the next photo, the pseudo-locale. Part 2 adds the four RAW formats, whole and damaged.
- `metadata_inspector_ui`: 600 tags listed by section with the note about the rest; a raw tag reached and copied by keyboard, with accessible names; the photo doesn't wait for damaged details or for more than 256 KiB; photos that were only passed aren't read; SAFETY-02's check of all text in the window; nothing is cut off at 540x360, 200 percent, high contrast and right to left.
- `metadata_fuzz` covers the new parser code, with twelve new seeds over both parts (four of them from PR 149).

### Fail-before evidence

A patch outside the repository builds in 60 faults (45 without a window, 15 with one), each behind a switch, and has two control runs that must pass. The run is queued. **No fault has been seen to fail yet.**

### Output

Pending.

| Run | Commit | Log |
|---|---|---|
| Part 1 alone: the application and its own four test programs | `e6792697` | `meta1-e6792697.log` |
| Both parts: targeted tests, 24 programs | `13c20446` | `meta-13c20446.log` |
| Faults | `13c20446` | `meta-13c20446-faults.log` |
| Pictures: light, dark, 540x360, 200 percent, high contrast, a long list, a damaged file | `13c20446` | `meta-13c20446-shots.log` |
| The corpus, then 150 s of random changes to it, with gcc's address and undefined-behaviour checks | `13c20446` | `meta-13c20446-replay.log` |

**The last run is no libFuzzer run.** The gate machine's container has no clang, so `metadata_fuzz` can't be built there. The replay runs the same function on the same files, without guidance by coverage.

A plan for the Windows machine is with the lead.

## Decisions taken

- **A view in the panel, not a dialog.** The photo stays visible and `ui/Main.qml` needs no line. Alternative: a window of its own.
- **One read for both views.** A second reader would read each file twice.
- **A limit for each block.** Camera Raw can write hundreds of XMP settings. With one limit for all they would push out the others.
- **Left and Right stay with the window.** Folding is on Enter, so that stepping through photos never stops in the list.
- **The copy button shows only under the pointer.** Otherwise it would cover the value of the line that the keyboard chose.
- **Cameras' own descriptions** such as "... DIGITAL CAMERA" are only in the raw tags, not in the caption.
- **A position of "0/0"** means that the camera had none, so there is no line for it. The same holds for an altitude and an exposure compensation.
- **IPTC and XMP that disagree:** XMP counts, unless the checksum beside the IPTC block says that IPTC was changed later. That is the order of the Metadata Working Group. Before, the first one in the file counted. EXIF's author and copyright come before both if they stand first, as before.
- **A PNG of more than about 32 MiB** says that only its beginning was read, even if its details are at the front, because it can have more at its end. Most programs write chunks of 8 KiB, and 4,096 headers are read.
- **An altitude below the sea** has a minus in the Overview, and words in the list.
- **The aperture has two decimals below f/2,** such as f/0.95 and f/1.25.
- **The list goes back to where it was** after a photo that lacks the line at its top, unless the person moved it there.
- **Two notes, not one:** "damaged" for what can't be read, "more than is read here" for what lies past a limit.

## Open questions for the lead

None. Decided on January 1, 2027: details of HEIC, AVIF and JPEG XL come in 1.1, and the list says until then that they aren't read. The bit depth stays "unknown", because D2's data doesn't have it.

## Not verified

- Everything that needs a build: no compiler has seen this code.
- **`metadata_fuzz` itself**, with clang: no build yet. The hosted `fuzz-smoke` does it when the pull request is ready.
- **Files of real cameras: none was read.** The RAW layouts come from public descriptions. Sample files are needed before the release.
- A screen reader. Names and roles are set and tested as properties only.
- How the list looks. The lead looks at the pictures.
- Windows.

## Design check

Read: application-interface-design, layout-spacing, layout-grids, typography-ui and design-review. By reading the source, the list uses the panel's theme colours, text sizes and spacing. Its rendered look is unverified until the pictures exist. The memory service's tools weren't available in this session.
