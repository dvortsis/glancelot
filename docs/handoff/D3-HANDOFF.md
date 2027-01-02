# D3 handoff: reuse on the graphics card, and recovery after it was lost

| | |
| --- | --- |
| Branch | `claude/d3-render-reuse`, stacked on `claude/view-05-07`. Draft PR 163 |
| Base | `d5a31a19f73f34222076fd6db85f47f957de255f`, the tip of `claude/view-05-07` (PR 141) |
| Code | `6b25c50153bbf42252c72ad312fdc140ab615e99` (the reviews read `62090665`, `423f28a4`, `7e71b7bf` and `7efa0e1c`) |
| Status | In review. All four reviews asked for changes ([first](https://github.com/dvortsis/glancelot/blob/claude/review-d3-r1/docs/verification/D3-REVIEW.md), [second](https://github.com/dvortsis/glancelot/blob/claude/review-d3-r2/docs/verification/D3-REVIEW-R2.md), [third](https://github.com/dvortsis/glancelot/blob/claude/review-d3-r3/docs/verification/D3-REVIEW-R3.md), [fourth](https://github.com/dvortsis/glancelot/blob/claude/review-d3-r4/docs/verification/D3-REVIEW-R4.md)); they are in, and the fourth reviewer confirms the last ones. On Linux everything passed at least once, apart from two tests of `render_reuse_app`; see "The runs so far". **The fixes of those two have not run yet.** The Windows plan is ready |

- Stepping through photos reuses what is on the graphics card.
- A still photo draws no frame.
- After a lost graphics card the same photo comes back, at the same zoom and place, without a new decode.
- If the card stays away, or fails four times within a minute, a message says so and offers "Try again". A card that keeps failing gets a pause first.
- A photo that stops the card each time is left out. A notice in its place names it and says so, with a "Try again" of its own.
- If only one window gets no device, the message names it and the others go on working.

## Counts before and after

The left-hand column is read from the code. The tests count the right-hand one. These counts held in the first Linux run.

| What happens | Before | Now |
| --- | --- | --- |
| A change of zoom, place, colour or photo | 1 new pipeline each time | 0 |
| Step to a photo of the same size | 0 textures | 0 textures, 1 upload |
| Steps that change between upright and wide | 1 texture each | 0 after the first of each |
| Step to a third size | 1 texture | 1 texture |
| Another colour table of the monitor | 0 textures, 1 pipeline | 0 and 0 |
| Still photo | 0 frames from the canvas | The same |

Why every change made a pipeline: Qt 6.8 calls the renderer's `initialize()` with every change, not only for a new target, and the canvas dropped its pipeline there.

Reading found nothing that wakes a still window for ever. The bars hide once after 2.4 seconds.

## How it works

- **Pipeline.** It stays until the target has another format or sample count. A replaced texture only refills the binding object, whose layout never changes.
- **Spare texture.** One texture of the size before is kept, 64 MiB at most, and only inside the canvas's own limit together with the photo. It goes first when a photo or its smaller levels need the room, when the limit drops and when there is no photo. Whoever takes it uploads in the same frame, so its old contents are never shown.
- **Upload memory.** One upload for each photo. The canvas holds no copy beyond the photo on screen.
- **After a loss.** Qt destroys the scene graph and its renderers, so every reservation is given back. The next renderer uploads from the photo that the canvas still holds.
- **Photo too large for the card.** A smaller decode is on screen then. Its pixels are now held, and counted in `CpuPixels`, because nothing else could be drawn after a loss.
- **One incident** (`src/render/graphics_watch.hpp`) lasts from a loss until the card is believed. That takes 3 seconds without a loss and then one more frame in every window that can be seen. A loss within a minute after an incident still belongs to it.
- **Five tries to get a device:** at once, then after 0.25, 0.5, 1 and 2 seconds. Then the message comes, after about 8 seconds if the card never answers. A hidden window waits until it is shown.
- **The limit above everything else:** each window's failure counts, at most three of one round. A round is what the windows report after one loss of the card. After three within a minute, counted for the whole process, the app goes on by itself. So one window gets three tries, and with two windows the pause comes after the second round. At the fourth the message comes, and no window draws, not even when it is shown or gets another size. Nothing happens until the person presses "Try again". Then a card that keeps failing gets a pause first: the button counts the seconds until the oldest of the four is a minute old. The try then starts by itself, with every photo held back.
- **The limit holds across a restart.** After each failure the times of the last four are written to `graphics-losses.txt` in the app's settings folder: times only, no names or paths. The next program reads it once at its start. If the pause isn't over, it starts with the message and draws nothing. Times in the future, times older than a minute, and a damaged file count as no loss. If the file can't be written, nothing else changes, and the next failure writes all four again. Quitting waits for the file two seconds at most. Each time is kept in two clocks, so a restart of the computer isn't mistaken for a moment ago.
- **A frame before the news.** Qt can draw the next frame before the GUI thread has heard of the loss. That frame shows no photo, and what was drawn before the loss stays a suspect.
- **Several windows** lose the same card. One that notices it late adds its failure to the limit, but isn't taken for a second loss, so no photo is blamed for it. It takes part from the next try on. A window counts as a loss of its own if it has shown a frame since the last loss, also after it was hidden or after the pause, or if the frame that it was asked for hasn't come for a second. A window that is destroyed before its news arrives counts as well.
- **A window that gets no device** is given up after its tries. The other windows go on, and the incident ends without it.
- **Keys, mouse and wheel** do nothing in a window that can show nothing new. After Escape the next key or click there brings the message again.
- **Closing always works.** The message isn't modal, so every window can be closed, and "Close Glancelot" is its second button all the time. If files are being moved or copied, nobody could see the usual question. So the message says "Files are still being moved. Closing stops that safely.", with words of its own for a copy and for the Recycle Bin, and closing asks nothing more (`ui/UnseenClosing.qml`).
  - After that it says "Finishing the current step first. Close again to stop waiting.", until the app closes by itself.
  - This also holds in the first seconds after a loss, while the app still tries by itself: closing then opens the message.
  - Closing again warns: about an unfinished copy, or to check whether the last item reached the Recycle Bin. The next time closes. If the drive stays silent, the warning also comes by itself, even if the message was closed with Escape.
  - If something went wrong while stopping, the window stays, and the message says that there is a list.
- **The message** (`src/render/graphics_message.hpp`) is painted by the processor in a small window of its own, since QML can't draw without a card. It has the colours and the text size of the app, up to 200 percent, and opens whole on the screen. When its window is minimised or hidden, it goes to another one that waits. A screen reader finds its text and its buttons. When "Try again" has failed twice in a row, the message advises to open Glancelot again, and if that doesn't help, to restart the computer.
- **The two buttons.** "Try again" comes first and has the keyboard. During the pause it says "Try again in 30 s", is unavailable, also for a screen reader, and keeps the focus: Enter, Space and clicks do nothing. Tab goes to "Close Glancelot". The arrow keys don't, because people step through photos with them. Neither button moves when the seconds come. They change without an announcement; only the start of the pause is announced, and what becomes of the files. If both don't fit side by side, they stand one below the other.

**Which photo is left out** is found by trying, not by counting. The program keeps one ordered list of photos that are held back:

1. After the first loss everything comes back as it was.
2. After a further loss of the incident, the photos that the visible canvases drew last are held back, the active window's first. The window comes back without any photo.
3. If the card goes again without them, they are innocent, and the list is cleared.
4. If it holds, the photos come back one at a time, each after another 3 seconds. A photo that nobody looks at any more is skipped.
5. If the card goes while the last returned photo is the only new one, that photo is left out in every window. This still counts for a minute after the incident. So an animation that stops the card five seconds after each return is left out at the third loss.

A left-out photo stays left out for as long as the app runs, until "Try again" or until the file changes. Another photo is shown at once. Frames of an animation count as their photo.

**While a photo is held back,** commands on its file (marks, copy, cut, rename, delete) don't act: "Wait until the photo is shown again." The same commands work for files that were picked in the grid or in the folder tree. If another photo is tried first, which takes longer than 3 seconds, one quiet line says that this one comes back in a moment. A left-out photo is named on screen, so the commands work there.

**Windows without a device.** Every Qt Quick window is watched before its first frame, whether or not it has a canvas, so Qt never ends the program for lack of a listener.

| Window | What the person can do |
| --- | --- |
| Reference window | It is made anew for each try, because Qt never draws in a window again whose first try failed. It joins the five tries |
| Panels, presentation | "Close the window". After Escape a key or click says it again. They are new windows each time they open, so opening them again works |
| The very first window | "Close Glancelot", with the advice to restart the computer or install a newer driver |

**A left-out photo** in the main and the reference window: the notice stands in its place and is the next stop of the Tab key. The presentation shows no text. If the main window doesn't show the same photo, it says what happened on the other screen. That is decided a moment later, because the output gets each photo before the main window does.

Two old faults went with it: the message of a photo that can't be shown appeared only for the first of several, and it could stay after the scene graph was made anew.

## For D4

`ImageRenderer::takeColour()` is the only place that takes the output table, and slot 2 in `bind()` is where the shader reads it. Another table of the same size costs one small upload: no pipeline, no new photo upload. A table of another size also makes one texture.

Two things D4 changes: the table's format is fixed to RGBA8, and the canvas has no reservation for it in the ledger. Only the presentation has one.

The canvas keeps the photo's name (`m_graphicsName`), not its colours, so a new table never makes a photo a suspect.

## For C3

Each pane has its own canvas, so each keeps its own pipeline and, inside its own share of the limit, one spare texture. A pane never takes room from another one through it. The lines that C3 changes in `image_canvas.{hpp,cpp}` were left alone. A pane that hides gives the spare back with the rest. Each pane needs a `LeftOutPhoto { view: <its canvas>; photoName: <its file name> }` beside its canvas; without one, a left-out photo is an empty pane. `commandBlockedReason()` in `ui/Main.qml` asks the `waiting` of the main canvas's notice, so C3 has to ask the active pane's.

## Tests

`tests/render_reuse_tests.cpp` has two runs: `render_reuse` for the canvas and small windows, and `render_reuse_app` for the app's own windows. It draws off screen and in real windows, and reads the pixels back. It counts events and times nothing. A loss is played: the scene graph ends, the QRhi with its device is destroyed (a callback proves it), and a new one is made.

| Case | Covered by |
| --- | --- |
| Two losses in a row, and one before the first frame after another | `aLostCardBringsTheSamePhotoBack`, six kinds of view |
| A loss while the photo changes, or with no photo | `aLossWhileThePhotoChanges` |
| Two canvases that share a limit | `twoPhotosSideBySideComeBack` |
| The presentation window, and the shipped window while hidden | `thePresentationWindow`, `theShippedWindow` (also: no new decode) |
| The card stays away, comes back late, or the window is hidden or closed | `aCardThatStaysAwayIsSaidOnce`, `theMessageGoesWhenTheCardIsBack`, `twoWindowsShareOneMessage`, `aHiddenWindowWaits`, `aClosedWindowIsNoLoss` |
| The limit, the pause, and nothing drawn meanwhile (the tests' own clock) | `threeLossesAMinute`: one window fails, and two fail together each time. `fourWindowsFailTogether`: at most three count of one round |
| Which photo is left out, and the way back | `aPhotoThatStopsTheCardIsLeftAlone`, `anAnimationThatStopsTheCardLater`, `anInnocentPhotoComesBack`, `onlyOneOfTwoPhotosIsLeftOut` (also: the order), `theWayBackFromALeftOutPhoto` (also: file commands, the quiet line, the note about the other screen) |
| One window is given up, or reports late while hidden | `oneWindowIsGivenUp`, `aHiddenWindowReportsLate` |
| A photo is pinned while no device can be made | `aReferenceWindowWithoutADevice` (shipped window); other windows: `aWindowWithoutADevice` |
| The buttons of the first-start message and "Close Glancelot" during the pause, with the exit code | `glancelotClosesFromTheMessage` |
| Enter, Space and a double click during the pause don't close | `nothingClosesDuringThePause` |
| Closing while a held file move, or a held move to a trash that refuses, is running and nothing can be drawn (shipped window, text at 200 percent) | `closingWhileFilesAreMoved`: during the pause and while the app still tries, the sentences, the warning after Escape, with the next close and by itself, the problem at the end, the original whole, nothing left in the new folder |
| The spinner of the metadata panel turns on the render thread before the first loss and not after it. It draws nothing during the stop, in a window that still has its device, and goes on afterwards | `aSpinnerStandsStill` |
| A frame between the loss and its news | `aFrameBeforeTheNewsHasNoPhoto`, for a first and a second loss |
| The pause and the count after a restart of the app; what the file may say | `theNextProgramKeepsThePause`, `oddTimesAreNoLosses`, `theFileIsWrittenLater` |
| A window fails on its own: in view, hidden during the loss, right after the pause, with a stuck frame. One is destroyed | `aSecondWindowFailsOnItsOwn`, `aDestroyedWindowHasFailedToo` |
| The message opens whole, and leaves a hidden window | `theMessageStaysInView` |
| A photo too large for the card arrives during the loss | `aTooLargePhotoArrivesDuringALoss` |
| Screen reader, keys during the loss, flicker | `aScreenReaderFindsTheMessage`, `nothingHappensUnseen`, `aMessageBelongsToItsPhoto` |
| The spare texture goes before a photo is refused | `theKeptTextureGoesForTheNextPhoto` |
| A still photo draws no frame for 2 seconds | `theShippedWindow` |

The losses in real windows are only announced: the card goes on. So the tests don't show `isDeviceLost()` returning true, a failing Present, a device that really can't be made, or Qt's own clean-up.

**Fail-before evidence.** The tests need the new counters, so they don't compile on the base. Instead, one build puts 69 faults back, one at a time, in 76 runs that must fail. Among them are the base's own pipeline behaviour, the findings of the reviews, the old pause button, the old spinner and a new decode after a loss. Two control runs of the same build must pass. No run has confirmed this yet. Three of the faults have been seen red: run `d3-e9d546ad` failed on them (colour table, photos one at a time, destroyed window).

By reading, two tests are red on the head of the second review (`423f28a4`):

- `aReferenceWindowWithoutADevice` waits a second time for the reference window, which never came back there.
- `oneWindowIsGivenUp` waits for the end of an incident that stayed open there.

### The runs so far

All on Linux, with OpenGL and the software renderer llvmpipe. Nothing has run on Windows or on a real card.

| Run | Result |
| --- | --- |
| `d3-e9d546ad` | 13 of 15 programs passed. Red: `render_reuse` and `view_quality_ui` |
| `d3-7db4f67a-two` | `render_reuse` passed (18.5 s), `view_quality` (13.0 s), `view_quality_ui` (6.4 s). `render_reuse_app` was red (14.1 s): 9 passed, 2 failed |
| `d3-6b25c501-app` | `render_reuse` passed (18.1 s) and `render_reuse_app` (19.7 s). Only the test file has changed since the run before, so both test fixes below have run |
| `d3-6b25c501-faults` | To come: the faults and both controls |

**First run, `d3-e9d546ad`:**

| Red | At fault | Cause | Now |
| --- | --- | --- | --- |
| `anotherColourTableIsOnlyUploaded` | **App**, since VIEW-05-07 | The colour table was also bound in the place of the smaller levels, with their sampler. OpenGL keeps one sampler for each texture, so the table read as black, and so did the whole photo. It happens with OpenGL and a monitor's colours, unless the photo is shown from its smaller levels | The stand-in uses the table's own sampler |
| `threeLossesAMinute` (one window) | **App** | After a loss the photos come back one at a time. With two windows, the news of both frames could arrive together, and each counted as a whole step. So two photos came back at once, and the wrong one could be blamed | The frames that were asked for count once |
| `aDestroyedWindowHasFailedToo` | **App**, small | The window was destroyed before anybody had heard of its first device. Its failure went into the limit, but not as a loss of its own | It counts as one. The test now plays this order every time |
| `threeLossesAMinute` (two windows), `aSecondWindowFailsOnItsOwn`, `onlyOneOfTwoPhotosIsLeftOut` | Test | One cause. The played return asked the canvas for a frame. The canvas was waiting for one already, which had been kept back, so nothing was drawn. In the app every return comes with a frame that the window is asked for | The played return asks the window too |
| `theShippedWindow` | Test | `imageFinal` is still true for the photo before, so the test counted decoders before the decode began | It waits for `imageReady` too |
| `settingsShowsTheSameChoice` (`view_quality_ui`, a test of VIEW-05-07) | Test | The dialog gives its section list the focus a moment after it opened. That came between the press and the release of Space, so the switch let go | It waits for that focus first |
| `render_reuse` at its limit of 200 s | Test | Four of the failures waited 20 seconds each, and two tests were still to come | Two runs of the program |

**Second run, `d3-7db4f67a-two`:** both causes were read from the code and the log, and run `d3-6b25c501-app` confirmed them.

| Red | At fault | Cause | Now |
| --- | --- | --- | --- |
| `theShippedWindow` (1 new pipeline at the first step) | Test | It counted from the moment the first photo's bytes were admitted. The first pipeline is made later in the same frame, so it was counted as the step's | It waits for the first upload, which comes after the pipeline |
| `theWayBackFromALeftOutPhoto` (Tab didn't reach "Try again") | Test | Qt calls a window active when the window that it belongs to is. So the test pressed Tab in the reference window before that had the keyboard | It waits until the window itself has the keyboard |

The screen was there and windows were shown; the many tests with real windows that passed show it.

Lessons, for the lead's list:

- Never bind one texture with two different samplers. With OpenGL the last one wins. Compare a colour with the one that is expected, not only with itself after a loss.
- When several threads or windows report the end of one request, close the request with the first complete answer.
- `QQuickItem::update()` asks for nothing when the item waits for a frame already. To play a return, ask the window.
- A state that means "nothing is open any more" is also true before the work begins. Wait for the result too.
- `QTest::keyClick` runs the event loop between press and release. Wait until a dialog has given its focus before you move it.
- Count only from a moment when the step before is complete. A reservation is the beginning of a frame, not its end.
- Before a test sends keys to a window, wait for `QGuiApplication::focusWindow()`. `QWindow::isActive()` is also true for a window whose owner is active.

## Only a real graphics card can show

1. Restart the graphics driver (Windows: Ctrl+Win+Shift+B) with a photo zoomed in, and with the presentation and compare views open. First don't touch mouse or keyboard: does the still window notice the restart by itself? Then move the photo. The same view comes back in every window.
2. Install or disable the driver while the app is open. The photo comes back, and after a driver that comes and goes it isn't left out. On Windows Qt falls back to its software device (WARP) when no device can be made. So you will usually see slow drawing instead of the message, until the app is restarted or the card is lost again.
3. Sleep and wake, and connect or remove a dock or external graphics card.
4. Hold Next through large photos of mixed shape: no flash of an earlier photo, and not slower than before.
5. Upload time and frame pacing at 60 and 144 Hz (F5B).
6. The message with a real screen reader and at 200 percent scale.

## Limits

- **OpenGL on Linux** may not report that the card was reset, because Qt Quick doesn't ask for it. Then nothing here starts.
- **A window that draws nothing** notices a loss only with its next frame.
- **The wrong photo can be left out** when a photo stops the card later than 3 seconds after its return. If another photo came back in between, that innocent one is left out, and the cause is found only later, perhaps after the message. The same happens when the card fails for another reason within a minute after a photo came back. "Try again" in its place brings a photo back.
- **Two copies of Glancelot that run at the same time** count separately, and share the file: the last one that lost the card writes it.
- **A message from Qt's fallback** can't be given: WARP counts as a working card.

## Decisions taken

- **One spare texture, not a pool.** It covers the common change between upright and wide. A pool would hold memory that the next photo may need.
- **A message window of its own,** not a window title or the text in the canvas. Neither can be seen without a card.
- **The message isn't modal.** A modal one would keep a working window from working, and a window without a picture from being closed. Keys and clicks are kept away from such a window anyway.
- **The quiet line comes with the second photo, not with a 3-second timer.** A single photo returns just after 3 seconds, so a timer would only make a text appear and go.
- **A photo that stops the card in the minute after its trial is left out,** if it is the only new one. Otherwise a photo that fails every 20 to 60 seconds would never reach the limit and would go on for ever.
- **The pause comes after the press.** The person's wish is kept, so one press is enough. One case can need a second press: a window that was hidden while another one failed is shown during the pause, and its own old device fails as soon as it draws again. That counts as one more loss within the minute, so the message is back for the seconds that are left. This is on the careful side, and it ends with that press.
- **The same message stays during the pause** (the two buttons are the lead's decision). The seconds are on the button, so the text stays still.
- **No "Close Glancelot" in the message about one window.** The others go on working there, and the window itself can be closed.
- **The message also knows a copy and a drive that doesn't answer,** not only a move. "Moved" would be wrong for a copy.
- **The warning comes with the next close, at once.** The five seconds of `TransferFlow` are a QML `Timer`, which can stand still while nothing is drawn. "Close again to stop waiting" therefore takes two more presses: the first one says what may happen. If the timer does run, its warning opens the message too. The second half of a double click doesn't count.
- **The spinner** is a `RotationAnimator` until the program's first loss, so it is smooth while the app is busy. For the rest of the session it is a `RotationAnimation`, because Qt ends an animator only with the next frame, and that frame is the one that must not come. So each of the first three losses asks the other windows for a frame. The metadata panel had an indeterminate bar, which also animates on the render thread, and now has the spinner.
- **Nothing else in `ui/` animates on the render thread.** Searched for: animators, `BusyIndicator`, indeterminate bars, sprites, particles and endless animations. The two progress bars left (`DeleteFlow`, `ExportDialog`) show a real value.
- **Two runs instead of a higher limit.** The app's own windows take the longest, and they share nothing with the small ones.
- **Two animation objects for each icon stay.** A `Loader` for the spinner would add two objects as well (itself and its component) to each icon that never turns, and a `Loader` is an item, which is heavier than an animation.
- **QML reads the switch as `ImageCanvas.careful`,** an attached property, so that no program has to register one more thing.
- **The file of the losses is written by a thread of its own,** whole or not at all. Alternative: the settings file. But that one is written by others too, and a loss must not touch it.
- **A left-out photo stays left out when the person comes back to it.** Trying it again costs a loss of the card, so it is asked for. One loss is then enough to leave it out again.
- **The message opens again with the next key or click after Escape,** instead of a silent try.
- **Five tries, then only by hand.** No endless loop, and no polling of a broken driver.
- **`ui/Main.qml`: sixteen lines.** The notice in two windows, the note for the other screen, one line for the Tab key, three for the file commands, two for closing, and the reference window inside an `Instantiator` that makes it anew. `app/main.cpp` and the controller are unchanged.
- **At the very first start** the app now says what is wrong and closes from the button, instead of Qt ending it.

## Decided by the lead

**One case differs from "the earlier total".** When the whole photo waits behind a smaller decode and would fit on the card, the smaller pixels are gone. After a loss the whole photo is reserved and drawn instead, inside the limit. Keeping the smaller pixels for every photo would hold about 45 MB more for a decode of 4096 x 2730. The lead's decision (January 1, 2027, also in the row's `state_note`): this is fine. In every case the picture, zoom and place are the same, there is no decode, the total is inside the limit, and the ledger counts exactly what is on the card. `afterALossTheWholePhotoStandsIn` checks this case; the other tests compare with the earlier total.

**What counts for the pause** (January 1, 2027): each window's failure counts, at most three of one round.

## Open question for the lead

**Upload time.** The row takes its thresholds from PERF-QUAL's first run. That run doesn't exist yet, so the row has none.

## Before D3 joins batch 21 or 22

From the fourth review. Git reports only some of these as conflicts. None of them exists on D3's own base.

1. **`TransferFlow`'s waiting phase** (both batches). `closePhase` can be "waiting": nothing runs, but something is still to be read. `UnseenClosing.ask()` must not call `stopAndClose()` then, and `lookBack()` must not close again. Otherwise a window that nobody can see repeats this without end, and can't be closed.
2. **The words for a rename and a new folder** (both batches). `working` is true for them too, and `inTrash` in `UnseenClosing` takes them for the Recycle Bin. They need a sentence of their own.
3. **`SavingMarks.mayClose()`** (batch 22) needs a way for a window that can't be seen, like `transferFlow` has in `onClosing`: say it in the message of the graphics card, and don't wait for a QML `Timer`, which can stand still. Keeping both sides of the conflict isn't enough.
4. **Stars, flags and labels** (batch 22) act on the photo on the canvas. They belong in D3's list in `commandBlockedReason()`, or they mark a photo that is held back and that nobody sees.
5. **The Tab order** (PR 134): first `leftOutPhoto.focusButton()`, then `recoveryState.focusFirst()`, then `focusAfterPhoto()`.
6. **The focus lists** (PR 134) with `changedNotice` and `recoveryState` need `leftOutPhoto` too.
7. **The metadata panel:** take D3's spinner. The batches and PR 134 still have the old bar.

## Conflicts to expect

`claude/e5-req` (PR 147) changes the include lines of `src/render/image_canvas.cpp` too. Keep both. Every open branch that is newer than the base meets this one in `CMakeLists.txt` (one include line each), and those with new texts in `translations/glancelot_en_XA.ts` (keep both blocks). `claude/c3-view`'s canvas files and `ui/Main.qml` merge cleanly. `claude/e4-recovery` (PR 134) also meets it in `ui/Main.qml`.

## Files

In the grant: `src/render/image_canvas.{cpp,hpp}`, `src/render/graphics_watch.hpp`, `graphics_message.hpp` and `graphics_losses.hpp` (new), one line in `src/render/presentation_window.cpp`, the test, `cmake/RenderReuseTests.cmake`, one line in `CMakeLists.txt`, the own queue row (with the `state_note` that the lead asked for), this document.

Outside it, for the lead's review points: `ui/LeftOutPhoto.qml` and `ui/UnseenClosing.qml` (new), sixteen lines in `ui/Main.qml`, the spinner in `ui/UiIcon.qml` and `ui/MetadataHud.qml` (both granted by the lead for this), and `translations/glancelot_en_XA.ts` for the new texts. Also two lines in `tests/view_quality_tests.cpp` (VIEW-05-07), which the lead asked to have fixed here.

UI skills read: application-interface-design, layout-spacing, and parts of component-geometry and typography-ui.
