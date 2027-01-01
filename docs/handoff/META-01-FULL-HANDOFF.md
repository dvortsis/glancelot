# META-01-FULL: all details of a photo

| | Part 1 | Part 2 |
|---|---|---|
| What | the list of all details, for JPEG, TIFF, PNG, WebP and TIFF-based RAW files | camera, lens, exposure and position of CR3, RAF, ORF and RW2 |
| Branch and PR | `claude/meta-01-full`, PR 160 (draft) | `claude/meta-01-raw`, PR 161 (draft), on part 1 |
| Base | `07f691a4e9c0ef6ba869a141d84db09a093d46e9` (`claude/d2-capability`, PR 158) | `5c14f4a9ab93ea9deb488c22460e03252f0390e8` (part 1), with `22fac22ff84de72d0e756c8de47f779554067234` (`claude/raw-dates`, PR 149) merged in |
| Code and tests | `5c14f4a9ab93ea9deb488c22460e03252f0390e8` | `3552273a7b1ff10de7b1703e4a297634138913fe` |

Later commits change only this document and the queue row.

**Nothing has been compiled or run yet.** Three Linux runs of `3552273a`, which holds both parts, wait in the line of the gate machine. Part 1 alone isn't queued.

Part 2 is a branch of its own because both parts together are over 2,500 lines.

## What a person sees

The information panel (**I**) has a switch with two parts, "Overview" and "All details". The first is the panel as it was. The second is a list:

1. Photo: camera, lens, focal length, aperture, shutter speed, ISO, date taken, size
2. Place, author and rights, caption and keywords, colour, more
3. Raw tags, folded, in up to four blocks (EXIF, IPTC, XMP, text). Each tag has its number, name and value.

- Values read as on a camera: `1/250 s`, `f/2.8`, `35 mm`. What a file doesn't say has no line.
- Up, Down, Home, End, Page Up and Page Down move. Enter or Space copies the line, or folds and unfolds a heading of raw tags. Ctrl+C copies a line, or the whole section on a heading. Left and Right still change the photo.
- The next photo shows the same line at the same place, with the same blocks unfolded.
- The list says so when a block is damaged, when more is in the file than is read or listed, when a photo has no details, and when this type of file isn't read.

## Limits and safety

- The panel reads on the existing background worker, one file at a time, after the photo is shown. Only the newest photo is waiting. Photos that were only passed aren't read.
- One read of at most 256 KiB. A WebP or TIFF file whose details lie behind the picture gets more reads, within a second 256 KiB.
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

- In an RW2, main-directory tags below 0x0100 are about the sensor. They are listed as raw tags and never taken for a position.
- The size and the orientation in these blocks are about the small picture. They stay unused.
- The date is the one that PR 149 chooses.

## Files

Granted and changed: `ui/MetadataInspector.qml`, `ui/MetadataHud.qml`, `src/app/metadata_inspector_model.*`, `src/app/metadata_parser.cpp`, `include/glancelot/metadata_model.hpp` (added fields only), `tests/metadata_inspector_ui_tests.cpp`, `cmake/MetadataInspectorTests.cmake`, one line in the root `CMakeLists.txt`, `translations/glancelot_en_XA.ts`, the fuzz target with its corpus, this packet's queue row, this document. `ui/Main.qml` and `cmake/ViewerSources.cmake` were granted and aren't changed.

Not named in the grant:

| File | Why |
|---|---|
| `src/app/metadata_model.cpp` | the new property `details`, and the switch for its work |
| `src/app/metadata_payload.hpp` | declares what the parser reads behind the first bytes |
| `src/app/metadata_text.hpp`, `src/app/metadata_tag_names.hpp` | cleaning of text, and the names of tags; both new |
| `tests/metadata_inspector_tests.cpp`, `tests/metadata_inspector_test_support.hpp` | tests without a window, and the generated files |
| `tests/metadata_tests.cpp`, `tests/metadata_safety_tests.cpp` | expected texts: exposure time and focal length now read as on a camera |
| `src/app/metadata_raw_date.hpp` (part 2) | the step that finds Canon's box is a function of its own now; the date reader calls it |

## Where it meets other open branches (`git merge-tree`, part 1)

- PR 153 (E1B): no conflict.
- PR 134 (C2A) and PR 157 (C3 view): conflicts only in files that already conflict with the base PR 158. This packet adds none.
- PR 149 (RAW-DATES): conflicts in `metadata_parser.cpp` and the fuzz files. They are resolved in part 2, so **land PR 149 before part 2**. A conflict resolution in code needs a reviewer.
- PR 24 (GPS hand-off, an old base): conflicts in `CMakeLists.txt`, `cmake/ViewerSources.cmake` and the command registry.

Until PR 149 is on the base, `guard` is red on PR 161: it reports the queue row of RAW-DATES, which is PR 149's own change.

## Tests

- `metadata_inspector` (no window): order of the sections, each type of value, the blocks of each format, limits, damaged files, cleaned text, copying, folding, the same line in the next photo, the pseudo-locale. Part 2 adds the four RAW formats, whole and damaged.
- `metadata_inspector_ui`: 600 tags listed by section with the note about the rest; a raw tag reached and copied by keyboard, with accessible names; the photo doesn't wait for damaged details or for more than 256 KiB; photos that were only passed aren't read; SAFETY-02's check of all text in the window; nothing is cut off at 540x360, 200 percent, high contrast and right to left.
- `metadata_fuzz` covers the new parser code, with nine new seeds over both parts (four of them from PR 149).

### Fail-before evidence

A patch outside the repository builds in 39 faults (26 without a window, 13 with one), each behind a switch, and has two control runs that must pass. The run is queued. **No fault has been seen to fail yet.**

### Output

Pending.

| Run of `3552273a` | Log |
|---|---|
| Targeted tests, 21 programs | `meta-3552273a.log` |
| Faults | `meta-3552273a-faults.log` |
| Pictures: light, dark, 540x360, 200 percent, high contrast, a long list, a damaged file | `meta-3552273a-shots.log` |

A plan for the Windows machine is with the lead.

## Decisions taken

- **A view in the panel, not a dialog.** The photo stays visible and `ui/Main.qml` needs no line. Alternative: a window of its own.
- **One read for both views.** A second reader would read each file twice.
- **A limit for each block.** Camera Raw can write hundreds of XMP settings. With one limit for all they would push out the others.
- **Left and Right stay with the window.** Folding is on Enter, so that stepping through photos never stops in the list.
- **The copy button shows only under the pointer.** Otherwise it would cover the value of the line that the keyboard chose.
- **Cameras' own descriptions** such as "... DIGITAL CAMERA" are only in the raw tags, not in the caption.
- **A position of "0/0"** means that the camera had none, so there is no line for it.
- **Two notes, not one:** "damaged" for what can't be read, "more than is read here" for what lies past a limit.

## Open questions for the lead

- HEIC, AVIF and JPEG XL can have the same details in boxes of their own. They aren't read, and the list says so. Is that a packet for 1.1?
- The bit depth stays "unknown", because D2's tests require it. Does D6 change that?

## Not verified

- Everything that needs a build: no compiler has seen this code.
- **Part 1 alone.** The queued runs build both parts together. Part 1 lands first, so it needs a build of its own before PR 160 is marked ready.
- **The fuzz target.** No queued run builds `metadata_fuzz`, and the hosted `fuzz-smoke` is skipped for now.
- **Files of real cameras: none was read.** The RAW layouts come from public descriptions. Sample files are needed before the release.
- A screen reader. Names and roles are set and tested as properties only.
- How the list looks. The lead looks at the pictures.
- Windows.

## Design check

Read: application-interface-design, layout-spacing, layout-grids, typography-ui and design-review. By reading the source, the list uses the panel's theme colours, text sizes and spacing. Its rendered look is unverified until the pictures exist. The memory service's tools weren't available in this session.
