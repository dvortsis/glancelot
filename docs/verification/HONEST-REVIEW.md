# Review: what is wrong with a photo, its colours, its name and saved presets

Packets PRESETS-UNREADABLE, ADOBE-RGB-EXIF, INCOMPLETE-PHOTO and CLEAN-TEXT, pull request 196.

- Reviewed: `git diff 2bdb234c704e4905715cd68b8cc782abfac5a185 df18efeae6de99d555090ae7e8cb026ccc6e4b18` (70 files, 1732 lines added, 215 removed).
- Reviewer: a fresh one, who wrote none of it. By reading only: nothing was built or run for this review.
- The head had not been compiled or run on any machine when this was written. Every verdict below depends on the runs named under "What the lead has to check".

| Packet | Verdict |
| --- | --- |
| PRESETS-UNREADABLE | **APPROVED**, if the runs are as named below |
| ADOBE-RGB-EXIF | **CHANGES REQUIRED**: its test doesn't compile on Windows (B1). The program code is approved, if the runs are as named below |
| INCOMPLETE-PHOTO | **APPROVED**, if the runs are as named below |
| CLEAN-TEXT | **CHANGES REQUIRED**: one point, which the lead has (B2) |

Both fixes are mechanical, so a look at the fix diff is enough.

## Blocking

**B1, ADOBE-RGB-EXIF, `tests/adobe_rgb_tests.cpp:103`.** The variable is called `small`. The test includes `decoder_process.hpp`, that includes `transfer_segment.hpp`, and on Windows that includes `windows.h` without `WIN32_LEAN_AND_MEAN`. `windows.h` then brings `rpcndr.h`, which has `#define small char`. So MSVC reads `const auto char = ...` and stops. GCC on Linux doesn't notice. It is the known cause `windows-macro-as-a-name` in `docs/RED-RUNS.yaml`; `tests/reader_limits_tests.cpp:12` avoids it with the define. Fix: another name in lines 103 to 105. No other added line uses such a name.

**B2, CLEAN-TEXT.** Given to the lead directly.

## Not blocking

- **N1, PRESETS-UNREADABLE, tests.** The handoff lists "no room for the file" and "a name that is taken" under the covered cases, but `tests/unreadable_presets_tests.cpp` has only the held lock, and the row of `portable_settings` that refused such an import is gone. By reading, both paths are right: the entry leaves the settings only after its file is written (`settings_file.cpp:446`). Add a row, or correct the handoff.
- **N2, PRESETS-UNREADABLE, `pane_layout.cpp:311` and `:336`.** If another window holds the lock during `putPresetsAside()` and lets it go before `updateSettings`, the sentence says that there is no room to keep the old presets. That isn't the reason. Rare, nothing is lost, and the next try works.
- **N3, INCOMPLETE-PHOTO, `src/worker/picture_end.hpp:50`.** The sum can go past 64 bits for a header with the largest width and height at 32 bits for each pixel (about 1.8e19). That is undefined, though in practice only the choice of the sentence can be wrong. Return early when a side is larger than any photo that is opened.
- **N4, INCOMPLETE-PHOTO.** That a screen reader says the notice rests on its role alone, as with the notice for a changed photo. The notice also comes back with the bars in a slideshow, so it may be said again. The handoff names the real screen reader as not verified; keep it on the list for the physical check.
- **N5, size.** 1757 changed lines by the count of `guard`, which passes with 0 errors.

## What was checked

- **Colours.** Every read of the EXIF data is inside its segment, a number outside it counts as 0, and each directory is walked once. Any embedded profile wins. CMYK, sRGB and files that say nothing stay as they were. Photo, thumbnail, RAW preview and comparison all go through the same function in the decoder. There is no second decode, only a few short reads for a JPEG without a profile. Thumbnails aren't kept on disk, so no old colours remain.
- **Incomplete photos.** The message comes from what the picture reader itself reports, and from the block or header lengths for GIF and BMP. No wrong message is expected for bytes after the end, restart markers, several pictures in one file or progressive files. The fact is kept with the version of the file, so a photo that is still being copied loses the message when the rest arrives. The notice belongs to the photo on screen, and a changed file or a lost folder comes first.
- **Presets.** The file is written before the entry goes, under the lock of the settings, and is removed again if the settings couldn't be written. A second window finds nothing left to do. An import puts the old presets aside only if it brings presets, and imports nothing if it can't.
- **Names.** One function shows them. Right-to-left names, joined letters, emoji and flags stay as they are. Commands, edit fields, copying and comparisons use the true name. An ordinary name costs one pass over its characters.
- **Words and notices.** Short, calm, and they say what to do. The pseudo translations match the new sentences.
- **Tests.** Deadlines are 15 s, and there is no fixed sleep. The fault patch changes the lines that the handoff names.

## What the lead has to check

Logs of `df18efea`: plain and faults. Neither had any content when this was written. The fix needs its own compile on Windows.

**Plain run, all green:**

- New: `unreadable_presets`, `adobe_rgb`, `picture_end`, `incomplete_photo_ui`, `display_names`, `display_names_ui`.
- In them above all: the grey and RAW rows of `adobe_rgb`; "tiff, half", "gif, cut in front of its picture", "png without its last part", "jpeg in steps, half" and the BMP rows of `picture_end`; `theRestArrives` and `theLineBelongsToItsPhoto` of `incomplete_photo_ui`.
- Changed: `pane_layout`, `portable_settings`, `restore_ui`, `capability`, `failed_open_ui`, `compare_panes`, `metadata_inspector`.
- Near it: `diagnostics` (the decoder stays small), `fs_watch`, `decode_tier`, `thumbnails`, `format*`, `reader_limits`, `gif_clear_pixels`, `animation_stream`, `command_routing`, `high_contrast_ui`, `layout_presets_ui`, `translation_coverage_ui`, `shortcuts_help`.

**Fault run, red for this reason:**

| Taken back | Red |
| --- | --- |
| Presets are put aside | `unreadable_presets`, `pane_layout` |
| The notice about presets | `restore_ui`: `presetsThatCouldntBeReadAreSaidOnce` |
| Adobe RGB is converted | `adobe_rgb`: rows of `theColoursAreConverted` |
| The details name it | `capability`: `adobeRgbFromTheDetailsIsNamed` |
| The decoder says that the file ends early | `picture_end`, `incomplete_photo_ui`, `failed_open_ui` ("png cut short") |
| The comparison passes it on | `compare_panes` |
| Names are shown through the function | `display_names`, `display_names_ui` |
| Copying gives the true name | `metadata_inspector`: `theFileNameIsCopiedAsItIs` |

**When it is joined:** the message version of the decoder is raised to 7 here and in `claude/cloud-files`; they need one number. Places in other branches that show a name need the same function. `src/worker` changes, so `diagnostics` belongs to the targeted run.

Not verified: compiling on either system, all runs, a real screen reader, photos from real cameras.
