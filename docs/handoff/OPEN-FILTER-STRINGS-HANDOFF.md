# OPEN-FILTER-STRINGS handoff

- **Branch:** `claude/open-filter-strings`
- **PR:** [dvortsis/glancelot#91](https://github.com/dvortsis/glancelot/pull/91)
- **Exact base:** `03906e63a3ed10be4b44ec7eb5c38afbd370fcf1`, `main`
- **Code tip:** `a0e7617d`; then one commit after the review (see the end)
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022

## What changed

| Place | Before | Now |
| --- | --- | --- |
| Open dialog, first filter | Six patterns | Every extension that folders show, in lower and upper case; "All files" is second |
| Empty state | "or drop a JPEG or PNG here." | "or drop a JPEG, PNG or camera RAW file here." |
| Grid, opening another kind of file | JPEG and PNG only | "“notes.txt” isn't a photo Glancelot can open. It opens JPEG, PNG, GIF, WebP, TIFF, BMP, TGA and camera RAW files." |
| Grid, spoken description of such a file | JPEG and PNG only | "Glancelot opens JPEG, PNG, GIF, WebP, TIFF, BMP, TGA and camera RAW files." |
| First status, and the message for an unsupported file | JPEG and PNG | "Open a photo to begin."; "a photo, such as a JPEG, PNG or camera RAW file" |
| Settings, About | "Early alpha" section | Gone |
| `--help` | "JPEG/PNG alpha." | "A local-first native photo viewer." |

The table is `kPhotoExtensions` in `src/core/navigation.cpp`. `isSupportedImage()` and `imageCategory()` read it, and `ViewerController::photoFormats` gives QML the patterns and the sentence. A new format is one line there, and one in each separate list that `src/core/photo_extensions.hpp` names.

## Files outside the row's grant

| File | Why |
| --- | --- |
| `src/core/navigation.cpp`, `src/core/photo_extensions.hpp` (new) | The lead's brief asks for one list as the source of the allowlist, the filter and the sentences. The accessor has a private header, so `include/glancelot/navigation.hpp` is unchanged |
| `include/glancelot/viewer_controller.hpp` (two lines) | The row says `src/app/viewer_controller.hpp`, but the header is here. It gets the one read-only property |
| `src/app/viewer_controller.cpp`, two texts | Besides the property, the first status and the message for an unsupported file named JPEG and PNG |
| `tests/grid_ui_tests.cpp` (two lines) | `startupStatusAndEmptyState` expects the old first status word for word |
| `docs/runbooks/screen-reader.md` (one line) | It quotes the old spoken sentence |
| `translations/glancelot_en_XA.ts` | The pseudo-locale follows the strings (AGENTS.md) |
| `docs/WORK-QUEUE.yaml` | Own row only |

`git diff --name-only 03906e63..HEAD`:

```text
CMakeLists.txt
app/startup_intent.cpp
cmake/OpenFilterTests.cmake
docs/WORK-QUEUE.yaml
docs/handoff/OPEN-FILTER-STRINGS-HANDOFF.md
docs/runbooks/screen-reader.md
include/glancelot/viewer_controller.hpp
src/app/viewer_controller.cpp
src/core/navigation.cpp
src/core/photo_extensions.hpp
tests/grid_ui_tests.cpp
tests/open_filter_ui_tests.cpp
translations/glancelot_en_XA.ts
ui/Main.qml
ui/PhotoGrid.qml
ui/SettingsDialog.qml
```

## Fail-before evidence

The new test against the base versions of `ui/`, `app/startup_intent.cpp`, `viewer_controller.{cpp,hpp}` and `navigation.cpp`:

```text
FAIL!  : theDialogOffersEverySupportedPhoto() Compared lists have different sizes.
   Actual   (patterns) size: 6
   Expected (wanted) size: 44
FAIL!  : theDialogListsPhotosInUpperCaseToo() Compared lists have different sizes.
   Actual   (listedFiles(h)) size: 2
   Expected (photos) size: 6
FAIL!  : theEmptyStateGivesTrueExamples()
   Actual   "no \"a photo\" in: or drop a JPEG or PNG here. Arrow keys browse the folder."
FAIL!  : anotherFileIsExplained()
   Actual   "camera RAW, BMP, GIF, TGA, TIFF, WebP missing in: Glancelot opens JPEG and PNG photos only."
FAIL!  : settingsHaveNoAlphaSection() (Early alpha)
FAIL!  : theHelpTextNamesNoFormat() (A local-first native photo viewer. JPEG/PNG alpha.)
Totals: 2 passed, 6 failed, 0 skipped, 0 blacklisted, 67899ms
```

The two that passed are `initTestCase` and `cleanupTestCase`. The changed line in `tests/grid_ui_tests.cpp`, against the same base versions:

```text
FAIL!  : GridUiTests::startupStatusAndEmptyState() Compared values are not the same
   Actual   (h.viewer.status())                : "Open a JPEG or PNG to begin."
   Expected (QString("Open a photo to begin.")): "Open a photo to begin."
```

## Targeted tests on the code tip (Windows, offscreen)

```text
navigation ................ Passed
directory_listing ......... Passed
recovery_startup .......... Passed
translation_coverage_ui ... Passed
diagnostics ............... Passed
format_fixtures ........... Passed
failed_open_ui ............ Passed  235.14 sec
open_filter_ui ............ Passed   11.39 sec
folder_grid ............... Passed  232.44 sec
```

There are no baseline failures among them. `folder_grid` ran under the gate lock. The first six ran on the same product code, before a last fix to `tests/open_filter_ui_tests.cpp`.

`pr_guard`: `code=True, 0 error(s)`.

## Failure and edge cases covered

- A file name with `%1` and `%2` in it stays as it is in the notice.
- An unsupported file that is opened anyway, as when it is dropped on the window, gives the status message with true examples.
- The toast doesn't repeat the empty state's hint.
- A new extension without a name in the test's own table fails the test.

## Decisions taken

- **Lists where there is room, examples where there isn't.** The empty state gives three examples; the grid's notice lists every format. Alternative: the full list everywhere, which is too long for an empty state.
- **"camera RAW" instead of twelve file types.** The capabilities page lists the types.
- **The pattern list is hidden** in dialogs that support it (`FileDialog.HideNameFilterDetails`). Qt's own dialog, used without a native one, still shows the start of the list.
- **Mixed case (`.Jpg`) isn't in the filter.** On Linux such a file is reached through "All files", dropping it, or the folder view. Every mix of case would be over a hundred patterns.
- **The catalog was edited by hand**, then run through `pseudolocalize.py`, because `lupdate` isn't installed here: four strings added, three changed, two removed. `translation_coverage_ui` passes.
- **The search for "alpha" isn't empty.** What is left is about transparency (`Qt.alpha`, alpha channels), and `has("alpha supports")` in `viewer_controller.cpp`. That line matches the worker's own message, which belongs to D1B; changing one without the other would lose the friendly text. The searches for "JPEG and PNG" and "JPEG/PNG" find nothing.

## Unverified

- The native file dialogs of Windows and of Linux desktops. The tests run offscreen with Qt's own dialog.
- Linux: only hosted CI builds and runs it.
- A real screen reader.

## Open questions for the lead

None. PRs 12, 24, 27, 59, 69, 78, 79, 84 and 85 were tried with `git merge-tree`: the only new conflict is the include line in `CMakeLists.txt`, with PR 85.

## After the review

The review (`docs/verification/OPEN-FILTER-STRINGS-REVIEW.md` on `claude/review-open-filter`) approved `4a4f500c`. The lead then asked for these changes, and granted the files:

- **Hint:** the new text takes one line at 540 by 360. That alone didn't make it fully visible: the empty state was 286 pixels high between bars 264 apart, before this packet too. So the mascot is 72 instead of 96 pixels in windows less than 480 high.
- **Notice in the grid:** it stays for 60 ms a character, and at least four seconds.
- **Comment** in `src/core/photo_extensions.hpp`, naming the separate lists and the tests that compare them.
- **`docs/contracts/CAPABILITY.md`:** no longer quotes the text that is gone.
- **`README.md` is unchanged here.** `main` already names the formats in line 3 since PR 90, and a change to the old line would only conflict.

The new checks against the old text and the old time, then against the new text with the old mascot:

```text
FAIL!  : theEmptyStateFitsTheSmallestWindow() (38 to 322, between bars at 48 and 312)
FAIL!  : anotherFileIsExplained()
   Actual   (timer->property("interval").toInt()): 4000
   Expected (int(60 * notice.size()))            : 6960

FAIL!  : theEmptyStateFitsTheSmallestWindow() (37 to 323, between bars at 48 and 312)
```

With the changes (Windows, offscreen; `folder_grid` under the gate lock):

```text
translation_coverage_ui ... Passed   31.35 sec
format_fixtures ........... Passed   18.90 sec
open_filter_ui ............ Passed   16.97 sec
folder_grid ............... Passed  260.86 sec   74 passed, 0 failed, 4 skipped
```

At 125% and 150% text, the hint is still partly hidden at 540 by 360, as before this packet.
