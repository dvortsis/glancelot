# OPEN-FILTER-STRINGS review

- **Verdict:** APPROVED
- **PR:** [dvortsis/glancelot#91](https://github.com/dvortsis/glancelot/pull/91), `claude/open-filter-strings`
- **Base:** `03906e63a3ed10be4b44ec7eb5c38afbd370fcf1`
- **Head:** `4a4f500ca510574137d356bd8e5d95bb9a3b1ec0`
- **Later head:** `3c960d147561e5ce9db128ada0782f121551a535`, also APPROVED: see [Second round](#second-round)
- **Built and tested at:** `2efe31c34370b16c9cf970fec26d48c02f055a1c`. `git diff --stat 2efe31c3 4a4f500c` lists only `docs/handoff/OPEN-FILTER-STRINGS-HANDOFF.md`, so the results hold for the head
- **Reviewer:** fresh session, did not work on the packet. December 23, 2026, Windows 11, Qt 6.8.3, MSVC 2022

Nothing blocks. Note 1 is worth taking before the merge, or right after it.

## Notes (not blocking)

### 1. The empty-state hint loses its second half at 540 by 360 (`ui/Main.qml:1373`)

At the normal text size, the new sentence takes two lines, and the status bar covers the second. The user reads "or drop a photo here, such as a JPEG, PNG or camera RAW file. Arrow keys".

The empty state was already too tall for this window size. Measured there, with the status bar's top at y = 312:

| Text size | Base hint | New hint |
| --- | --- | --- |
| 100% | One line, y 300 to 323: the bottom of the letters is cut | Two lines, y 289 to 334: the second is hidden |
| 125% | One line, y 307 to 334: hidden | Two lines, y 293 to 348: the first shows |
| 150% | Two lines, y 297 to 362: cut | The same |

So it is worse at 100%, better at 125% and equal at 150%. The "Open a photo" button is visible every time, and at 800 by 600 and above everything fits. That is why it doesn't block.

A shorter sentence, measured to take one line at 100% just as the base did:

```qml
qsTr("or drop a JPEG, PNG or camera RAW file here. Arrow keys browse the folder.")
```

`exampleProblem()` in `tests/open_filter_ui_tests.cpp:52` asks for "a photo", so the hint then needs a check without it, and the catalog entry changes too. The height itself belongs to the packets for the smallest window.

### 2. The grid's notice is longer but still goes after four seconds (`ui/PhotoGrid.qml:451`)

It grew from 13 to about 21 words, plus the file name. Suggestion: `interval: Math.max(4000, 60 * panel.noticeText.length)`.

### 3. The handoff says that a new format is one line

Three short lists stay for good reasons: `rawExts` in `src/app/raw_preview.cpp`, `kPhotoTypes` in `src/app/diagnostics.cpp` and `kExtensions` in `src/app/xmp_engine.cpp`. Each has a test that fails when it differs (`format_fixtures`, `diagnostics`, `xmp_engine`), so nothing can drift unseen. Suggestion for the comment in `src/core/photo_extensions.hpp`: "Tests keep the copies in raw_preview.cpp, diagnostics.cpp and xmp_engine.cpp the same."

### 4. Older texts outside the grant

- `README.md:3` still says "Early alpha: JPEG, PNG, BMP, GIF …" without WebP, TIFF and TGA.
- `docs/contracts/CAPABILITY.md:28` quotes the Settings sentence that is gone.

## What was checked

### One list

- The table has the same 22 extensions in the same categories as the base's three `if` blocks. `imageCategory()` still takes `path.extension()` and folds ASCII only.
- Probed: `a.b.JpG` and `a.CR2` are photos. `.jpg`, `a.`, `a`, `a.jpg.txt`, `a.jpg ` with a space at the end, `a.jp` and `a.jpgg` are not. By reading, the base gives the same answers.
- **Cost:** 23 to 79 ns a file name, measured over a million calls. The base built up to 22 temporary paths for each name; the new code builds none, so large folders don't get slower. `photoFormats` takes 17 µs, and only cells of unsupported files read it.

### The Open dialog

- The first filter has all 22 extensions in lower and upper case, and "All files" is second.
- A RAW file shows in Qt's own dialog, where the base left it out.
- `FileDialog.HideNameFilterDetails` takes effect: the dialog's `options` read back as 32.
- The dialog's folder, title and handlers are unchanged.
- Mixed case such as `.Jpg` isn't listed on Linux. The base had the same gap, and "All files" reaches it.

### Texts

- They agree with `docs/SUPPORTED-CAPABILITIES.md`: JPEG, PNG, GIF, WebP, TIFF, BMP, TGA, and RAW through the embedded preview.
- The notice and the status message fit at 540 by 360, and the notice also at 150% text.
- A cell of an unsupported file gives a screen reader the full sentence.
- `--help` names no format.
- A file name with `%1` or `%2` in it stays as it is, because the name goes in last.
- **Catalog:** a script compared every `qsTr` and `translate` text in `ui/` and `src/app/` with `glancelot_en_XA.ts`: none missing, no duplicates. Three unused entries were already there on the base.
- The search for "alpha" finds transparency and the worker's message, as the lead allowed. "JPEG and PNG" and "JPEG/PNG" find nothing in `ui/`, `app/` and `src/app/`.

### Tests

- No fixed sleeps, and every wait has a 15 s deadline. Each test makes one window. Files go to a `QTemporaryDir`; screenshots only where the environment variable says.
- The extensions come from asking `isSupportedImage()`, so the test doesn't repeat the table.

## Output

Head code, offscreen on the performance cores. `open_filter_ui` had a temporary probe of this review in it, which is not committed:

```text
1/6 Test  #3: navigation .......................   Passed    3.70 sec
2/6 Test  #4: directory_listing ................   Passed   16.71 sec
3/6 Test #39: format ...........................   Passed   10.55 sec
4/6 Test #49: translation_coverage_ui ..........   Passed   28.05 sec
5/6 Test #78: format_fixtures ..................   Passed   14.62 sec
6/6 Test #79: open_filter_ui ...................   Passed   23.82 sec
100% tests passed out of 6
```

The committed test with `ui/`, `app/startup_intent.cpp`, `viewer_controller.{cpp,hpp}` and `navigation.cpp` from the base:

```text
FAIL!  : theDialogOffersEverySupportedPhoto()      size: 6, expected 44
FAIL!  : theDialogListsPhotosInUpperCaseToo()      size: 2, expected 6
FAIL!  : theEmptyStateGivesTrueExamples()
FAIL!  : anotherFileIsExplained()
FAIL!  : settingsHaveNoAlphaSection()
FAIL!  : theHelpTextNamesNoFormat()
Totals: 2 passed, 6 failed, 0 skipped, 0 blacklisted, 66809ms
```

The changed test in `tests/grid_ui_tests.cpp`, alone and under the gate lock; the rest of `folder_grid` was not run:

```text
PASS   : GridUiTests::startupStatusAndEmptyState()
Totals: 3 passed, 0 failed, 0 skipped, 0 blacklisted, 3509ms
```

## Merging with the open work

`git merge-tree` of `2efe31c3` with each head:

| Branch | Head | Conflict |
| --- | --- | --- |
| PR 78, `claude/tab-file-name` | `6140973e` | `docs/WORK-QUEUE.yaml` |
| PR 85, `claude/format-gaps` | `4196be2e` | `CMakeLists.txt`, include lines: keep both |
| PR 69, `claude/d1a-fit-first` | `827a882f` | `CMakeLists.txt`, include lines: keep both. That branch is behind `main`, and the conflict is with `main`'s own line |
| Batch 10, `lead/integrate-10` | `c0970c74` | None |

No hidden conflict in meaning was found. PR 85 opens more variants of formats already named, so the sentences stay true. PR 78's stricter placeholder check accepts the new entries by reading. FMT-ICO is being built on top of this packet: "ICO" then joins the sentences by itself.

## Unverified

- The native file dialogs of Windows and of Linux desktops: all runs were offscreen with Qt's own dialog.
- Linux: not built here.
- A real screen reader.
- `diagnostics`, `xmp_engine`, `failed_open_ui` and `recovery_startup` were not run in this review. The handoff reports passes for all but `xmp_engine`, which it doesn't mention.
- The merged trees were not built.

## Second round

**APPROVED** on `3c960d147561e5ce9db128ada0782f121551a535`. The diff `4a4f500c..3c960d14` was read; nothing was built or run, because a full gate was running. The test results named here are the author's, from the handoff.

- **Hint:** the text is the one suggested in note 1, which the first round measured at one line. The catalog entry equals the output of `pseudolocalize.py` for the new sentence, and the old entry is gone.
- **Mascot, 72 instead of 96 pixels in windows less than 480 high:** the arithmetic holds. The block is centred on y = 180. With one line of hint it was 286 high, from 37 to 323; the first round measured the hint's bottom at 322.4. With 24 less it is 262 high, from 49 to 311, between bars at 48 and 312. One pixel is left on each side. Windows of 480 and more keep 144 pixels.
- **Notice:** 60 ms a character, at least four seconds. `showNotice()` sets the text before it restarts the timer, so the new time counts. For the test's notice of 116 characters that is 6,960 ms, as the author's output says.
- **Comment on the separate lists:** the three tests it names exist and compare those lists.
- **`docs/contracts/CAPABILITY.md`** is right now. `README.md` on `main` already names all the formats, so note 4 is settled.
- **Tests:** `theEmptyStateFitsTheSmallestWindow` waits with a deadline and has no fixed sleep. The author shows it failing with the old text, and with the new text and the old mascot; the timer check fails with the old time. `exampleProblem()` no longer asks for "a photo", which the new hint doesn't say.

Not blocking, and no worse than on the base:

- At 125% and 150% text the hint is still partly hidden at 540 by 360, as the handoff says.
- With large targets on, the bars are 60 pixels high and the button 44, so by the same arithmetic the block (274) doesn't fit between them (240).

`git merge-tree` with today's heads: PRs 85 (`4196be2e`) and 69 (`827a882f`) conflict in the include lines of `CMakeLists.txt` only. PR 78 (`791c7420`) and batch 10 (`0b3bdfe5`) merge cleanly.

**Unverified:** this commit was not run by the reviewer. On Linux the one-pixel margin has not been measured; the hosted Linux run of the new test will show it.
