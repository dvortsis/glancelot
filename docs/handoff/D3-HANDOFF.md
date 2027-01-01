# D3 handoff: reuse on the graphics card, and recovery after it was lost

| | |
| --- | --- |
| Branch | `claude/d3-render-reuse`, stacked on `claude/view-05-07`. Draft PR 163 |
| Base | `d5a31a19f73f34222076fd6db85f47f957de255f`, the tip of `claude/view-05-07` (PR 141) |
| Code | `293e0668f149f70020f4b60d82884439fe047fb2` |
| Status | In progress. The code is complete. **Nothing has been compiled or tested yet:** the Linux runs are in the line, the Windows plan is ready |

- Stepping through photos reuses what is on the graphics card.
- A still photo draws no frame.
- After a lost graphics card the same photo comes back, at the same zoom and place, without a new decode.
- If the card stays away, a message says so and offers "Try again".

## Counts before and after

Read from the code. The tests count the right-hand column; no run has confirmed it yet.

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
- **`src/render/graphics_watch.hpp`.** One for each window with a canvas. Qt asks for one frame after a loss and then gives up silently. The watch asks five times in 8 seconds, then shows the message. A hidden window waits until it is shown.
- **The message** is painted by the processor in a small window of its own, since QML can't draw without a card. There is one for the whole app. "Try again" asks for every window that waits, and the message goes when the last of them is back.
- **Three losses within a minute** stop the drawing in that window, with a line of text. Choosing a photo goes on.

Two old faults went with it: the message of a photo that can't be shown appeared only for the first of several, and it could stay after the scene graph was made anew.

## For D4

`ImageRenderer::takeColour()` is the only place that takes the output table, and slot 2 in `bind()` is where the shader reads it. Another table of the same size costs one small upload: no pipeline, no new photo upload. A table of another size also makes one texture.

## For C3

Each pane has its own canvas, so each keeps its own pipeline and, inside its own share of the limit, one spare texture. A pane never takes room from another one through it. The lines that C3 changes in `image_canvas.{hpp,cpp}` were left alone. A pane that hides gives the spare back with the rest.

## Tests

`tests/render_reuse_tests.cpp` draws off screen and in real windows, and reads the pixels back. It counts events and times nothing. A loss is played: the scene graph ends, the QRhi with its device is destroyed (a callback proves it), and a new one is made.

| Case | Covered by |
| --- | --- |
| Two losses in a row, and one before the first frame after another | `aLostCardBringsTheSamePhotoBack`, six kinds of view |
| A loss while the photo changes, or with no photo | `aLossWhileThePhotoChanges` |
| Two canvases that share a limit | `twoPhotosSideBySideComeBack` |
| The presentation window, and the shipped window while hidden | `thePresentationWindow`, `theShippedWindow` (also: no new decode) |
| The card stays away, comes back late, or the window is hidden or closed | The six tests from `aCardThatStaysAwayIsSaidOnce` to `aPhotoThatStopsTheCardIsLeftAlone` |
| A still photo draws no frame for 2 seconds | `theShippedWindow` |

**Fail-before evidence.** The tests need the new counters, so they don't compile on the base. Instead, one build puts 19 faults back, one at a time, in 24 runs that must fail. The first fault is the base's own pipeline behaviour. A control run of the same build must pass. Not covered by a fault: that a loss starts no new decode.

Results: to come, from the Linux runs `d3-293e0668` and `d3-293e0668-faults`. They draw with a software renderer.

## Only a real graphics card can show

1. Restart the graphics driver (Windows: Ctrl+Win+Shift+B) with a photo zoomed in, and with the presentation and compare views open. The same view comes back in every window.
2. Install or disable the driver while the app is open. Either the photo comes back, or the message appears once after about 8 seconds; "Try again" works once the driver is back.
3. Sleep and wake, and connect or remove a dock or external graphics card.
4. Hold Next through large photos of mixed shape: no flash of an earlier photo, and not slower than before.
5. Upload time and frame pacing at 60 and 144 Hz (F5B).

## Decisions taken

- **One spare texture, not a pool.** It covers the common change between upright and wide. A pool would hold memory that the next photo may need.
- **A message window of its own,** not a window title or the text in the canvas. Neither can be seen without a card, and keys pressed blindly could reach file commands. It takes the input until it is closed.
- **Five tries, then only by hand.** No endless loop, and no polling of a broken driver.
- **No change in `ui/Main.qml`, `app/main.cpp` or the controller.**
- **A window opened while the card is away** gets a message instead of ending the app, as soon as some window has worked before. At the very first start Qt still ends the app and names the reason.

## Decided by the lead

**One case differs from "the earlier total".** When the whole photo waits behind a smaller decode and would fit on the card, the smaller pixels are gone. After a loss the whole photo is reserved and drawn instead, inside the limit. Keeping the smaller pixels for every photo would hold about 45 MB more for a decode of 4096 x 2730. The lead's decision (January 1, 2027, also in the row's `state_note`): this is fine. In every case the picture, zoom and place are the same, there is no decode, the total is inside the limit, and the ledger counts exactly what is on the card. `afterALossTheWholePhotoStandsIn` checks this case; the other tests compare with the earlier total.

## Open question for the lead

**Upload time.** The row takes its thresholds from PERF-QUAL's first run. That run doesn't exist yet, so the row has none.

## Files

In the grant: `src/render/image_canvas.{cpp,hpp}`, `src/render/graphics_watch.hpp` (new), the test, `cmake/RenderReuseTests.cmake`, one line in `CMakeLists.txt`, the own queue row (with the `state_note` that the lead asked for), this document. Outside it: `translations/glancelot_en_XA.ts`, one block for the six new texts.

UI skills read: application-interface-design, layout-spacing, and parts of component-geometry and typography-ui.
