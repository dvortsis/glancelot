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
- A TIFF-based RAW file whose directories lie beyond the first 256 KiB no longer shows a size. The pane reads only that much of a file, while the TIFF reader could look anywhere in it. The camera fields already had this limit.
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

Microseconds, as lowest / median / highest of 12 alternating rounds; each round gives the 10th percentile of 150 loads. Release build, performance cores, under the gate lock with nothing else building.

| File | Pane before | Pane after | Animation check before | Animation check after |
|---|---|---|---|---|
| JPEG, 24 MP | 78 / 94 / 180 | 75 / 174 / 202 | 81 / 94 / 118 | 84 / 98 / 108 |
| PNG | 74 / 95 / 193 | 78 / 92 / 191 | 88 / 106 / 133 | 93 / 104 / 115 |
| TIFF, 24 MP | 108 / 132 / 155 | 115 / 134 / 148 | 128 / 151 / 174 | 126 / 146 / 167 |
| WebP | 84 / 188 / 203 | 76 / 164 / 198 | 91 / 112 / 230 | 88 / 105 / 117 |
| TIFF named NEF | 107 / 129 / 161 | 60 / 69 / 81 | 133 / 148 / 209 | 45 / 52 / 56 |

- RAW is faster, because the file is opened once and only its header is read.
- For the other files the ranges overlap and the lowest values are within 8 µs of each other.
- The JPEG pane median is 80 µs higher after the change. The ranges are nearly the same (78 to 180 and 75 to 202), and an earlier comparison, in a build slot, had it 70 µs lower instead. So this comparison shows no steady cost for JPEG, but it can't rule out one smaller than that spread.
- Loading the frames of an animated file was not timed; that code did not change.

## Unverified

- **Real camera files: this part of the task is not met.** The repository has none.
- The decoder's thumbnail path on this PC: the `thumbnails` test was not run here. `format_tests` covers only the path for whole photos; the hosted runs cover both.
- Linux and the hosted Windows run, until the PR's checks finish.
- The full gate.

## Open questions for the lead

1. Are there real RAW samples to record before and after for?
2. Should the pane look further into a RAW file whose directories lie beyond the first 256 KiB?
