# D3 review: reuse on the graphics card, recovery after a lost card (PR 163)

**Verdict: CHANGES REQUIRED.** Two points block, both in `src/render/graphics_watch.hpp`. The reuse of textures and pipelines is sound.

- **Reviewer:** a fresh-context Opus subagent that implemented none of this packet.
- **Reviewed:** `git diff d5a31a19f73f34222076fd6db85f47f957de255f 620906652a019ec120d8df1be690f793cd2cc3b2` (code `293e0668f149f70020f4b60d82884439fe047fb2`). PR 141 below it was not reviewed again.
- **How:** by reading, next to the Qt 6.8.3 sources (threaded and basic render loop, `QQuickRhiItem`, `QSGRhiSupport`, the D3D11, OpenGL and Vulkan parts of QRhi). Nothing was compiled or run.
- **Not reviewed, decided by the lead:** the whole photo may stand in after a loss; upload times wait for PERF-QUAL.

Line numbers are those of the reviewed head.

## Blocking

### B1. The reference window can still end the whole program

`graphics_watch.hpp:122`, `:142-151`, `:161-162`.

Qt ends the program when a window gets no device and nobody listens to `sceneGraphError`. `listen()` runs in the constructor only if some window has worked before, and otherwise only in the same window's own `recover()`. The reference window and its canvas are made together with `Main.qml`, before any device exists. So its watch skips `listen()`, and the main window's later `recover()` connects only itself.

**Scenario:** the app runs, the card goes away, the user pins a photo. The reference window opens for the first time, gets no device, has no listener, and `QSGRenderLoop::handleContextCreationFailure` calls `qFatal`. The handoff promises a message here. On Windows Qt's software device must fail too; on Linux there is no such second try.

**The advice in the message is also wrong for this window.** "Close it, and open it again when the graphics card works" can't help: closing only hides the window, and Qt never tries again for a render thread whose first try failed (`rhiDoomed` and `guiNotifiedAboutRhiFailure` are never reset). It reopens blank, without a second message. The presentation window is made anew each time, so the advice works there.

**To do:** let every existing watch listen as soon as the first window has worked, and give this window a way that works (make it anew, or say that Glancelot has to be restarted). Add a test: nothing covers `listen()` or `m_failure` today. In the shipped window, emitting `sceneGraphError` on `referenceWindow` must show the message; it fails on this head.

### B2. A card that comes back and is lost at once: no limit, no message, and the photo gets the blame

`graphics_watch.hpp:152-165`, `:175`.

`recover()` believes the first sign, a new scene graph. Qt sends it when the device is made, before anything was drawn. If the first frame then loses the device again, this happens in the threaded loop:

1. `lose()` starts the wait, and Qt itself asks for the next frame at once (`FullUpdateRequest`).
2. A device is made, and `recover()` stops the wait.
3. The frame fails, and it starts again with `m_tries` at 0.

The five tries are never counted, so the message never comes, and nothing slows the loop down. This is the polling of a broken driver that the handoff rules out. Pausing the canvas ends it only if the photo was the cause.

**The same gap blames an innocent photo.** One incident counts as several stops. While a driver is being replaced, a device can be made and lost three times within a second or so. Then `m_paused` is set, and the photo stays hidden after the card is back, with "stopped several times while this photo was shown". That is the packet's main case. How often a real driver does this is unverified; the code path is certain.

**To do:** count losses as one incident until drawing has held for a while, keep the tries and the growing waits across such losses, and show the message after the same 8 seconds. Qt's own immediate request can be held back with the public `QEvent::UpdateRequest` in the event filter that is already there. Count a stop against the photo only for separate incidents. Test: `loseWithoutReturn()` and `comeBack()` in quick turns must reach the message and must not pause. `aPhotoThatStopsTheCardIsLeftAlone` plays exactly such a burst now, so it has to change with it.

## Not blocking

1. **Which photo is blamed.** Losses are counted for each window, not for each photo, and `goOn()` keeps them. Three photos with one loss each pause the third. After that, one more loss within the minute pauses the next one. A pause never ends by itself, also not with "Try again".
2. **How the person gets the photo back.**
   - *Main window:* choose another photo and come back, or open the file again. "Next" in a folder with one photo doesn't help.
   - *Reference window:* close it and pin again. The text says "Choose a photo to go on", but a choice in the main window doesn't reach it.
   - *Presentation window:* it shows no `rendererError` at all, so a paused output is black without a word. A pinned output stays black until another photo is sent to it.
3. **Screen reader.** `GraphicsMessage` has no accessible interface, so only the title is announced: not the text, not the button, not that Return tries again (UX-11). Add an interface with a role, the text and the action, or record the gap.
4. **Theme.** The message follows the palette of the system. A dark Glancelot on a light system gets a light message.
5. **Windows falls back first.** When no D3D11 device can be made, Qt takes its software device (WARP). Step 2 of the handoff's list for real hardware will usually show the photo drawn slowly, not the message, and the app stays there until it is restarted or the device is lost again. Say so in the list.
6. **After Escape** nothing says how to try again. Any change in the window or showing it again does try. During the first 8 seconds keys still reach the window that can't be seen.
7. **Full photo that arrives during the loss.** With the Fit on screen, the device is lost, and a whole photo that is too large arrives before the new renderer's first sync. `keepDrawable()` was never called, so "Image exceeds" replaces the Fit.
8. **Animation while paused or too large.** Every frame clears the message and the renderer sets it again, so the text flickers and may be announced repeatedly.
9. **"One message for the whole app"** is one for each process. Window slots are processes of their own. Correct the wording.
10. **Conflict:** `claude/e5-req` (PR 147) changes the include lines of `image_canvas.cpp` as well. `claude/c3-view` and `claude/background-preset-keep` merge cleanly in `src/render`.

## The lead's questions

| Question | Result |
| --- | --- |
| Threads and lifetime | Sound. Both scene graph signals only post to the GUI thread. `window->rhi()` is valid when `sceneGraphInvalidated` is sent, in both loops. `m_paused` and `m_drawable` are touched on the render side only while the GUI thread waits. The watch is a child of its window and outlives its render thread. A hidden, moved or second window is handled |
| An earlier photo for a frame | Not possible as far as I can read. A new or exchanged texture is uploaded in the frame that first draws it; if that can't happen, only the background is drawn. `reduced` is filled in the same frame that first reads it. Stride is QRhi's work, the format is always RGBA8, and there are no tiles |
| Bindings and pipeline | Filling the same binding object again is allowed and raises its generation in all three backends. The layout never changes. Format and samples of the target are compared before each use |
| Spare texture | At most 64 MiB, inside the canvas's own limit with photo and levels, one reservation, dropped first, gone on loss and close. A pane can't block another one through it as long as the shares add up to the common limit |
| Loss on D3D11 | Noticed only in Present and ResizeBuffers. A window that draws nothing notices it with its next frame. Until then a failed `create()` still sends its message; the next renderer takes it back |
| Loss on Vulkan, OpenGL | Vulkan reports it. OpenGL reports it only when the context can't be made current and is no longer valid. Neither Qt Quick nor Glancelot asks for `QSurfaceFormat::ResetNotification`, so on Linux many real resets will probably not be reported. Not covered |
| Old objects | No double release. The renderer goes before the device |
| Five tries, 8 seconds | Right while no device can be made. Otherwise B2. Several windows, hidden and minimised ones, and closing in the middle are right |
| Message without a device | `QRasterWindow` needs none. Return, Enter, Space, Escape and the mouse work, sizes are logical (200 percent is fine), and it closes by itself when the last visible window is back |
| Still photo | Nothing keeps the window awake. `m_wait` runs only after a loss, and `update()` inside `render()` asks for one more frame |
| Seam for D4 | `takeColour()` and slot 2 are sound. The table's texture is fixed to RGBA8, and the canvas doesn't count it in the ledger; only the presentation has a reservation for it. D4 has to add one for the main canvas |
| Seam for C3 | Sound: one pipeline and at most one spare for each pane. `releaseHiddenTextures()` of C3 is not taken for a loss |
| Grant | Kept, apart from the translation file, which is justified. `pr_guard` against `main` names the row of VIEW-05-07; that comes from the stack and ends when PR 141 is merged |
| Compile errors | None found for GCC or MSVC, in the header, the canvas and the test |

## Tests

- **Can they fail?** Yes for reuse, upright and wide, colour, upload memory and the six views after a loss.
- **Not reached:** the second half of `reserveRoom()` (drop the spare, then reserve again). In `theKeptTextureGivesWay` there is either no spare or enough room, so the test passes without those lines.
- **"No new decode after a loss":** the smallest fault is one line in `recover()` that opens the current path again (`viewer.open(viewer.filePath)`), which always decodes afresh. Asking the canvas for more detail is no such fault, because the photo is whole by then. The test may miss a real one: it compares the count at once, while a decode starts later. Step to the next photo afterwards and expect exactly one more.
- **Shipped window:** its photos have one colour, so the pixels there prove that a photo is drawn, not where. The off-screen rows do prove the place.
- **What the played loss doesn't show:** `isDeviceLost()` returning true, a failing Present, Qt's own clean-up and its request for another frame, `create()` failing on a dead device, the guard in `fail()`, a device that can't be made, and two windows that lose it in the same moment.
- No fixed sleep without a reason, and no deadline under 10 seconds.

## Unverified

- Everything that needs a compiler, a test machine or a real card. The author's runs are still waiting.
- Real losses on every backend, and how often one driver change loses the device.
- A still window after a driver restart: whether the system makes it draw, and so notice the loss, before the user touches it. Add to the first step for real hardware: don't touch the mouse or keyboard.
- The screen reader and 200 percent scale on a real desktop.
- Upload time and frame pacing (PERF-QUAL, F5B).
