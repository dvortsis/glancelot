# Review: test changes of January 2 (CLOUD-FILES, D4)

By reading. Nothing was built or run for this review.

| | Reviewed | Verdict |
|---|---|---|
| 1. Online files | `lead/integrate-27`, `e5f8bfdb..a3c18340`, tests and runbook (PR 201) | `a3c18340`: **CHANGES REQUIRED**, B1 and B2. `ce1c9524`: **APPROVED**, see "Second round" at the end |
| 2. Monitor colours | `claude/d4-monitor-colour`, `07124aa7..6acf690b` (PR 203) | **APPROVED** |
| 3. The turning icon | `claude/small-jan2`, `cf67543d..d66bd5b6` (PR 205) | **APPROVED** |

No fixed sleep without a reason, no deadline under 10 s, and no new comparison of paths as text in any of the three.

## 1. Online files

### Blocking

**B1. On a desktop too, a refused download skips the tests, and the program is green** (`tests/cloud_files_tests.cpp`, `readOne()` and `NEED_SYNC_ROOT`). The skip looks at the error code alone and never asks whether there is a desktop. If Windows refuses on the gate's desktop, for example because downloads for this program are blocked under "Automatic file downloads", or after a change to how the test registers its folder, nine functions skip and the gate passes. Only a person who searches the log for `SYNC-ROOT-` would see it.

- Fix: skip for a refusal only without a desktop, and fail with the same text on one. `hasDesktop()` does this already in `tests/render_reuse_tests.cpp` and, on D4's branch, in `tests/canvas_stage.hpp`. Its comment gives the same reason.
- `SYNC-ROOT-MISSING` has the same gap, and had it before this change. It also skips for "no photo", "no folder" and "the provider says nothing", which are faults of the test or its program. The new comment says "Only a refusal by Windows skips the cases". On a desktop these should be red. If a hosted machine really can't register a folder, let only that answer skip.

**B2. A pointer that the test doesn't know of holds the controls** (`tests/cloud_files_ui_tests.cpp`, `aButtonStopsTheDownload`). It makes one row red and lets a check in another pass without reason. This is the open row, "own window, main window in the photo view", red at line 264 in `b27-a3c18340-toast.log`. The trace `b27-a3c18340-diaghud.log` shows it: of all that keeps the controls, only `topBar.hovered` is true. The app is right.

- Qt's offscreen platform starts with its pointer at 10,10 and tells a window that is shown over that point that the pointer has entered it (`QOffscreenCursor`, `QOffscreenWindow::setVisible`, Qt 6.8.3). In the main window that is the top bar. `QTest::mouseMove` ends this hover only if it moves in that same window. In the red row the test moves the mouse only in the photo's own window. On a real screen the system reports when the pointer leaves.
- **The check "the controls went during the download" can't fail in the row "photo view".** There the trace has `"top":true` when the box shows, which is before the first move of the mouse and before that check. So the hover keeps the controls, whatever `hideHud` says about the download. In the row with the photo's own window the hover was false when the box came and true before the click, so there it depends on the moment.
- Fix: in both rows, move the mouse in the **main** window to a place clear of its bars before the download begins, and check that the top bar isn't hovered right before `hideHud` is triggered for the first time. A move only before line 264 would turn the row green and leave the earlier check empty. A move over the photo wakes the controls, so it has to come before the test hides them.

### Right

- **A stopped download.** The test asks Windows through a handle of its own whether the reading process is gone. It was waiting before Stop, and it is gone after it, while the sync program still holds the file. If the app only pretended to stop, the wait for the process would be red. Qt reports the end from the same process handle, so the check right after it can't be early. The file is still online at the end because the sync program holds it, not by timing.
- **The callback is only reported.** Microsoft's page for `CF_CALLBACK_TYPE` calls it usual after a cancelled request and doesn't name a process that ends. Wanting it tested Windows and not the app.
- **The first read.** A refusal is told apart from every other error: no answer, a lost sync program, other content and a file that stays are red in each function. Its traces are removed, so "nothing was downloaded" still counts from zero, and the folder still has the 11 photos that a test wants.
- **The look-ahead.** The wait of 300 ms has its reason. `cloud-tests-036c9822-online-faults.log` shows both faults red at the first comparison and the control green, and `-online.log` is green. A start that is later than 300 ms could still pass there. For the photo of the same folder the last comparison would catch it; for the online one it wouldn't. That is good enough.
- **The second message.** The expectation is exact for all four rows: it shows only in the main window in the photo view, and never in the window with the box. By the code it doesn't depend on timing.
- **The runbook** says what a person sees and promises nothing about OneDrive.

### Not blocking

1. The handoff says that the faults of the look-ahead show `p2.png` and `n1.png`. The log has only the sizes of the lists. Printing the list would show that each is red for its own photo.
2. Over SSH, `aSyncedPhotoIsNotDeletedOutright` was green without a download and is skipped now. The desktop run covers it.

### Rows that count

| Run | Has to show |
|---|---|
| `toast`, or its successor, on the head with B2's fix | `cloud_files_ui` green, all four rows of `aButtonStopsTheDownload` |
| `faults`, on the head with B2's fix | Red in `aButtonStopsTheDownload`: "both" at "with the pointer on the photo it left", "photo view" at "the download didn't bring the controls", "own window, main window in the photo view" at "the controls went during the download". Red at line 264 doesn't count. Red: `nothingLiesOverTheDownload` at the side of the sentence, `theViewerLooksAheadOnlyAtPhotosThatAreHere` at the first comparison, and the others of the handoff's list. "own window beside the grid" stays green |
| `room`, of `a3c18340` or later | Red: all four rows, at the width of the text |
| `hud`, on the head with B2's fix | Red: the two rows with the photo view, at "the controls went during the download". The other two green |
| `win-cloud-tests`, over SSH | It compiles. `SKIP` with `SYNC-ROOT-REFUSED` in the functions that need the folder, no wait up to the time limit, `theViewerLooksAheadOnlyAtPhotosThatAreHere` green |
| `desk-cloud-tests` and the full gate | No `SYNC-ROOT-` anywhere. `PASS` for `browsingASyncedFolderDownloadsNothing`, `openingASyncedPhotoDownloadsIt`, `aSyncedDownloadCanBeStopped`, `aSyncedDownloadThatFailsSaysWhy`, both rows of `copyingAndMovingASyncedPhotoReadsIt`, `aSyncedPhotoIsNotDeletedOutright`, `aFreedFileIsAnotherVersion`, `aBrokenOffRunIsClearedByTheNext`. The lines `CANCEL-FETCH:` (either answer) and `ALLOCATED` |

`faults` and `hud` of `a3c18340` can't confirm the two rows with the photo view: by B2, "photo view" passes the check that `hud` is for. Their other rows count. B1's fix is for Windows only and needs the two Windows runs again.

## 2. Monitor colours

The cause is right: in `desk-d4-02081417.log` the test ended its wait for the second display before the profile had changed (`tables.size()` 0 in place of 1). Worked out again from the numbers in the test, for the colour of its photo and in the channel that differs most:

| | Of 255 |
|---|---|
| Before: gamma 2.2 and Display P3 | 2, which the comparison allows |
| Now: Adobe RGB and Display P3 | 8 |
| Adobe RGB and no conversion | 18 |
| Display P3 and no conversion | 11 |

The comparison allows 2, so no picture can pass for two of the three when they are more than 4 apart. That is what the new line checks, for all three pairs and before the first wait. It fails at once if somebody picks displays or a photo that are too alike. The canvas with Adobe RGB is checked by itself in `aPhotoMatchesTheReference`.

| Run | Has to show |
|---|---|
| `d4-6acf690b-plain` | `output_colour_app` green, with the other rows that `D4-REVIEW-R2.md` names |
| `d4-6acf690b-faults` | `d4_control_app` **green**, or the three below prove nothing. Red: `d4_fault_f2` at the first display, `d4_fault_s` right after the second display shows, at the count of uploads, of textures or of decodes, `d4_fault_h2` at the wait for the photo without conversion. The others as in `D4-REVIEW-R2.md` |
| `desk-d4` of `6acf690b` | The same five rows, and not skipped |

In the desktop run of `07124aa7`, `h2` and `s` were red at the same line as the control, so that run says nothing about them.

## 3. The turning icon

The cause is right: in Qt 6.8.3 an item without a parent never counts as visible once that is worked out again (`QQuickItemPrivate::calcEffectiveVisible`). In the app every icon has a parent, so the test is now closer to it. The parent outlives the icons. `small-jan2-d66bd5b6.log` is green. Nothing was made weaker: the numbers of running and of made animations and the angle are compared as before.

| Run | Has to show |
|---|---|
| `small-jan2-d66bd5b6-tilt` | Red only in `anIconTurnsWhileItIsASpinner`, at the **rotation** (40 in place of 0). If it is green or red elsewhere, the check of the angle proves nothing |
| `small-jan2-d66bd5b6-faults` | `window_start_ui`: red in `onlyASpinnerHasAnAnimation`, and in `anIconTurnsWhileItIsASpinner` at the first count of running animations after the icon **becomes a spinner** (0 in place of 1), not after it was hidden. The rest as in `SMALL-JAN2-REVIEW.md` |

Not blocking: the test takes the usual animation. The one for a lost graphics card (`careful`) has the same line and isn't tried.

## Not verified

The lines for Windows only haven't been compiled at this commit. `6acf690b` has no finished build yet. Every run that is listed above as still to come.

## Second round of 1: `ce1c9524`

**Verdict: APPROVED**, by reading. Read: `a3c18340..ce1c9524` in `tests` and the changes to the handoff. No line of the app has changed.

**B2 is closed.** In both photo-view rows the pointer goes to the middle of the main window before the test hides the controls, and the test waits until neither bar is hovered.

- The check right before `hideHud` names the reason if a pointer is on a bar after all. So from there on only the download can keep the controls, and a fault in that condition turns the row red.
- The move can't empty the check "the download didn't bring the controls". It is delivered at once, so its own wake comes before the controls are hidden. Qt repeats a hover at the same place without reporting a move, and the photo keeps its place when the controls go.
- In the row with the photo's own window, the last check has the pointer in the middle of the main window, so line 264's old cause is gone.

**B1 is closed.** `hasDesktop()` decides, in a header that `render_reuse` uses too, with the same code as before. On a desktop a refused download and a folder that can't be managed are red in every function that needs them, with the reason. Without a desktop they skip. Every other error is red in both.

**The two other skips should be red too, without asking for a desktop.** They are `The folder with such a file couldn't be made` (`aSyncedPhotoIsNotDeletedOutright`) and `The test's sync program couldn't free the file` (`aFreedFileIsAnotherVersion`).

- Both are reached only after the first download has worked, so Windows has already let the test manage its folder. What fails then is the test's own program, or something that has to be looked at.
- Each skips what its function is for: that a folder with an online file in it isn't deleted, and that a freed file counts as another version. The word `SYNC-ROOT-` doesn't find them in a log.
- Replace each `QSKIP` by a `QVERIFY2` with the same text. In the desktop run of January 2 both were `PASS`, so nothing known turns red. Freeing opens the file for itself alone, so another program could be in the way for a moment. If that ever happens, the message has the error, and the test can try again.
- Not blocking: both are older than this change, and the rows below show whether they ran. It can go with the next change to this file.

**Not blocking**

1. `claude/d4-monitor-colour` has the same `hasDesktop()` in `tests/canvas_stage.hpp`. A program that includes both headers doesn't compile. When D4 joins, let `canvas_stage.hpp` include `desktop_session.hpp` and drop its copy.
2. The handoff still says that a refusal always skips and that the program is green then, and it names the runs of `a3c18340`.
3. Whether the hosted Windows machine counts as a desktop, and lets a test manage such a folder, isn't known. If not, `cloud_files` is red there, with `SYNC-ROOT-` in the message.

**Rows that count on `ce1c9524`.** They take the place of the table in part 1.

| Run | Has to show |
|---|---|
| `b27-ce1c9524-toast` | `cloud_files_ui` green, all four rows of `aButtonStopsTheDownload` |
| `b27-ce1c9524-hud` | Red: "photo view" and "own window, main window in the photo view", both at "the controls went during the download". The other two green |
| `b27-ce1c9524-faults` | `aButtonStopsTheDownload`: "both" at "with the pointer on the photo it left", "photo view" at "the download didn't bring the controls", "own window, main window in the photo view" at "the controls went during the download"; "own window beside the grid" green. `nothingLiesOverTheDownload` at the side of the sentence, `theViewerLooksAheadOnlyAtPhotosThatAreHere` at the first comparison, and the others of the handoff's list |
| `b27-ce1c9524-room` | Red: all four rows, at the width of the text |
| In each of these | Nowhere "the pointer is over a bar and keeps the controls by itself", and no red at the wait for the bars before the download. Either means that the row says nothing about its fault |
| `win-cloud-tests-ce1c9524`, over SSH | `cloud_files_tests` and `render_reuse_tests` compile. `SKIP` with `SYNC-ROOT-REFUSED` and "There is no desktop in this session" in the functions that need the folder. No red, no wait up to the time limit |
| `desk-cloud-tests` of `ce1c9524`, and the full gate | In `CloudFilesTests` the only `SKIP` is `whatTheShellDoesByItself`. `PASS` for the functions that part 1 names, above all `aSyncedDownloadCanBeStopped`, `aSyncedPhotoIsNotDeletedOutright` and `aFreedFileIsAnotherVersion`. The lines `CANCEL-FETCH:` (either answer) and `ALLOCATED` |
| The full gate | `render_reuse_app` green and not skipped, because its question for a desktop has moved |

**Not verified:** nothing of `ce1c9524` was compiled when this was written. That a refusal on a desktop turns the tests red is from reading; no run shows it.
