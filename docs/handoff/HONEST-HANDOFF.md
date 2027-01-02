# HONEST handoff: PRESETS-UNREADABLE, ADOBE-RGB-EXIF, INCOMPLETE-PHOTO, CLEAN-TEXT

One bundle of four small packets. This file is also the handoff that the row of INCOMPLETE-PHOTO calls `INCOMPLETE-PHOTO-HANDOFF.md`.

- **Branch:** `claude/honest`, PR [#196](https://github.com/dvortsis/glancelot/pull/196), draft, into `lead/integrate-25`. The tip is the head of the PR.
- **Base:** `2bdb234c704e4905715cd68b8cc782abfac5a185` (cut from `070c72c8`, then fast-forwarded as the lead asked). `lead/integrate-25` at `b872b1673b189890bdb9622d48b5c4414a9a50ae` is merged in, without conflicts.
- **Review:** `docs/verification/HONEST-REVIEW.md` on `claude/review-honest` (`f7229be3`), of `df18efea`. "After the review" says what changed since.
- **Not run when this was written:** nothing is compiled or tested on the PC. One plain run and one fault run are queued on the Linux machine. "What the runs must show" says what has to be green and what red.

| Commit | Packet |
| --- | --- |
| `15bdd845` | PRESETS-UNREADABLE |
| `f693f585`, `d670de30` | ADOBE-RGB-EXIF; the first one is the test helper that INCOMPLETE-PHOTO uses too |
| `57911a87` | INCOMPLETE-PHOTO |
| `427126b6` | CLEAN-TEXT |
| `c358b272` | ADOBE-RGB-EXIF, after the review |
| `0ee27eb0` | PRESETS-UNREADABLE, after the review |
| `ad268a42` | CLEAN-TEXT, after the review |
| `9da612b2` | INCOMPLETE-PHOTO, after the review |

To leave a packet out, revert its commits, the newest first. INCOMPLETE-PHOTO needs `tests/decoder_process.hpp` from `f693f585`. To leave PRESETS-UNREADABLE out, revert `ad268a42` first: it also changes lines and a test of that packet. Then bring back its changes to `viewer_controller.cpp` and `display_names_ui_tests.cpp`.

## After the review

- **ADOBE-RGB-EXIF:** the test had a variable called `small`, which is a macro of `windows.h`. It is called `thumb` now. A search through all new C++ lines of the bundle for other such names found none.
- **PRESETS-UNREADABLE:** saving a preset puts the old ones aside within its own change of the settings, as an import does, and no longer in a step before it. If another window holds the settings, the message is "The preset could not be saved." It says that there is no room only if the file for the old presets really couldn't be written. New rows for that case and for a name that is taken. Nine names for one second are tried now, not 99.
- **CLEAN-TEXT:** the three sentences about the last folder of a window, and the two that name the folder of the settings, show unusual characters in names like every other place.
- **INCOMPLETE-PHOTO:** sides over 32768 in the header of a BMP file end the check, so its sum stays small.

## PRESETS-UNREADABLE

If the saved layout presets in the settings aren't a list that can be read, they go into a file of their own in the settings folder, `layout-presets.unreadable-<date>-<time>.json`. The list starts empty and works, and one lasting notice says so once:

> Your saved layout presets couldn't be read, so the list starts again without them. They are kept in “…”.

- The file is written first. The entry leaves the settings only if that worked; otherwise everything stays as it was.
- It happens at the start, when a preset is saved and when settings are imported. Before, saving and importing refused, and the only way out was to reset all settings.
- There are no saved *filter* presets in the program. Only layout presets exist.

## ADOBE-RGB-EXIF

A JPEG whose EXIF data has colour space 65535 and interoperability index R03, and which has no profile, is converted from Adobe RGB (1998). The canvas, the thumbnails, the comparison and the RAW previews all read photos in the decoder process, so they look the same. The details say "Converted from Adobe RGB, which the photo's details name".

- A profile always wins, also one that can't be read. R98 and sRGB stay as they are.
- The EXIF data is read with bounds, and only from the first EXIF segment.

## INCOMPLETE-PHOTO

A photo whose data ends early keeps showing what arrived, with one calm line in the place of the message about a changed file:

> This photo is incomplete: part of its picture data is missing. Look for another copy of the file.

A photo that can't be shown at all now gives its own reason:

| What happened | Sentence |
| --- | --- |
| Cut short | This photo can't be shown, because its file ends too early. Copy or download it again, or try another copy. |
| No valid size | This photo can't be shown, because its size can't be read. The file is damaged. Try another copy of it. |
| Over the size limit | as before |

- The line goes with its photo, also in the Both view. In a comparison the pane says "Incomplete", with the sentence as its tooltip and description. In a slideshow and in the focus mode it shows only while the bars do. The second screen of a presentation shows nothing.
- It isn't repeated in the canvas description or in the status. A screen reader gets it from the role of the line alone, as for a changed file. In a slideshow the line comes back with the bars, so it may be said again.
- When the file grows, the folder watcher reads it again as today, and the line goes.

What the decoder knows about a file that is cut:

| Format | How it knows | Result |
| --- | --- | --- |
| JPEG | libjpeg's own warning | the part that arrived, with the line |
| GIF, uncompressed BMP | the numbers in the file | the same |
| PNG, WebP, TIFF | the library refuses the file | "its file ends too early" |
| TGA, WBMP, ICO, compressed BMP | can't tell | nothing is said |
| RAW | only the preview is read | nothing is said |

Limits: a progressive JPEG that ends exactly between two scans gives no warning. Only the first warning of libjpeg comes through, so another one before it hides the cut. A JPEG that lacks only its end mark is complete. Later frames of an animation aren't covered.

## CLEAN-TEXT: unusual characters in names

Unusual characters in names, those without a picture of their own, now show as a visible sign (�), on one line, in the places that show a name or a path: title, tabs, header, tree, breadcrumbs, favourites, tiles, filmstrip, menus, questions, notices, results, the comparison, tooltips, the details and the texts for a screen reader.

- One function does it: `displayName()` in `src/app/display_text.hpp`. QML calls it as `displayNames.of(name)`, a context property that `installViewerContext` sets.
- Whatever works with a name keeps the true one. Copying a path, or the file name in the details, gives the true one. The field for the folder path and the field for a new name hold the true text too, because they are for editing.
- Arabic and Hebrew names keep their marks, and joined emoji, flags and the joiners of Persian and Hindi stay whole.
- A usual name comes back as it is, without a copy, so a large grid costs nothing more.
- Texts from the photo's metadata were cleaned already (`displayText()`, META-01-FULL). The name of a colour label from a sidecar is now as well.

## Decisions taken

- **One place for three messages:** a changed file comes first, then a folder that is gone, then an incomplete photo. They never stack over the photo.
- **The adjective "incomplete", without a guess.** The line never says how much is missing, because no library tells it.
- **Single damaged presets in a list that can be read** stay as today: they are left out and not touched.
- **A busy or read-only settings file at the start** shows nothing; the next start or save puts the presets aside. The same if their file can't be written: a person who saves a preset or imports settings is told then.
- **No waiting for the settings when a preset is saved.** The contract of `settings_file.hpp` says that the window never waits for them.
- **Arabic and Hebrew marks** stay only in a name with letters of such a script. In other names they show as a sign.
- **Nothing is trimmed or shortened by `displayName()`.** Spaces at the ends and long names show as they are; the labels shorten them as before.
- **Model roles and `leafName()` stay true.** Cleaning them would have been fewer lines, but commands and comparisons use them.
- **The context property has to be set where a test doesn't use `installViewerContext`:** `high_contrast_ui`, `layout_presets_ui` and `translation_coverage_ui` set it themselves.

Design skills: `application-interface-design` and `design-review` were read before the sentences and the line were written. Nothing was looked at on a screen.

## What the runs must show

**Plain run, all green.** New: `unreadable_presets`, `adobe_rgb`, `picture_end`, `incomplete_photo_ui`, `display_names`, `display_names_ui`. Changed: `pane_layout`, `portable_settings`, `restore_ui`, `capability`, `failed_open_ui`, `compare_panes`, `metadata_inspector`. The run builds everything, because nearly every program compiles a file that changed here, and runs the tests of those programs, with `diagnostics` (the decoder stays small), `fs_watch` and `command_routing`. `folder_grid`, `cache`, `window_slots`, `recovery_controller` and `input_ui` can fail under load; run them once more then.

**Fault run, all red**, with every fix taken back in one patch:

| Taken back | Red |
| --- | --- |
| Presets aren't put aside | `unreadable_presets`, `pane_layout` |
| They leave the settings although their file can't be written | `unreadable_presets`: both rows of `withoutAPlaceTheyStay` (one on Windows) |
| A name that is taken is used | `unreadable_presets`: `aNameThatIsTakenIsLeftAlone` |
| The notice isn't shown | `restore_ui`: `presetsThatCouldntBeReadAreSaidOnce` |
| Adobe RGB isn't converted | `adobe_rgb` |
| The details don't name it | `capability`: `adobeRgbFromTheDetailsIsNamed` |
| The decoder doesn't say that a file ends early | `picture_end`, `incomplete_photo_ui`, `failed_open_ui` (`png cut short`) |
| The sides of a BMP file aren't checked | `picture_end`: "too wide", "too high", "too high, from the top" and "both" of `sidesOfABitmapAreChecked`. "The largest numbers" stays green: too large a sum gave the same answer by luck |
| A comparison doesn't pass it on | `compare_panes` |
| Names are shown as they are | `display_names`, `display_names_ui` |
| The five sentences show the path as it is | `display_names_ui`: the three rows of `theLastFolderIsNamedTheSameWay`; `unreadable_presets`: `theFileIsNamedAsNamesAreShown` and, on Linux, `theFolderIsNamedAsNamesAreShown` |
| Copying the file name from the details gives the shown one | `metadata_inspector`: `theFileNameIsCopiedAsItIs` |

`portable_settings` lost a row (an import no longer refuses because of presets that can't be read); `unreadable_presets` has the new behaviour. The pins in `failed_open_ui` and `pane_layout` changed for the same kind of reason.

## Failure and cancellation cases

- Presets, tested: a settings file that another window holds, a name that is taken, every name taken, and on Linux a file that can't be written.
- Presets, only read through: a settings file that can't be written after the presets have their own file (the file is removed again). The wrong message in the review (N2) needed another window in the moment between two steps. They are one step now, so there is no row for it.
- A BMP file whose header names sides that no photo has.
- EXIF data: cut short, wrong lengths, offsets outside of the data, both byte orders, a profile that can't be read.
- Cut files at several points for each format, a file that grows while it is on screen, and a photo that is shown from memory.
- Names: half of a surrogate pair, very long names, joiners and marks without a letter in front.

## Unverified

- Everything on Windows. The plan for that machine has the same two runs.
- What a screen reader really says, and how the line looks on a screen, also in a narrow window with large text.
- JPEG files with restart markers: libjpeg's message for them is known from its source only.
- Control characters in real file names. Windows doesn't allow them, so the window test uses names that both systems allow; `display_names` covers the others.
- Each single place that shows a name isn't taken back on its own. `display_names_ui` reads every text and every name for a screen reader in the window, in the photo view, the Both view, with two tabs and in the question before a deletion. The three sentences about the last folder have rows of their own. The results of copying, renaming and exporting, the report after a restart and the reference window are only read through.

## Grant check

`git diff --name-only b872b167...HEAD` has the sources, tests and QML of the four packets, and these shared files:

- `CMakeLists.txt`: four include lines, granted.
- `docs/contracts/DECODE-TIER.md`: the new field and protocol 7.
- `translations/glancelot_en_XA.ts`: the new sentences, added by hand with the repository's own `pseudo()`, because `lupdate` isn't here. Run the real tool once when the batch is joined.
- No header in `include/glancelot` changed.

## For the lead

- **Protocol 7.** `claude/cloud-files` raises the decoder protocol to 7 as well. Joined, it has to be one number for both fields.
- **Files that other branches change:** `src/worker/main.cpp` (`claude/ico-followup`, `claude/cloud-files`), `src/app/viewer_controller.cpp` (`claude/cloud-files`), `ui/PhotoGrid.qml` (`claude/text`, `claude/keys`, `claude/sidecars`). A new place in those branches that shows a name needs `displayNames.of(...)`.
- **Colour space 2.** The details also say "Adobe RGB" for EXIF colour space 2, which isn't in the standard and isn't converted. Nothing changed there.

No open questions. No other test failures were seen, because nothing has run yet.
