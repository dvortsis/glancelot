# FMT-ICO handoff

- **Branch:** `claude/fmt-ico`
- **PR:** [dvortsis/glancelot#93](https://github.com/dvortsis/glancelot/pull/93)
- **Exact parent:** `a0e7617d`, the code commit of OPEN-FILTER-STRINGS (PR 91), on `main` `03906e63a3ed10be4b44ec7eb5c38afbd370fcf1`. The new extension is one line in the table which that commit adds. Merge PR 91 first
- **Code tip:** `a9f14d53c924bc971e0fdadadfb80037175927f4` (the feature is `96e19fa9`, then a fix); the commits after it change the queue row and this handoff only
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
docs/handoff/FMT-ICO-HANDOFF.md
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
- **A picture over 64 MiB is refused.**
- **The information panel says PNG for an embedded PNG of more than 256 pixels a side**, because an icon with only that picture can't state its size.

## Unverified

- Linux: only hosted CI builds and runs it. Docker was not run here. The ICO plugin is in `cmake/ImagePlugins.cmake`, the list that packages are checked against.
- How icons look in the installed application; all runs were offscreen.

## Open questions for the lead

None. With PR 85 (`claude/format-gaps`), `image_formats.hpp` merges without a conflict; the only conflict this branch adds is the one PR 91 has, in `CMakeLists.txt`. The merged result was not built.
