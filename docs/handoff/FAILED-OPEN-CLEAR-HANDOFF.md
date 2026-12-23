# FAILED-OPEN-CLEAR handoff

Written for: the lead and the fresh-context reviewer. Implementer: a Claude Code (Opus) subagent. It did not review this packet.

| | |
| --- | --- |
| Branch / PR | `claude/failed-open-clear`, PR 55 |
| Base | `2eb79604e17dd156d4c83b06ec3031d0cbc85c71` (`origin/main`), not stacked |
| Code tip | `bb6bc0dce44f38317619f5eea8e88c6c1d621214` (the commit after it only adds this file) |

The ui-design-skills were read before the QML edits (application-interface-design, layout-spacing, typography-ui, iconography-ui, component-geometry, motion-ui; responsive-layout and design-review in part).

## What the person sees

**A photo that cannot be opened.** The canvas and the size label clear. Zoom, Fit and Rotate are disabled, as buttons and as commands. The canvas shows the file's name and one reason, in the Both view's design, and it stays when the bars hide.

| Case | Reason |
| --- | --- |
| Empty file | This file is empty (0 bytes). Copy or download it again. |
| Cut short | This photo is damaged or incomplete. Try another copy of the file. If even the size can't be read: This photo is damaged or incomplete, or it is more than 32,768 pixels on one side. Try another copy of the file. **Exception:** a JPEG cut in its pixel data still opens, with the part that arrived (see the open question). |
| One side over 32,768 pixels | The same sentence, because the worker reports both cases with one message. |
| Too many pixels | This photo is too large. Glancelot opens photos of up to about 67 megapixels. |
| File gone | This file is no longer there. It may have been moved, renamed or deleted. |
| No permission, or in use | Glancelot can't read this file. Check that you have permission to open it and that no other program is using it. |
| Extension not supported | Glancelot can't open this type of file. Choose a photo, such as a JPEG or PNG. |
| Supported extension, other content | This file isn't a photo Glancelot can read. It may be damaged, or its name may have the wrong extension. |
| Not enough memory | There isn't enough free memory to open this photo. Close other programs, then open it again. |
| Timeout, decoder stopped or missing, malformed reply | One plain sentence each; the worker's raw text goes to the trace only. |

**The photo on screen changes on disk and can't be read again.** The picture stays, and zoom, Fit and Rotate keep working. If it still can't be read once it settles, a message stays at the top of the canvas: "This photo changed on disk, and the new version can't be shown." plus the reason. It goes when the photo can be read again or another one opens.

**Notices.** A success keeps the check mark, a refusal has the information icon, and a failure has the alert icon.

## How it works

- `ViewerController::fail()` is the only place that clears. It announces a failed open through the existing `viewCommand` signal (`"open-failed"`; `"reload-failed"` for the other case), so no shared header changed. `Main.qml` keeps the reason, because any later note replaces `viewer.status`.
- **Open or reload.** An automatic re-read of the path whose pixels are on screen is a reload. Everything else is an open: another photo, a first load, F5, or opening the same file again.
- **Settled rule for a reload** (changed in round 2). Each failed re-read restarts one 3-second timer, and any `open()` stops it. When it fires, the file is read once more, and the message shows only if that read fails too. Three seconds covers the watcher's longest debounce (500 ms) plus its poll (2 s).
- **Retries under the message** (round 2). A cause that can pass without the file changing (locked, unreachable, gone, changed while reading, timeout, low memory) is tried again after 2 s, 5 s, then every 15 s. Other causes wait for a change to the file. A retry keeps the generation, `loading` and the picture, so nothing flickers. It waits while a step of the user's is pending or no window is visible, and any `open()` cancels it.
- `imageReady` stays false for a kept picture, so commands that act on the file follow the rules they had.

## Decisions taken

1. Reused the Both view's state panel. Alternative: a second component with the same design.
2. The error stays while the same bad file is read again automatically, so it doesn't blink.
3. When the error is too tall for the space between the bars (200% text in a 540x360 window), it drops the glyph and is drawn smaller, never below half. Alternative: clipping, or a scroll area that would take the wheel from navigation.
4. A locked zoom survives a bad file in between.
5. The next photo loads over the interface background after an error, not over black.
6. The zoom button shows "–" with no picture.
7. The reason depends on the watcher's first look at the file. If the decoder finishes first (over 100 ms late), an empty file can briefly show the general reason, until the late baseline's existing second read corrects it. Alternative: checking the file on the UI thread, which could block on a network drive.

## `tests/fs_watch_tests.cpp`

`malformedRevisionReply` and the deadline row of `revisionWorkerSupersededOrTimedOut` call `previous()` from b.png to a.png. Both therefore model a failed open of a photo that isn't on screen, not a reload. They now expect the cleared canvas, and the first also expects the plain reason. The reload case has its own tests, `savedInTwoHalvesNeverShowsTheError` and `aChangeThatStaysUnreadableKeepsThePicture`.

## Grant check

`git diff --name-only 2eb7960..HEAD`: `CMakeLists.txt` (one include, one QML line), `cmake/FailedOpenTests.cmake`, `docs/handoff/FAILED-OPEN-CLEAR-HANDOFF.md`, `src/app/viewer_controller.cpp`, `tests/failed_open_ui_tests.cpp`, `tests/fs_watch_tests.cpp`, `translations/glancelot_en_XA.ts`, `ui/ChangedPhotoNotice.qml` (new), `ui/DeleteFlow.qml`, `ui/Main.qml`. All are granted; `fs_watch_tests.cpp` and `DeleteFlow.qml` by the lead during the task, for the two tests and the notice only. `git merge-tree` reports no conflict with `claude/b1-asset-ui`.

All refusals in `DeleteFlow.qml` pass a kind; none is left over. The catalog lines were added by script in lupdate's format, because no `lupdate` was found on this PC.

## Fail-before evidence

**On the base** (`viewer_controller.cpp`, `Main.qml` and `DeleteFlow.qml` from `2eb7960`, tests from this branch). The ctest run stopped at its 600 s limit, because failing waits are long, so the remaining functions were run directly. Of the theme and size rows, two were run on the base.

```
stepOntoABadFile, all 7 rows            FAIL (the previous picture is still there)
failsWhileTheBarsAreHidden, aLaterNoteDoesNotReplaceTheReason, deletedAfterTheListing, notAllowedToRead,
notEnoughMemory, openedByDialogAndDrop, moveOnByWheelAndFilmstrip
                                        FAIL (the previous picture is still there)
unlistedExtensionAsTheFirstOpen         FAIL (no error state on the canvas; status: This alpha supports JPEG, ...)
failedBeforeTheWindowLoaded             FAIL (previewState not visible)
bothViewKeepsItsError                   FAIL (This alpha supports JPEG, PNG, ...)
aChangeThatStaysUnreadableKeepsThePicture  FAIL (changedPhotoNotice not shown)
theOutputDropsThePreviousPhotoToo       FAIL (p2.png never routed)
fitsEveryThemeAndSize light-100-1180    FAIL (previewState not visible)
fitsEveryThemeAndSize light-200-540-both FAIL (the error leaves its pane)
fs_watch: malformedRevisionReply, all 6 rows, and revisionWorkerSupersededOrTimedOut(deadline)
                                        FAIL ('viewer.image().isNull()' returned FALSE); Totals: 75 passed, 7 failed
```

**With one part of the fix taken out,** for tests that pass on the base or fail there only because an object has no name:

```
fail() clears on a failed reload too    savedInTwoHalvesNeverShowsTheError  FAIL (canvas 0x0, expected 64x48)
the locked zoom is not saved            zoomLockSurvivesABadFile            FAIL (zoom 1, expected 2.5)
the notice icon is always "check"       refusalsNeverCarryTheCheckMark      FAIL (reference-pin: check)
```

**Regression guards, not fail-before.** `aJpegCutInItsPixelsNeverShowsThePreviousPhoto` passes on the base, because the reader accepts the file. In `aLateFailureNeverReplacesANewerPhoto`, the checks that the newer photo stays also hold on the base, where `open()` already cancels the older decode; only the last check, the error for the same file when it is waited for, fails there.

## Test results on this PC

Windows, offscreen, on performance cores, no baseline failures. QTest totals:

```
On the code tip:
failed_open_ui            58 passed, 0 failed, 0 skipped
On 5f39b5c (same product code; only failed_open_ui_tests.cpp changed after it):
fs_watch                  82 passed, 0 failed, 0 skipped
command_handlers_ui       34 passed, 0 failed, 0 skipped
late_baseline, fs_watch_ui, monitor_customization_ui, layout_presets_ui   ctest: Passed
On 490220f (before open() took the reload flag first):
input_ui                  35 passed, 0 failed, 1 skipped
literal_text_ui           79 passed, 0 failed, 0 skipped
translation_coverage_ui   10 passed, 0 failed, 0 skipped
stack_confirm_ui          30 passed, 0 failed, 1 skipped
high_contrast_ui          11 passed, 0 failed, 0 skipped
export_ui                 55 passed, 0 failed, 0 skipped
reference_pin             19 passed, 0 failed, 2 skipped
monitor_output            40 passed, 0 failed, 2 skipped
command_routing            7 passed, 0 failed, 0 skipped
cache                     10 passed, 0 failed, 0 skipped
```

Hosted CI on `5f39b5c` failed in `failed_open_ui` only, on Windows and Linux; everything else passed, the folder-grid tests included. Both causes were in the test. `fitsEveryThemeAndSize` measured the error before its first layout pass; local runs had passed because taking a screenshot forces that pass. It now waits for the layout, and the text fits in all 32 combinations. On Linux, the odd file name contained a slash.

`viewer_acceptance` and `folder_grid` were not run here. `grid_ui_tests.cpp` has tests of the failed preview (`failedAndInaccessiblePreviewStates`, `auditFailedCurrentPhotoCanBeRetriedFromGrid`), so the hosted jobs are their only run; they passed on `5f39b5c`.

`fuzz-smoke` failed on an earlier push, because the new test needed a target that exists only with `BUILD_TESTING`. Its CMake file is now inside `if(BUILD_TESTING)`, and a Windows configure with `-DBUILD_TESTING=OFF` succeeds.

## Screenshots

Offscreen, not committed: 32 theme, contrast, text size, window size and view combinations, plus single cases. The implementer looked at eleven, including the tightest ones, and found nothing clipped in the error state. In a 540x360 window at 200% text, the top bar's file name runs under Settings; this packet doesn't touch the top bar.

## Unverified

- On a real GPU: the software renderer can't draw the canvas, so the kept picture is checked by its pixels, not by eye.
- Network drives, a real screen reader, and physical displays.
- "No permission" was tested with a file another handle keeps locked, not with an access rule.

## Open questions for the lead

1. **A JPEG cut in its pixel data opens with the part that arrived.** Qt's reader accepts it, so no error is shown. The same can happen for a moment when another program saves a JPEG in two halves. Refusing it needs a check in the worker, which this packet doesn't own. Should D1B, or a follow-up, take it?
2. The worker uses one message for "size unreadable" and "over 32,768 pixels". Two messages would allow two exact reasons.

# Round 2: the review's findings

Review: `docs/verification/FAILED-OPEN-CLEAR-REVIEW.md` on `claude/review-failed-open-clear` (`dd15cf2`), of `9ff5ffc`. Fix range: `9ff5ffc..84e9cc9ae25c30bedf394f64d26a72be5d3ef775`, which starts with a merge of `main` (`ff56b6c`) without conflicts. Where this section and the text above differ, this section holds.

| Finding | Fix |
| --- | --- |
| 1 message over a readable file | One more read before the message, then the retries above. |
| 2 settling rule untested | `aChangeThatStaysUnreadableKeepsThePicture` measures the time from the last failed read to the message. |
| 3 message cut off | It wraps and grows to the room between the bars. Only if that is too small does the rest scroll, by wheel, drag, or Up and Down after Tab. |
| 4 command search | `openFailed` now blocks all nine commands as keys and in the command search, where the reason is "No photo is shown". While a photo loads, or with none open, keys and chords work as before. (`4208d47` blocked them then too, which hosted `folder_grid` and `input_ui` caught.) |
| 5 refused pastes | `TransferFlow` sends only refusals through that signal, so they pass "info". |
| 6 `malformedRevisionReply` | It also asserts the trace line of the revision check. |
| Minor: output after two bad files | The output now gets the second file's path. |

The review's other minor points (pinning a kept picture, a rename inside Glancelot, the "Opening" pill before the message) are unchanged.

**Decision taken.** `showNotice` now defaults to "info", and the one success passes "success". Before, the default was success. A forgotten argument can no longer give a refusal the check mark, and `git merge-tree` against PR 59 (`1da9976`) has no conflict; with the old default it had one in `DeleteFlow.qml`.

## Mutations

Each row is one change to the fixed code, run against the test named.

```
M1  reopen() skips "is this photo on screen"      aChangeWhileLoadingIsStillAnOpen           caught
M6  a renamed photo is not recorded as shown      aRenamedPhotoKeepsItsPicture               caught
M7  a passing failure in a background check       aBackgroundCheckThatFailsKeepsThePhoto     caught
M11 the settling time is 0 ms                     aChangeThatStaysUnreadableKeepsThePicture  caught (told after 75 ms)
Q1  openFailed does not compare the file          theErrorIsNotShownUnderTheNextName         caught
Q2  the message is not reset after a good read    aFileHeldByAnotherProgramHealsByItself     caught
Q7  no error if it failed before the window       failedBeforeTheWindowLoaded                caught
N1  no retries                                    aFileHeldByAnotherProgramHealsByItself     caught
N2  every cause is retried                        aCauseThatStaysIsNotRetried                caught
N3  a hidden window still reads                   retriesSlowDownAndOnlyRunForAVisibleWindow caught
N4  the retries do not slow down                  retriesSlowDownAndOnlyRunForAVisibleWindow caught
N5  no second read before the message             aFileHeldByAnotherProgramHealsByItself     caught
R1  the command search ignores the state          unlistedExtensionAsTheFirstOpen            caught
R2  zoom-50/200/400 and hold-actual left out      unlistedExtensionAsTheFirstOpen            caught
R3  a refused paste gets the check mark           refusalsNeverCarryTheCheckMark             caught
R4  the message's height has no limit             theChangedMessageFits, both 200% 540x360   caught
```

Survivors, and why they have no test:

- **M4** (`open()` does not stop the timer): the timer's handler checks the state, so a late timer does nothing. **M5**, that check, has a test since round 3; the reason given here before was wrong.
- **M12** (the "on screen" check in `fail()`): a reload starts only when the photo is on screen, and every way to another photo goes through `open()`, which ends the reload. The check is a second barrier.

Not tested: the 15-second step itself, only that the second pause is longer than the first; low memory as a retried cause; and the wait for a pending step, because the test of a step during a hanging retry covers only the cancel.

## Test results, round 2

Local, Windows, on `4208d47`. After it, only when picture commands are blocked, one object name, and `failed_open_ui_tests.cpp` changed.

```
failed_open_ui 75 passed      fs_watch 82 passed            asset_group_ui 70 passed
literal_text_ui 79 passed     command_handlers_ui 35 passed input_ui 35 passed, 1 skipped
stack_confirm_ui 30 passed, 1 skipped    reference_pin 19 passed, 2 skipped
high_contrast_ui 11 passed    translation_coverage_ui 10 passed
command_routing 7 passed      late_baseline 6 passed        fs_watch_ui 3 passed
0 failed in each
```

Hosted, full suite, on `5b6fd4d`, the final product code: Windows 69 of 69, Linux 68 of 68, `folder_grid` and `input_ui` included. On Linux, `failed_open_ui` passed only on its retry: `theChangedMessageFits(200-540)` measured the room before the bars were back. The last test commit waits for them. That commit has not run on this PC, because a full gate held it; the hosted run on the PR's head covers it.

# Round 3: the second review's findings

Review: `docs/verification/FAILED-OPEN-CLEAR-REVIEW-R2.md` on `claude/review-failed-open-r2` (`700ce2d`), of `7311f1b`. Code range: `7311f1b..9e731242827032d48ca385928b6076779cf05b3c`. Where this section and the text above differ, this section holds.

| Finding | Fix |
| --- | --- |
| 1 the message over another item | `changedShown`: only while the preview shows that photo. A re-read of the photo keeps it, so it doesn't blink. Coming back with the grid's cursor no longer opens the photo again, which would have dropped the picture and the message. |
| 2 large photos and low memory | See "Memory" below. |
| 3 keyboard in the Both view | Tab: photo, message, split handle, grid. Shift+Tab goes back the same way. In the photo view the order is unchanged. Up and Down scroll; Escape returns to the photo. The scroll area has the text as its name and the role "static text". When the message goes, the focus returns to the photo and the scroll position to the top. |
| 4 retries without a test | Each of the six has one; see "Mutations". |
| Note: `reloadCanPass` | Removed. |

The notes about the first read for a hidden window and about a folder that can't be listed are unchanged.

## Memory

**Cause, reproduced.** With the old rule, `largePhotosOpenReloadAndFollowEachOther` fails at 48 MP on the first open when 512 MB is free. With only the old 1 GiB cap, the 60 MP photo opens, but fails when it is saved again.

**Rule** (`DecodeClient::memoryAllowance(priority)`):

- Opened photo: min(1.25 GiB, max(40% of free, min(25% of total, 50% of what can still be committed))). The cap is `(kBuffersPerDecode + 1) * kMaxPixelBytes`; the controller's check uses the same constant.
- Prefetched neighbour: min(1 GiB, 40% of free), as before.
- Exact boundary: one 8192x8192 photo after another needs exactly 1.25 GiB. It opens at that allowance and is refused at one byte less (`theLargestPhotoNeedsExactlyTheWholeAllowance`).
- Linux: only the cap applies there, today and after this change. The cap had the same defect, so the new one applies. Free memory isn't looked at, so the other defect can't occur.
- `DecodeClient::testMemory` replaces the PC's figures. It exists only with `GLANCELOT_FS_WATCH_TESTING`.

**A real shortage.** An open refused for lack of memory is now tried again at the pace of the other retries (2 s, 5 s, every 15 s), for a visible window only, and the error doesn't blink. Before, only a changed photo was tried again.

## Decisions taken, round 3

1. The message now ends "Close other programs, and it will open by itself." It said "then open it again", which is no longer needed.
2. Only lack of memory makes a failed *open* retry. A locked or missing file still waits for a change or for the user, as before.
3. The prefetch cap stays at 1 GiB, because "as today" includes the cap.
4. In the Both view the message comes right after the photo, not at the end of the order.

## For the lead

1. Done in the follow-up below: `docs/contracts/RESOURCE-LEDGER.md` and `docs/PERFORMANCE-STRATEGY.md` state the new memory rule.
2. **Now tested, see the follow-up:** `IoScheduler` also limits running jobs to 256 MiB together. A photo close to the 67 MP limit is refused if a thumbnail is being made at that moment. It now opens by itself about 2 s later, after a short error. The fix belongs in `io_scheduler.cpp`, which this packet doesn't own.
3. If free memory is ample but almost nothing can be committed, the 40% share still admits the photo, as the decided formula says. The transfer buffer or the copy then fails with the same message.

## Mutations, round 3

One change each, against the test named. All caught.

```
the message ignores what the preview shows     theChangedMessageBelongsToItsPhoto
the message hides during a re-read             theChangedMessageBelongsToItsPhoto
coming back opens the photo again              theChangedMessageBelongsToItsPhoto
Tab can't reach it (photo view)                theChangedMessageFits(200-540)
Tab / Shift+Tab skips it (Both view), 2 rows   theChangedMessageFits(200-540-both)
the focused pane stays the grid                theChangedMessageFits(200-540-both)
Escape not handled / left to shortcuts, 2 rows theChangedMessageFits(200-540)
no accessible name                             theChangedMessageFits(200-540)
the focus stays on the hidden message          theChangedMessageFits(200-540)
the scroll position stays                      theChangedMessageFits(200-540)
old memory rule                                largePhotosOpenReloadAndFollowEachOther(48 MP), open
old 1 GiB cap                                  largePhotosOpenReloadAndFollowEachOther(60 MP), reload
an open is announced at each retry             aRealShortageIsToldAndEndsByItself(open)
-- the reviewer's six --
a retry doesn't wait for a pending step        aRetryWaitsForAPendingStep
a minimised window counts as visible           retriesSlowDownAndOnlyRunForAVisibleWindow(minimised)
low memory isn't retried                       aRealShortageIsToldAndEndsByItself
the same reason is announced each time         retriesSlowDownAndOnlyRunForAVisibleWindow(hidden)
a crash in the second read isn't handled       aDecoderThatStopsInTheSecondReadIsTold
M5 the timer doesn't check the state           aFolderWithoutPhotosEndsTheRetries
-- the five not reached --
"success" as the default notice                refusalsNeverCarryTheCheckMark
no "success" passed                            refusalsNeverCarryTheCheckMark
a scroll bar that hides                        theChangedMessageFits(200-540)
no Down key                                    theChangedMessageFits(200-540)
the message isn't reset                        aFileHeldByAnotherProgramHealsByItself
```

## Test results, round 3

Local, Windows, offscreen, on `9e73124`. The commit after it only adds this section and raises the time limit of `failed_open_ui` from 900 to 1500 s, because the run took 608 s on a busy PC.

```
failed_open_ui 86 passed        decode_client 18 passed         command_handlers_ui 35 passed
literal_text_ui 79 passed       translation_coverage_ui 10 passed
stack_confirm_ui 30 passed, 1 skipped                           late_baseline 6 passed
0 failed in each
```

`fs_watch`, `input_ui`, `cache` and `folder_grid` were not run here, because budget tests need the gate lock. The hosted jobs on the PR's head run them.

Merges by `git merge-tree`: `main` (`4f27758`) is clean. PR 59 (`b51b6c1`) conflicts in `ui/Main.qml` and PR 58 (`ace02e7`) in `CMakeLists.txt`, as the review says. PR 67 (`b82a48d`) conflicts in `CMakeLists.txt`, `decode_client.cpp` and `viewer_controller.cpp`.

Unverified: a real GPU, a real screen reader, and a PC that is really short of memory; the tests set the figures.

# Follow-up: a shorter `failed_open_ui`

Asked for by the lead after round 3: a shorter test, the two documents, and a check of a 67 MP photo refused during a thumbnail. Tests and documents only; no shipped code changed after `220d62c`, apart from the merge of `main` (`55f646d`, batch 6). Its one conflict, in `CMakeLists.txt`, keeps both lines. Where this section and the text above differ, this section holds.

## Time

| | Before | Now |
| --- | --- | --- |
| Whole run | 533 s, and 608 s on a busy PC | 206 s |
| `ctest` limit | 1500 s | 700 s |

Most of the time went into starting a window, over 2 s for each of 86 cases. Now two windows serve almost all cases, one with the real decoder and one with the fixture decoder. Between cases the window goes back to its first state.

What remains:

- The retry pace is real: 2, 5 and 15 s in `retriesSlowDownAndOnlyRunForAVisibleWindow`, and the first retries in `aRealShortageIsToldAndEndsByItself`.
- About ten cases wait for the 3 s a changed file gets to settle.
- Five cases start their own window, because the start or the worker's short time limit is what they test.

Shipped code has no clock or delay hook for these waits, and none was added. No case moved to `decode_client`: each remaining one checks what the window shows.

## A case can't pass because of the one before

- After each case, every property of the window, viewer, theme, layout, grid, canvas, message and delete flow, plus the focus and the scroll position, is compared with the new window. A difference fails the next case and names the property. The few values left out, such as counters, are listed with a reason in the test.
- `theChangedMessageFits` keeps one message up for all its rows, with the same comparison between rows.
- While this was written, the comparison caught real leftovers: the zoom, the active window and the message's height.
- All cases also ran in reverse order; see the results.

## Cases that changed

| Before | Now |
| --- | --- |
| `retriesSlowDown...`, rows "hidden" and "minimised" | One run: hidden, minimised, then shown. It now measures the 15 s step too. |
| `notEnoughMemory` | `theLargestPhotoWaitsForAThumbnail`. Low memory itself is covered by `aRealShortageIsToldAndEndsByItself`. |
| `aRealShortage...` waits for two more refusals | Waits for one. |
| `stepOntoABadFile` waits 2.4 s for the bars to hide | The test shortens that timer. The real one still runs in the other cases. |

**The 67 MP photo.** `theLargestPhotoWaitsForAThumbnail` holds a thumbnail job, so the real limit of 256 MiB refuses an 8192 x 8192 photo. When the job ends, the photo opens by itself. `io_scheduler.cpp` is unchanged.

## Mutations rerun

Only where a test moved or changed. One change each, except that changes caught by separate tests shared a build.

```
a minimised window counts as visible     retriesSlowDown...: read while minimised
a hidden window counts as visible        retriesSlowDown...: read while hidden
the same reason is announced each time   retriesSlowDown...: told 2, expected 0
the pace stays at 5 s                    retriesSlowDown...: 5811 ms, then 5801 ms
a retry doesn't wait for a pending step  aRetryWaitsForAPendingStep: 3 reads, expected 2
low memory isn't retried                 aRealShortage...(open) and theLargestPhotoWaitsForAThumbnail
an open is announced at each retry       aRealShortage...(open): told 9 times, expected 1
the reset leaves the text size           the next case: left by an earlier case: viewer.textScale: 2, was 1
```

## Test results

Local, Windows, offscreen, on the merge with `main`, `37895fd`. Only this document changed after it.

```
failed_open_ui, in order             85 passed, 0 failed, 205.6 s
failed_open_ui, in reverse order     85 passed, 0 failed, 205.2 s
decode_client                        18 passed, 0 failed
translation_coverage_ui              10 passed, 0 failed
```

The other suites were not rerun on the merge. The hosted jobs run them; they were still queued when this was written.

# After review round 3

Review: `docs/verification/FAILED-OPEN-CLEAR-REVIEW-R3.md` on `claude/review-failed-open-r3`, of `58d84b7`. Tests and this document only; no product change and no new hook.

| Finding | Test |
| --- | --- |
| 1 prefetching keeps the smaller allowance | `prefetchingKeepsTheSmallerAllowance`: a controller without a window, 200 MiB free (refused) and 8 GiB free (prefetched) |
| 2 a refused open waits for a visible window | `eachRefusedPhotoStartsItsOwnRetries`: hidden, then minimised; no read, then it opens once the window is back |
| 3 each refused photo starts at 2 s | The same case reads the retry timer's delay when the second photo's refusal is told |
| 4 memory rows that ignored their figures alone | The figures are now set after the window, in all four cases |

The test finds the retry timer by watching timer events: it is the one that went off after 2 s and then waits 5 s. The hidden and minimised checks set that timer off by hand instead of waiting.

**Decision by the lead: retries use the larger allowance.** A retry reads the photo the user opened, so it may use what an opened photo may use. Only prefetching has the smaller allowance.

## Fail-before evidence

One change to the shipped code at a time:

```
prefetch asks as the opened photo     prefetchingKeepsTheSmallerAllowance(little free memory): 2 cached, expected 1
no reloadTold in the memory branch    eachRefusedPhotoStartsItsOwnRetries: read while hidden
no reset of reloadTries               eachRefusedPhotoStartsItsOwnRetries: 15000 ms, expected 2000
the opened photo's part removed       largePhotosOpenReloadAndFollowEachOther(48 MP), run alone: refused
```

The second change stops at the hidden check, so the minimised one was not seen failing here. For a photo that changed on disk it was, see the follow-up above.

## Test results

Local, Windows, offscreen, unmodified product code.

```
failed_open_ui                   88 passed, 0 failed, 219.7 s on performance cores
the seven memory rows, alone     each passed
```

A run without the performance-cores script on a busy PC took 297 s, also with 88 passed. The other suites were not rerun, because no product code changed.
