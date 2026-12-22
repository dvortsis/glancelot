# READER-FORMATS handoff

- **Branch:** `claude/reader-formats`
- **PR:** [dvortsis/glancelot#52](https://github.com/dvortsis/glancelot/pull/52), draft, stacked on #49
- **Exact base:** `681aed9b92ae4e6749340852bbab3ab4d5cc8f7d`, the tip of `claude/xmp-nested-text`
- **Code tip:** `ed26edb`. This handoff is the commit after it.
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022.

## What the change does

1. **One list.** `src/app/image_formats.hpp` holds the supported formats. The decoder process uses it for photos and thumbnails, and the viewer uses it for the information pane and the animation bar. The accepted formats are the same as before.
2. **The viewer's readers check it first.** They choose the format from the content, as the decoder process does. For an unlisted format they read nothing more.
3. **RAW files, known by name, are never opened with `QImageReader`.** The animation bar treats them as still images. The pane reads them with our own header parser.
4. **The size of a RAW photo comes from its header:** the crop a DNG asks for, else the size in the Exif directory, else the largest image that isn't marked as reduced.

## What the pane shows for RAW files

The repository has no real RAW files. These were built in code in the directory layout of each type.

| File | Format before → now | Stored size before → now | Orientation, camera, ISO |
|---|---|---|---|
| NEF, both byte orders | TIFF → NEF | 160×120 (**wrong**, the small first image) → 8280×5520 | unchanged |
| CR2 | TIFF → CR2 | 5472×3648, unchanged | unchanged |
| ARW | TIFF → ARW | 1616×1080 (**wrong**, the preview) → 7008×4672 | unchanged |
| DNG | TIFF → DNG | 256×171 (**wrong**, the thumbnail) → 9520×6336 | unchanged |
| PEF | TIFF → PEF | 7424×4960, unchanged | unchanged |
| NEF with only a preview's size | TIFF → NEF | 160×120 (**wrong**) → none | unchanged |
| ORF, RW2, RAF, CR3 | none → the file's type | none, unchanged | none, unchanged |

The display size is turned with the orientation, as before. The format is in the record only; the pane has no row for it.

Behaviour that also changes:

- A RAW file with several directories no longer gets a page bar.
- A PNG or JPEG file with a RAW name no longer shows a size in the pane.
- A file in an unlisted format no longer shows a format or a size in the pane. The viewer could not display it before either.

## Decisions taken

- **The embedded preview is not used for the size.** It can be smaller than the photo, and finding it can mean reading the whole file, which the pane would do for every photo. So `RawPreviewExtractor` supplies only the list of RAW names here.
- **No size rather than a doubtful one.** ORF, RW2, RAF and CR3 show none, as before. Reading their headers would be new work.
- **The check in `jumpToFrame`** repeats the one in `load`. A file that fails the check never becomes active, so no test reaches it.

## Files changed (grant check)

```
$ git diff --name-only 681aed9..HEAD
docs/handoff/READER-FORMATS-HANDOFF.md
src/app/animation_controller.cpp
src/app/image_formats.hpp
src/app/metadata_parser.cpp
src/worker/main.cpp
tests/animation_tests.cpp
tests/format_tests.cpp
tests/metadata_tests.cpp
```

All granted. No shared header, CMake file, UI file or UI string changed.

## Fail-before evidence

The three source files from `681aed9` with the new tests, Windows:

```
metadata_tests     Totals: 54 passed, 14 failed   rawFiles (all 11 rows); formatsByContent (unlisted format named PNG, PNG named NEF, JPEG named DNG)
animation_tests    Totals: 13 passed, 4 failed    testStillByFormat (GIF named NEF, pages in a DNG, pages in a CR2, unlisted format with several images)
format_tests       Totals: 12 passed, 0 failed
```

CR2, PEF, ORF, RW2, RAF and CR3 fail there on the format name only. These pass on the base too and guard unchanged behaviour: `format_tests` (the decoder accepts the same formats), `testAnimatedWebp`, "GIF named PNG", the other `formatsByContent` rows, and the existing GIF and multipage TIFF tests.

## Test output

Windows, at `ed26edb`:

```
metadata_tests            Totals: 68 passed, 0 failed, 0 skipped, 0 blacklisted, 198ms
metadata_safety_tests     Totals: 96 passed, 0 failed, 0 skipped, 0 blacklisted, 452ms
animation_tests           Totals: 17 passed, 0 failed, 0 skipped, 0 blacklisted, 747ms
format_tests              Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 253ms
```

## Time per photo

Microseconds, before → after. Ten alternating rounds of 150 loads; each round gives its 10th percentile, and the table has the lowest and the middle round. Release build, performance cores, in a build slot, so other builds could be running.

| File | Pane, lowest | Pane, middle | Animation check, lowest | Animation check, middle |
|---|---|---|---|---|
| JPEG, 24 MP | 134 → 101 | 185 → 115 | 104 → 109 | 132 → 135 |
| PNG | 103 → 97 | 135 → 118 | 119 → 115 | 140 → 160 |
| TIFF, 24 MP | 141 → 137 | 172 → 186 | 176 → 156 | 211 → 217 |
| WebP | 95 → 103 | 125 → 208 | 115 → 120 | 138 → 151 |
| TIFF named NEF | 132 → 72 | 157 → 101 | 158 → 60 | 193 → 74 |

The rounds of one version differ by more than the two versions do, except for RAW, which is faster. The middle WebP pane figure is the largest increase, 83 µs; its lowest round differs by 8 µs. Loading the frames of an animated file was not timed; that code did not change.

## Unverified

- Real camera files of any make.
- Linux and the hosted Windows run, until the PR's checks finish.
- The full gate.

## Open questions for the lead

None.
