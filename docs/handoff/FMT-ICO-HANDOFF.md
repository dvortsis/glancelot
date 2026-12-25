# FMT-ICO handoff

- **Branch:** `claude/fmt-ico`
- **PR:** [dvortsis/glancelot#93](https://github.com/dvortsis/glancelot/pull/93)
- **Exact parent:** `a0e7617d`, the code commit of OPEN-FILTER-STRINGS (PR 91), on `main` `03906e63a3ed10be4b44ec7eb5c38afbd370fcf1`. The new extension is one line in the table which that commit adds. Merge PR 91 first
- **Code tip:** `a9f14d53c924bc971e0fdadadfb80037175927f4` (the feature is `96e19fa9`, then a fix); then the changes after the review, up to `462f9b7d8f1f48552797a3389ca3daaeaf77d6e8`. The other commits change the queue row and this handoff, and merge `main`
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022

## What changed

`.ico` files appear in folders, the grid, the filmstrip and the Open dialog, and open. The viewer, the thumbnail and the information panel all use the largest picture in the file.

`selectFormat()` in `src/app/image_formats.hpp` hands Qt's reader an icon with that one picture (`src/app/icon_picture.hpp`), so everything that reads photos gets the same picture without a change of its own. The other sizes are not pages, and there is no animation bar.

| File | What happens |
| --- | --- |
| A PNG named `.ico` | Opens as the PNG it is |
| A cursor named `.ico` | Opens |
| A `.cur` file | Not in folders, as before |
| The largest picture is damaged or cut off | "It may be damaged, or its name may have the wrong extension", even if a smaller one is whole |

## Files outside the row's grant

| File | Why |
| --- | --- |
| `src/app/image_formats.hpp` (15 lines) | Allowed by the lead's brief |
| `src/app/icon_picture.hpp` (new) | Keeps `image_formats.hpp`, which PR 85 changes too, almost untouched |
| `src/app/diagnostics.cpp`, `src/app/xmp_engine.cpp` (one entry each) | They hold their own lists of photo types; `everyFormatIsRecognised` and `everyPhotoFormatOwnsItsFullName` compare them with the allowlist |
| `tests/format-fixtures.json` (two entries) | `main` checks the capabilities page and the allowlist against it |
| `tests/open_filter_ui_tests.cpp` (one entry), `docs/runbooks/screen-reader.md` (one line) | The sentence that lists formats now has ICO in it |
| `docs/WORK-QUEUE.yaml` | Own row only |

`git diff --name-only a0e7617d..HEAD`:

```text
docs/SUPPORTED-CAPABILITIES.md
docs/WORK-QUEUE.yaml
docs/handoff/FMT-ICO-HANDOFF.md
docs/runbooks/screen-reader.md
src/app/diagnostics.cpp
src/app/icon_picture.hpp
src/app/image_formats.hpp
src/app/xmp_engine.cpp
src/core/navigation.cpp
tests/format-fixtures.json
tests/format_tests.cpp
tests/open_filter_ui_tests.cpp
```

## Fail-before evidence

The new tests against the parent's versions of the four source files:

```text
FAIL!  : everyListedExtensionHasAFixture() Compared lists have different sizes.
FAIL!  : testIconPictures(32 bits, only the mask says what is clear)
FAIL!  : testIconPictures(wrong size in the directory)
FAIL!  : testIconPictures(PNG, wrong size in the directory)
FAIL!  : testIconShowsLargestPicture()
   Actual   (firstDifference(photo.second, iconPicture({256, 256}))): "16 by 16 pixels"
FAIL!  : testIconLargerThanItsDirectoryCanSay()
   Actual   (firstDifference(decodePhoto(path).second, iconPicture({400, 300}))): "256 by 256 pixels"
FAIL!  : testDamagedIcon(...) 17 of 23 rows
FAIL!  : testIconCutAnywhere()
format:          110 passed, 23 failed
format_fixtures: 174 passed, 1 failed
```

That run was at `96e19fa9`. The fix after it has its own evidence: with the old WBMP check, `testIconCutAnywhere` gives

```text
FAIL!  : testIconCutAnywhere() '!glancelot::detail::selectFormat(reader, file)' returned FALSE. (4)
```

The header of an icon also passed as a WBMP picture with a height of 0, so a damaged icon was reported as too large. `testDamagedIcon` now checks the error and the information panel too.

The other rows of `testIconPictures` and `testDamagedIcon` pass on the parent as well, because the decoder already read icon files by their content. They are there to keep that so.

## Targeted tests on the code tip (Windows, offscreen)

```text
navigation ........... Passed    4.04 sec
directory_listing .... Passed   18.19 sec
format ............... Passed   13.05 sec   133 passed, 0 failed
reader_limits ........ Passed    3.91 sec
xmp_engine ........... Passed   45.44 sec
diagnostics .......... Passed   50.14 sec
format_fixtures ...... Passed   13.09 sec
open_filter_ui ....... Passed    9.23 sec
```

`format`, `reader_limits` and `format_fixtures` ran on the code tip, the others on `96e19fa9`. There are no baseline failures among them.

Fourteen icon files that this work did not make (the application's own `favicon.ico` and 13 from installed programs, with bitmaps of 4, 8, 24 and 32 bits and PNG) each gave their largest picture through `selectFormat()` and `readImage()`. That was a one-time check on this PC, not a test.

`check_capabilities.py`: the page matches, 43 variants. `pr_guard`: `code=True, 0 error(s)`.

## Failure cases covered

- Cut off in the header, the directory, a bitmap and a PNG, and at every length of a small file.
- Wrong count, offset and length in the directory; wrong width, height, depth, compression and header in a bitmap.
- Every byte of a small file set to five values: a picture of the announced size, or none.
- A picture that says it has 900 million pixels.

## Decisions taken

- **A damaged largest picture is an error.** Alternative: the next smaller one, which would look like the photo, but blurred, with nothing said.
- **The picture's own size counts**, not the directory's, which can be wrong and ends at 256. Of two pictures with one size, the one with more colours wins.
- **An empty alpha channel means that the mask counts.** Older 32-bit icons are made that way, and would be invisible otherwise.
- **16-bit icons and compressed bitmaps are refused.** The capabilities page says so for 16 bits.
- **Limits:** 1,024 pictures, and 16 MiB in the file for the largest one. That is room for 2048 by 2048 pixels without compression; the decoder's own limits on pixels apply after that.
- **A picture that doesn't say its size makes the file damaged**, because it could be the largest. A picture of an unsupported kind, such as 16 bits, counts with the size and depth it states.
- **A picture is never turned.** Its EXIF data is left out before a reader sees it, whatever its size, so this holds with PR 85 too.
- **The information panel says PNG for an embedded PNG of more than 256 pixels a side**, because an icon with only that picture can't state its size.

## Unverified

- Linux: only hosted CI builds and runs it. Docker was not run here. The ICO plugin is in `cmake/ImagePlugins.cmake`, the list that packages are checked against.
- How icons look in the installed application; all runs were offscreen.

## Open questions for the lead

None. The branch merges with `main` at `6bdc9807` and with PR 91 at `3c960d14` without a conflict. With PR 85 (`claude/format-gaps`), `image_formats.hpp` merges by itself, and `CMakeLists.txt` and `docs/SUPPORTED-CAPABILITIES.md` conflict. The merged results were not built here.

## After the review

The review (`docs/verification/FMT-ICO-REVIEW.md` on `claude/review-fmt-ico`) asked for changes at `9de13957`. What changed since:

- **B-1:** the size and depth come from each picture's own header, whenever it is in the file, even if the picture is cut off. The chosen picture is then read once, in one piece, and only that copy is used.
- **N-1:** the limits above. The directory is one read of at most 16 KB, and each picture one of 40 bytes.
- **N-2:** a picture is never turned.
- **N-3:** ICO is in the decoder's own message and in `README.md`. For that line, `main` was merged in: it had changed the same one.
- **N-4:** `testIconWithDamagedPixels`.

New tests: `testCutShortIcon` (30 rows), `testIconThatChangesWhileItIsRead`, `testIconIsNeverTurned`, `testIconLimits`, `testIconWithDamagedPixels`, and two rows of `testDamagedIcon`.

`README.md` and `src/worker/main.cpp` (its message) are outside the row's grant; the lead asked for both.

The tests against `icon_picture.hpp` of `9de13957`:

```text
testCutShortIcon              2 passed, 30 failed
FAIL!  : testCutShortIcon(8 bits, first, without its end) 'shown.isNull()' returned FALSE. (32 by 32)
FAIL!  : testCutShortIcon(PNG of 400 by 300, last, without its end) 'shown.isNull()' returned FALSE. (256 by 256)
testIconIsNeverTurned         2 passed, 1 failed    the EXIF data was still there
testIconLimits                2 passed, 1 failed    1,025 pictures opened
testDamagedIcon              25 passed, 2 failed    the two new rows
testIconWithDamagedPixels     3 passed, 0 failed    the code was right already; the test was missing
```

`testIconThatChangesWhileItIsRead` isn't in this list; its result went to the lead.

With the changes (Windows, offscreen, on a busy PC):

```text
navigation ........... Passed    8.40 sec
format ............... Passed   19.87 sec   169 passed, 0 failed
reader_limits ........ Passed    8.13 sec
xmp_engine ........... Passed   95.78 sec
diagnostics .......... Passed   56.62 sec
format_fixtures ...... Passed   19.73 sec
open_filter_ui ....... Passed   10.64 sec
```

`format` starts the decoder for 10 of the 30 cut-off files only, because each one costs a process: with all 30 it took 41.53 s of its 60 s on the busy PC. It ran again after that change; the others ran before it, on the same product code.

The largest files that are accepted, in a process that runs the viewer's own readers (choosing the picture, then the information panel):

| File | Choosing | Panel | Peak memory of the process |
| --- | --- | --- | --- |
| 1,024 pictures of 256 by 256 | 23 ms | 15 ms | 16 MB |
| One PNG of 256 by 256 that takes 16 MB | 22 ms | 15 ms | 78 MB |
| 1,023 small pictures and a PNG of 2040 by 2040, 16.6 MB | 20 ms | 15 ms | 62 MB |

The times are from a local disk with the file in the cache.
