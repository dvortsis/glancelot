# Second review: the fixes for presets, colours, names and incomplete photos

Packets PRESETS-UNREADABLE, ADOBE-RGB-EXIF, INCOMPLETE-PHOTO and CLEAN-TEXT, pull request 196.

- Reviewed: `git diff df18efeae6de99d555090ae7e8cb026ccc6e4b18 2aab2a459e4d9bf26bec6abe663585365f280aa9` (9 files, 190 lines added, 27 removed), and what it touches. The merge of `lead/integrate-25` in between changes no file.
- The first review is `docs/verification/HONEST-REVIEW.md` on `claude/review-honest` (`f7229be3`). What it approved wasn't reviewed again.
- Reviewer: a fresh one, who wrote none of it and didn't do the first review. By reading only: nothing was built or run.
- The head had not been compiled on any machine when this was written. Every verdict depends on the runs named below.

| Packet | Verdict |
| --- | --- |
| PRESETS-UNREADABLE | **APPROVED**, if the runs are as named below |
| ADOBE-RGB-EXIF | **APPROVED**, if the runs are as named below and its test compiles on Windows |
| INCOMPLETE-PHOTO | **APPROVED**, if the runs are as named below |
| CLEAN-TEXT | **APPROVED**, if the runs are as named below |

Nothing is blocking.

## Not blocking

- **R1, PRESETS-UNREADABLE, tests, `pane_layout.cpp:331`.** No row covers the case that the settings can't be written after the old presets have their own file. Without that line, every row would stay green. By reading, the line is right, and the handoff names the case as only read through. A row is cheap: make a folder called `settings.json.bak` in the settings folder, save a preset, and expect no kept file, the old value still in the settings and "The preset could not be saved."

## The points of the first review

| Point | Now |
| --- | --- |
| B1, a variable with the name of a Windows macro | Closed: it is called `thumb`. The new lines use no other such name |
| B2, CLEAN-TEXT | Closed: five more sentences show unusual characters in names |
| N1, cases without a row | Closed: rows for a name that is taken, every name taken, and a file that can't be written |
| N2, a wrong reason when a preset isn't saved | Closed: see below |
| N3, a sum that could go past 64 bits | Closed: sides over 32768 end the check. The decoder refuses such a photo anyway |
| N4, a real screen reader | Stays on the list for the physical check; the handoff says so now |

## What was checked

All of it by reading.

- **Saving a preset.** Everything happens in one change, under the lock of the settings, on the file as it is then.
  - Another window holds the lock: nothing is touched, and the message is "The preset could not be saved."
  - Another window was faster: the list can be read again, so no second file is made.
  - The file for the old presets can't be written: they stay in the settings, and the message says why, with the folder.
  - The settings can't be written after that file: the file is removed, the old presets are still in the settings, and the message doesn't name a file that is gone.
  - The name belongs to a display preset: the old presets are kept in their file, and both facts are said.
  - If the program ends between the two writes, a second copy can remain. Nothing is lost.
- **Names.** In all five sentences only the text goes through the function. What is opened, saved and compared is the true path.
- **Bitmaps.** The largest sides that are allowed are still checked, and the smaller sum fits.
- **The rows.** Each new rule has a row that can fail for its reason, except R1. "The largest numbers" of the bitmap rows stays green without the fix, as the handoff says, and the two "as it can be" rows only guard the limit. The fault patch fits this head and takes back each fix at its own line. Waits have 15 s, and there is no fixed sleep. The rows that depend on the clock check that they were quick enough.
- **Windows.** No compile error was found by reading, also in the part of `display_names_ui_tests.cpp` that only Windows compiles.

## What the lead has to check

This is the one list for both rounds. It replaces the one in the first review. The logs are the plain and the fault run of `2aab2a45`.

**Plain run, all green:**

- New programs: `unreadable_presets`, `adobe_rgb`, `picture_end`, `incomplete_photo_ui`, `display_names`, `display_names_ui`.
- In them above all:
  - `unreadable_presets`: both rows of `withoutAPlaceTheyStay`, `aNameThatIsTakenIsLeftAlone`, `savingAPresetPutsThemAsideToo`, `anImportPutsThemAsideToo`, `theFileIsNamedAsNamesAreShown`, `theFolderIsNamedAsNamesAreShown`;
  - `display_names_ui`: the three rows of `theLastFolderIsNamedTheSameWay`, none of them skipped;
  - `picture_end`: the seven rows of `sidesOfABitmapAreChecked`, and "tiff, half", "gif, cut in front of its picture", "png without its last part", "jpeg in steps, half" and the other BMP rows;
  - `adobe_rgb`: the grey and RAW rows;
  - `incomplete_photo_ui`: `theRestArrives` and `theLineBelongsToItsPhoto`.
- Changed: `pane_layout`, `portable_settings`, `restore_ui`, `capability`, `failed_open_ui`, `compare_panes`, `metadata_inspector`.
- Near it: `diagnostics` (the decoder stays small), `fs_watch`, `decode_tier`, `thumbnails`, `format*`, `reader_limits`, `gif_clear_pixels`, `animation_stream`, `command_routing`, `high_contrast_ui`, `layout_presets_ui`, `translation_coverage_ui`, `shortcuts_help`, `recovery*`, `tabs_recovery`.

**Fault run, red for this reason:**

| Taken back | Red |
| --- | --- |
| Presets are put aside | `unreadable_presets`, `pane_layout` |
| They stay if their file can't be written | `unreadable_presets`: both rows of `withoutAPlaceTheyStay` |
| A name that is taken is left alone | `unreadable_presets`: `aNameThatIsTakenIsLeftAlone` |
| The notice about presets | `restore_ui`: `presetsThatCouldntBeReadAreSaidOnce` |
| Adobe RGB is converted | `adobe_rgb`: rows of `theColoursAreConverted` |
| The details name it | `capability`: `adobeRgbFromTheDetailsIsNamed` |
| The decoder says that the file ends early | `picture_end`, `incomplete_photo_ui`, `failed_open_ui` ("png cut short") |
| The sides of a bitmap are checked | `picture_end`: "too wide", "too high", "too high, from the top" and "both". "The largest numbers" stays green |
| The comparison passes it on | `compare_panes` |
| Names are shown through the function | `display_names`, `display_names_ui` |
| The five sentences use it | `display_names_ui`: the three rows of `theLastFolderIsNamedTheSameWay`; `unreadable_presets`: `theFileIsNamedAsNamesAreShown`, `theFolderIsNamedAsNamesAreShown` |
| Copying gives the true name | `metadata_inspector`: `theFileNameIsCopiedAsItIs` |

**On Windows,** before the batch is gated: all test programs compile, `adobe_rgb_tests.cpp` above all, and the same two runs. There, "the file can't be written" doesn't exist, `theFolderIsNamedAsNamesAreShown` is skipped, and the row "a link" of `theLastFolderIsNamedTheSameWay` has to run, not be skipped.

**When it is joined:** as in the first review. One number for the message version of the decoder together with `claude/cloud-files`, the same function for names in places that other branches add, and `diagnostics` in the targeted run.

Not verified: compiling on either system, all runs, R1, two windows that save at the same moment, a real screen reader, photos from real cameras.
