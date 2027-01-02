# Review: what was added to batch 27 after its join review

**Verdict for `e5f8bfdb`: APPROVED**, by reading, see "Second round" at the end. It counts once the runs listed there are as they have to be.

**First round, `df2f4d59`: CHANGES REQUIRED**, by reading. One blocking point, in the app, with a fix of one condition. Everything else in scope is right.

| | |
|---|---|
| Reviewed | `lead/integrate-27` at `df2f4d59` (PR 201); its last change to code or tests is `4796cb76` |
| Since | `545f5959`, the head of `BATCH-27-JOIN-REVIEW.md` |
| Scope | `c0cb4a6e`, `b3a299e9`, `f15acf77`, `5d9762aa`, `3d44b86c`, `4cfcb2cd`, `b7fac684`, `4796cb76`, the handoff, and the conflicts in the merge `5952c9a4` (root `CMakeLists.txt`, `app/main.cpp`, `ui/Main.qml`) |
| Not in scope | The commits of batches 25 and 26 in that range, which have their own reviews; corrections for Windows only that are still to come |

## Blocking

**B1. With the photo in a window of its own and the main window in the photo view, Stop still moves away under the pointer.** `ui/Main.qml`, `hideHud`: the controls stay while `app.downloadRect !== null`. `downloadRect` is null by definition when the preview is detached, so there the controls hide after 2.4 seconds also during a download. Then `cullingBar.allowed` is false, `pressFloor` is infinite, and the box goes down to the lower edge. The first movement of the pointer over the photo calls `wakeHud()`, the bar with the marks comes, and the box moves up by the bar's height and a gap. That is the fault that `b7fac684` describes: the download goes on, and the click can meet the bar and rate the photo. The Both view and the grid aren't affected, because the controls don't hide there.

- Fix: ask the box and not its place in the main window, `!progressBox.downloading` instead of `app.downloadRect === null`.
- Test: `aButtonStopsTheDownload` has the row "own window beside the grid" only, where the controls never hide. It needs one with the main window in the photo view, which has to be red without the fix.

## Not blocking

1. **Right to left, the sentence stands on the wrong side in the main window.** `previewProgressText` has `horizontalAlignment: app.rtl && !app.isDetached("preview") ? Text.AlignRight : Text.AlignLeft`. The main window mirrors as a window of its own does: both set `LayoutMirroring.enabled` with `childrenInherit`, and `nothingLiesOverTheDownload` shows that the row in the main window is mirrored. Qt 6.8.3 turns an explicit alignment around in a mirrored item (`QQuickText::effectiveHAlign()`). So `AlignRight` is drawn on the left, away from the icon, and lines that wrap are flush on the wrong side. `Text.AlignLeft` alone is right in both windows. No shipped language is written from right to left yet, so nobody sees it today. Best fixed together with B1, with a check of `effectiveHorizontalAlignment` in the "right to left" look.
2. **In the fault run the row "both" will probably be red for another reason than the one it is for.** The test puts the pointer 20 pixels below the button. Without the fix the button ends 20 pixels above the edge of the preview (712 and 732 in the run `diag3`), so the pointer is on the status bar, the marks never come, and the row fails at `cullingBar` being visible, after 15 seconds. The middle of the preview is on the photo in both cases and clear of the box in both of its places, so the row would then fail at "with the pointer on the photo it left ...".
3. **A download that begins while the controls are hidden** still has the box low until the pointer comes. A step by key or wheel shows them, and the download normally begins about 0.6 seconds later, so this needs a slow drive. `wakeHud()` at `fetch-begins`, outside focus mode and a slideshow, would close it.
4. **In a slideshow** the pointer brings the status bar, and the box moves up by it. The handoff names the exception. The bar with the marks doesn't come there, so no click can rate a photo.
5. Nothing checks that the controls hide again after the download. By reading they do: the timer starts itself anew and finds the box gone at its next turn.

## What was checked

- **The box covers nothing new.** In the Both view it stands above the bar's place. Where that leaves no room (`needsBarsPlace`: a small window, text at 200 percent) the bar isn't allowed, its place counts as free, and the box stays inside the preview. None of these values depends on the box's own place, so there is no loop. A copy's progress moves the bar and the box together. A lasting notice goes above the box through `noticeClear` where the two would meet. Below a box that keeps the place of a high bar free there can be room for a notice, which then moves above the box when the bar comes. The button doesn't move. The filmstrip and the status bar are taken out of the area first. Focus mode, arranging, comparing and the grid have no bar and keep the lower place.
- **Room for the numbers.** The measured sentence is the one that the controller translates, with the same context. The box is never wider than the preview, and the button goes below the text at the same limit as before.
- **The merge `5952c9a4`.** All include lines of both sides are there once. In `app/main.cpp` the variables of the QML engine are read after the engine is made and taken back after that; setting the import paths between the two changes neither. In `commandBlockedReason()` a photo that is held back comes first, then the kept marks, and `scopeAllows()` keeps both conditions.
- **`f15acf77`.** Only options that Qt itself takes with a value are asked for one. The check in `own_plugins` starts the program with `--no-resume`.
- **The changed tests still check what they are named for.**
  - `sidecar_move` reads both records, wants each complete and without an unknown item, and names the one item that was closed without a change.
  - `sidecar_default_ui` reads all pages and compares the whole list.
  - `mark_filter_ui` still takes the `.xmp` file away behind the app's back and follows the tile, the filter and the spoken text. Only the count of rows is different, as `SIDECARS` wants it.
  - `incomplete_photo_ui` starts the comparison through the window and wants it to show.
  - `display_names_ui` now looks at the panel's list and its path, which is more than before.
  - `recovery_ux` waits for the bar, and fails if it never has the message.
  - `batch27_join` makes a new window after a failed row only.

## Runs that have to confirm this

At `b7fac684`, `stop` was 8 of 9 green. `cloud_files_ui` was red in two lines of its own test, which `4796cb76` corrects. The runs of `4796cb76` had no result when this was written. B1 changes the app, so they count for the verdict only when repeated on the head with the fix.

| Run | Has to show |
|---|---|
| `stop` | `cloud_files_ui` green in all rows, with the new one; `culling_ui`, `lasting_notice_ui`, `batch26_join`, `batch27_join`, `input_layout_ui` green |
| `faults` | Red: `aButtonStopsTheDownload` "both" (at the place of the button, see note 2), "photo view" (at `hudVisible`) and the new row; `theJournalTellsACopyFromAMove`; `aSidecarThatGoesTakesItsRejectionAlong`; `aComparisonNamesIt`; `everyPlaceShowsItTheSameWay`; the rows of `batch27_join`, `unreadable_presets` and `path_writes` that the handoff lists |
| `room` | Red: every row of `aButtonStopsTheDownload`, at the width of the text |
| Whole suite, Linux, final head | Green, above all `recovery_process`, `recovery_ux`, `own_plugins`, `sidecar_move`, `sidecar_default_ui`, `mark_filter_ui`, `cloud_files`, `cloud_files_ui`, `incomplete_photo_ui`, `display_names_ui`, `keys_ui`, `batch26_join`, `batch27_join`, `path_writes`, `translation_coverage_ui`, `command_routing`. `culling_question_ui` waits for PR 204 |
| Whole suite, Windows, on the desktop, final head | The same programs green, and `reference_pin_native` |

The Windows run of `5952c9a4` has ended with 11 red programs of 164. Four of them aren't in the handoff's list for Windows, which was written at 142 of 164 (`incomplete_photo_ui` and `display_names_ui` are red for the causes in its table): `cloud_files` (seven rows and the time limit), `cloud_files_ui` (the button's place, corrected since), `keys_ui` (`itGoesOnInAComparison`) and `batch27_join` (`aHeldKeyPassesPhotosThatAreOnlyOnline`, compared photos). Of `cloud_files`, `theViewerLooksAheadOnlyAtPhotosThatAreHere` uses marked files and no sync program, unlike the other six, so it needs a cause of its own.

## Not verified

Nothing was built or run for this review. B1 and the notes are from reading the code, and the alignment from the source of Qt 6.8.3.

## Second round: `e5f8bfdb`

**Verdict: APPROVED**, by reading. Nothing blocking. Read: `df2f4d59..f5ef0163` and `f5ef0163..e5f8bfdb`. The commits after it, up to `4a725da3`, change only the handoff, which wasn't reviewed again. The Windows functions with a real sync root are still open and not part of this.

**The first round's points**

- **B1 is closed.** The controls stay while the box itself is downloading, in whichever window it is. The new row "own window, main window in the photo view" needs that condition.
- **Notes 1, 2, 3 and 5 are done.** The sentence is `AlignLeft` in both windows and the look "right to left" checks the side on which it is drawn. The pointer goes to the middle of the preview, which the test first checks to be clear of the box. The controls come with the download, and the photo-view rows check that they go again after it. Note 4, the slideshow, stays as the handoff names it.

**`wakeHud()` at `fetch-begins`**

- **The app doesn't start a download by itself.** What it opens on its own has no wish, and the photo is only offered. A download needs a step, an open, a retry or a rest on a photo by the person, or a slideshow, which is left out here. So nothing wakes the controls that nobody asked for. In focus mode they stay hidden.
- **A held key doesn't make them flicker.** Each step already wakes them through `invoke()`. Passing a photo ends its wait before the download begins. If one does begin under a held key, the controls are on already, and this only starts their 2.4 seconds anew.
- It moves no keyboard focus. In the grid, the Both view and a comparison the controls never hide, so nothing changes there.

**The tests**

- `batch27_join` and `keys_ui` compare by `fs_watch::key()`, which on Windows evens out separators and case. They still want the exact photo, and `batch27_join` still wants no download.
- `theViewerLooksAheadOnlyAtPhotosThatAreHere` now matches the app and `NAV-07`: with "continue", near the end of a folder, the viewer reads the first photo of the next one ahead. The old expectation, the next photo of the same folder, was never what it does. The second half proves that the look reaches that photo, so the first half isn't empty. The viewer's own check is what it tests. That the decoder refuses such a file as well is in `nobodyReadsAMarkedFile`, on Windows with real marks.

**Not blocking, both in that test**

1. **It can miss the fault that it is for.** `lookaheadState` reports the end of the look right before the decoder is started, and `workerStarted` comes only with `QProcess::started`, one turn of the event loop or more later. So `place.of("prefetch")` can still be empty when it is compared although a decoder is on its way. That start then passes for the one that the second half waits for. A short wait before the comparison closes it, such as `QTest::qWait(300); // sleep-ok: nothing may come now`, as `keys_ui` does it.
2. **The exact list can be red without a fault.** Each new look ends the decoder of the one before. Two starts between two polls leave `n1.png` twice in the list, and it never matches again. Wait until the list isn't empty, then check that it has no other name.

**Runs that count for `e5f8bfdb`**

| Run | Has to show |
|---|---|
| `stop` | Green: `cloud_files`, `cloud_files_ui` with four rows of `aButtonStopsTheDownload`, `culling_ui`, `lasting_notice_ui`, `batch26_join`, `batch27_join`, `input_layout_ui`, `keys_ui` |
| `faults` | Red in `aButtonStopsTheDownload`: "both" at "with the pointer on the photo it left", "photo view" at "the download didn't bring the controls", "own window, main window in the photo view" at "the controls went during the download". Red in `nothingLiesOverTheDownload`: "the sentence stands away from its icon", right to left. Red: `theViewerLooksAheadOnlyAtPhotosThatAreHere` at the first comparison of the list, and the rows named in the first round. "own window beside the grid" stays green |
| `room` | Red: all four rows of `aButtonStopsTheDownload`, at the width of the text |
| `hud` | Red: the two rows with the photo view, at "the controls went during the download". The other two green |
| Whole suites on the final head | As in the first round. On Windows above all `keys_ui` (`itGoesOnInAComparison`), `batch27_join` (`compared photos`), `cloud_files` and `cloud_files_ui` |

If `theViewerLooksAheadOnlyAtPhotosThatAreHere` is green in `faults`, note 1 has happened and has to be fixed first.
