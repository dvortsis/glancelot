# D3 review, third round: the limit, the pause and the message (PR 163)

**Verdict: CHANGES REQUIRED.** Three points block. Each has a small fix, and the design can stay as it is.

- **Reviewer:** a fresh-context Opus subagent that implemented none of this packet and wrote neither earlier review.
- **Reviewed:** `git diff 423f28a4313450642717a8ba7171b103c2606713 7e71b7bf06f33ed90c436dbce7cf11f9c0010174` (code `6413a267417831b10e77b1be8ca3867d4cd23d12`), with the whole packet (base `d5a31a19f73f34222076fd6db85f47f957de255f`) as context.
- **How:** by reading, next to the Qt 6.8.3 headers and sources (threaded render loop, animator controller, animated nodes of Qt Quick Controls). The code compiles on Linux (run `d3-6413a267-compile`). No test result existed yet, and MSVC has not built it.
- **Second round:** both of its blocking points are solved. The reference window is made anew by the object that stays, and `goOn()` ends an incident whenever no window in view is lost.
- **Not reviewed, decided by the lead:** three losses a minute, the two buttons, trying without photos, upload times.

Line numbers are those of the reviewed head.

## Blocking

### B1. After a loss, one more frame can draw the same photo before anybody has decided

`src/render/graphics_watch.hpp:216-220`, `:291`; `src/render/image_canvas.cpp:316-317`

The news of a loss is posted to the GUI thread. If that thread is already waiting for the render thread to take the next frame, the news waits too. Qt's render thread then goes on without a pause: it ends the scene graph, takes the waiting request, makes a new device and draws (`run()`, the sync request in `event()`, `handleDeviceLoss()`; nothing there drops the request). Holding back `UpdateRequest` and `Expose` can't stop that frame, because it was asked for before. This is the usual order when something keeps asking for frames while the card hangs: an animated photo, a fade, or a person who moves the photo.

What happens to the person, with an animation that stops the card:

1. The second loss holds the photo back, but the frame that was waiting has already drawn it again.
2. That frame is the third loss. `m_given` is 0 by then, so `blame()` takes it for a loss without photos and clears the guilty photo.
3. The photo is drawn again, the fourth loss comes, and the message appears. The waiting frame draws the photo once more after that, which is a fifth loss.

So the photo isn't found before the message, and the limit comes one frame late.

**Smallest fix:**

- Count the losses that the GUI thread hasn't heard of yet, in an atomic of the watch: up in the direct connection, down in the posted call.
- While any watch has one, `synchronize()` treats the photo as held back and leaves `m_drawnName` as it is. The GUI thread waits at that moment, so the list of watches can be read.
- `lost()` calls `tellChanged()` at its end, so that the canvases draw again after an ordinary loss.

The waiting frame still comes, but without the photo. After an ordinary loss the photo is missing for that one frame.

**Test:** send the end of the scene graph and its new start, then `canvas->update()` and `window.grabWindow()`. That draws without returning to the event loop, which would deliver the news first. Expect no texture; today there is one. A second row does the same at the second loss and expects the photo to stay a suspect.

### B2. Closing Glancelot and opening it again skips the pause

`src/render/graphics_watch.hpp:158`; the handoff names it under "Limits"

The losses are kept in memory only. During the pause "Try again" is unavailable, and the button beside it is "Close Glancelot". So closing the app and opening the same photo again is what many people will do, within a few seconds. The new program starts at zero: everything is drawn as before, the first loss blames nobody, and up to three more losses follow before the next message. The pause is there to prevent exactly that.

**Smallest fix:** `count()` also writes the last four times to a small file beside the app's other state, and `GraphicsCard()` reads it once.

- `steady_clock` runs on across programs on both systems until the computer restarts, so the times can be compared. Drop a time that is later than now.
- If four of them are less than a minute old, the program starts stopped and shows the message. It must then also set `m_incident`. Otherwise `held()` never runs after "Try again", and the photos stay held back for ever.
- A missing or damaged file means no losses.

Two programs that run at the same time still count separately. Adding their losses up would count one ordinary loss several times, so that stays a limit to name.

**Test:** four losses, `testForget()` without deleting the file, a new window: stopped, with a message. The same a minute later: nothing.

### B3. Two motions run on the render thread. One was slowed down for everybody, the other was forgotten

`ui/UiIcon.qml:74`; `ui/MetadataHud.qml:390`

**The forgotten one.** While the metadata panel says "Reading metadata...", it shows an indeterminate `ProgressBar` of the Basic style. Its node asks for the next frame by itself, on the render thread (`QQuickAnimatedNode`: direct connections to `beforeRendering` and `frameSwapped`). In a window that still has its device, this goes on during the stop. It doesn't end when the metadata has arrived either, because hiding the bar takes a frame, and frames are held back. So that window draws through the whole pause, although the message says that the card is resting.

**The slowed one.** Every spinner of the app now turns on the GUI thread, so it stands still whenever that thread is busy for a moment. That is when it is needed most, and it happens on every computer, for a case that most people never see.

**There is a way to have both.** Hiding the item or setting `running` to false isn't enough, as the handoff says, because both need one more frame. But the switch can be made much earlier:

- Until the program has seen its first loss, the spinner is a `RotationAnimator`, as before.
- From the first loss on, and for as long as the program runs, it is a `RotationAnimation`. One flag that only ever goes on, with a change signal that QML can read, is enough.
- `count()` already asks every working window for a frame after losses one to three, so the animator has ended long before the fourth. Don't tie the flag to `incident()`: an incident can end between two losses of the same minute.
- Use two animations with `target: icon` instead of two `on rotation`.
- With B2, a program that starts with remembered losses starts with the flag on.

The metadata panel takes `UiIcon { name: "spinner" }` like all other places, and the same rule covers it. Its file needs the lead's grant.

**Test:** `aSpinnerStandsStill` stays. Add the metadata panel in its loading state, and a row that checks that the animator runs before the first loss.

## Not blocking

1. **Text size.** The message uses the system's font (`graphics_message.hpp:150`) and ignores the app's own text size. Whoever set it to 200 percent gets this message at 100 percent. `colours()` already reads the main window's palette; its `font` property can be read the same way.
2. **The warning about the drive can stay unseen.** After Escape there is no message, and `closingStops()` only rewords an open one. Closing the window by its own X then shows nothing, the second press after five seconds shows nothing, and the third closes, perhaps with an unfinished copy. `closeUnseen()` should bring the message back.
3. **Nobody says that closing again helps.** "Finishing the current step first." reads like a wait without an end when the drive doesn't answer. Add "If this takes too long, close again."
4. **The Recycle Bin.** `closingStops` in `ui/Main.qml` says "Files are still being moved" and warns of "an unfinished copy in the new folder" also when photos go to the Recycle Bin. The dialog has its own words for that.
5. **Left and Right change the button.** They are also the keys for stepping through photos. Whoever steps on while the message opens lands on "Close Glancelot", and Space or Enter then closes the app. Ignore keys for the first second, or let only Tab change the button.
6. **A problem while stopping.** `workChanged()` keeps the window open when something went wrong, and shows a list that nobody can see. The line just goes from the message. Closing again works.
7. **Place of the message.** It is centred over its window without looking at the screen. If that window is partly off screen, the buttons can be too. Keep it inside `availableGeometry()`, also after `reword()` makes it taller.
8. **Minimised owner.** If the window under the message is minimised, the message goes with it. A click in another window then only activates the hidden message (`insist()`). Say it again over the window that was clicked.
9. **A window that fails on its own just after another one** isn't counted (`:270`). That needs a device that outlived the other window's loss, for example two windows with the same photo. Most of it closes if `count()` also sets `m_asked` on the windows that it updates, and `frameShown()` takes over `m_seen` for a window that isn't lost before its early return. A failure in the very first frame after it can't be told from a late report.

## The lead's questions

| Question | Result |
| --- | --- |
| Paths to a further loss | B1, B2, the bar of B3, and the uncounted window of point 9. Otherwise none found: resize, show and new windows (tooltips, panels, presentation, reference) are held at `Expose`, and every other request at `UpdateRequest`. Filmstrip and thumbnails draw only with their window. The message is a raster window. `grabWindow()` is used only for the command-line screenshot |
| Count shared by all windows | Yes, one `GraphicsCard` for the process. Two processes count separately |
| A press during the pause | Right. `pause()` looks at the oldest of the last four, and the try begins only when that one is a minute old |
| `goOn()` | Sound. I went through lost, back, hidden, shown, closed, given up and "Try again" in different orders. Each ends in a running timer, in drawing or in a message. With no window in view it waits, and the next one that is shown brings it on |
| Closing | Works in every state, also during a move. With a silent drive it takes up to three presses (points 2 and 3) |
| Blame | Right apart from B1. An innocent photo is left out only in the cases that the handoff names, and "Try again" brings it back |
| File commands | Wait while the photo is held back, and go on for a left-out photo, which is named on screen |
| The message | Focus stays on "Try again", and Enter, Space, clicks and a double click during the pause close nothing. The buttons don't move. The seconds change without an announcement. Long labels go below each other, also mirrored. Open: points 1, 5 and 7 |
| Drawing | The first review's result stands. The new lines only add the name of the photo that was drawn. No stale picture, the ledger balances after a loss, and nothing decodes or blocks on the GUI thread |
| Compile errors for MSVC | None found in the headers, the canvas and the test. The initialisers match the members, and the accessibility calls match the 6.8.3 headers |
| Grant | Kept, with the files that the lead granted |

## The message as an interface (design-review)

Method: source inspection. Nothing was rendered, so how it looks is unverified.

- **Important:** the text size (1) and the arrow keys (5).
- **Polish:** the place on screen (7).
- **Good:** one title, one reason, one next step. The first button keeps the focus while it is unavailable and says for how long. The state isn't shown by colour alone.

## Tests

- **They can fail for the right reason.** The clock of the minute belongs to the tests, and `Steps` holds each step of a trial. The handoff names the limits of the software renderer and of played losses.
- **Missing:** B1. A played loss is sent from the GUI thread and processed before the next frame, so no test sees the order of B1. Also missing: B2, the metadata panel, the closing of a window after Escape.
- No new fixed wait without a reason, and no deadline under 10 seconds.

## Unverified

- Every test result, on both systems, and the MSVC build.
- Real losses. B1 and the bar of B3 follow from Qt's sources and were not seen in a run.
- The message with a screen reader, at 200 percent and in both themes.
