# D3 review, second round: incidents, left-out photos, windows without a device (PR 163)

**Verdict: CHANGES REQUIRED.** Two points block. Both are small to fix.

- **Reviewer:** a fresh-context Opus subagent that implemented none of this packet and didn't write the first review.
- **Reviewed:** `git diff 620906652a019ec120d8df1be690f793cd2cc3b2 423f28a4313450642717a8ba7171b103c2606713` (code `1e47c3ccc98943311ffb2e113e0c5cc3cf1f9749`), with the rest of the packet (base `d5a31a19f73f34222076fd6db85f47f957de255f`) as far as it was needed.
- **How:** by reading, next to the Qt 6.8.3 headers and sources (threaded render loop, `QQmlInstantiator`, `QQmlDelegateModel`, `Qt.callLater`, the QML code generator, posted events, the Windows key mapper). Nothing was compiled or run.
- **First round:** both blocking points of [D3-REVIEW.md](https://github.com/dvortsis/glancelot/blob/claude/review-d3-r1/docs/verification/D3-REVIEW.md) are answered in the design. B2 is solved. B1 is solved apart from the point below. What it says about the reuse of textures and pipelines stands.
- **Not reviewed, decided by the lead:** when a recovery counts, blame by trying without the photos, how long a photo stays left out, upload times.

Line numbers are those of the reviewed head.

## Blocking

### B1. The reference window goes away at the first failed try and never comes back

`ui/Main.qml:2477`

```qml
function graphicsAnew() { referenceMaker.active = false; Qt.callLater(() => { referenceMaker.active = true }) }
```

The function belongs to the window that it removes, and Qt drops the delayed call together with that window:

1. `active = false` makes the Instantiator release the window, which calls `deleteLater()` at once (`QQmlDelegateModelItem::destroyObject`).
2. `Qt.callLater` then posts its own event. That one comes second, so the window is deleted first.
3. The arrow function captures no variable, so its scope is the QML context of `graphicsAnew`. For such a function `QQmlDelayedCallQueue::addUniquelyAndExecuteLater` guards the call with the scope object, which is the window. `DelayedFunctionCall::execute` does nothing once that object is gone.

**Scenario:** a photo is pinned while no device can be made. The window disappears, no message comes, and `active` stays false. Pinning does nothing for the rest of the session, also after the card is back.

**To do:** put the function that switches `active` off and on again on the `Instantiator`, which stays alive, and let `graphicsAnew()` call it. `aReferenceWindowWithoutADevice` should fail on this head, at the second wait for `shows()`, so it is the right test.

### B2. An incident can stay open while the app is in use, and then every photo seen since is held back

`src/render/graphics_watch.hpp:150-156`, `:224-230`, `:310-315`; also `:56-61`

An incident ends only through `m_hold`. Nothing starts that timer when the last lost window **leaves the view** while no try is waiting. `resume()` runs only when a window becomes visible.

**Scenario:** the card is lost. The main window gets a new device, the reference window doesn't (once B1 is fixed, also when its first device can't be made), and the message comes after five tries. The person presses Escape and closes the reference window. The main window stays visible, so nothing calls `settle()` until a window is hidden and shown again. Until then:

- `m_incident` stays true, and `draws()` adds the name of every photo to `m_drawn`, without a limit.
- `m_tries` stays at 5. At the next loss, perhaps an hour later, the message comes at once, without one try.
- `count()` takes this for the second loss of the same incident and makes **every photo in `m_drawn`** a suspect. They come back one at a time, about 3 seconds each, in the order of a hash. After 300 photos, the one on screen can stay blank for a quarter of an hour, without a word.

Two more ways into the same state:

- A window reports its loss when it is already hidden, while another one works: `lost()` stops `m_hold`, and `again()` returns at once.
- "Try again" on a left-out photo while another window is still lost: `tryPhoto()` calls `settle()`, which stops `m_wait`. Then `askForFrames()` returns, because a window is lost. The tries for that window stop until a key is pressed in it.

**To do:**

1. Call one function wherever the set of lost windows in view can shrink (hidden, closed, `forget()`) and at the end of `lost()`: nothing lost in view, an incident open and no timer running means `settle()`. `tryPhoto()` calls `settle()` only when no window is lost in view.
2. Suspect only photos that a visible canvas shows at the time of the loss. This limits the set and the wait in every case.
3. Test: two windows, one lost until the message comes, Escape, hide it. The incident must end while the other window stays visible.

## Not blocking

1. **Order of the photos that come back** (`:288`). `*m_suspects.cbegin()` is a hash order. Even in one normal incident, holding Next for the 3 seconds between two losses makes dozens of suspects, and the photo on screen can be the last of them. With a main window, a comparison and a pinned photo it can take 12 seconds or more. Try the photo in the active window first. Point 2 of B2 removes most of the rest.
2. **Blank without a word for longer than 3 seconds.** The handoff accepts an empty window for about 3 seconds. With several photos it is longer. Say something after the first trial, or keep the number of trials small.
3. **Keys act on a photo that is held back.** `blind()` covers windows without a scene graph only. While a photo is a suspect, the window is alive, the photo isn't shown, and file commands still go to it.
4. **Two incidents a few seconds apart.** There is really no end and no message: each loss starts a new incident, and the first loss never blames a photo. This is **not acceptable** for an animation, which draws on its own with nobody at the computer. A still photo is less exposed: it draws no frames, and the frame asked for after 3 seconds usually finds the stop inside the incident. Cheap remedy, recommended for this round: a loss within a minute after the end of an incident counts as its second loss, not as a first one. It doesn't block, because it is a listed limit, rare, and no worse than without this packet.
5. **The message is wrong when only one window is affected** (`:322`). "Glancelot can't show anything until it works again" also appears when only the reference window got no device, and it blocks the working main window.
6. **A panel without a device, after Escape.** `failed()` doesn't set `m_lost` for it, so `blind()` is false: the panel is blank and takes keys, and no second message comes.
7. **Notice about the other screen.** `followGraphics()` runs inside `setPhoto()`. If the output gets a left-out photo before the main canvas does, the main window says "on the other screen" although it shows the same photo a moment later. Whether that order occurs was not checked.
8. **A second window that notices the loss late** waits for the running timer and takes part from the second try on. Harmless, but the handoff says "at once".

## The lead's questions

| Question | Result |
| --- | --- |
| Loss during a try; late report by a second window | Right. `m_seen` against `m_serial` separates a late report from a new loss, and the posted calls keep the order of the render threads |
| A window opened during an incident | Right. It gets its number with its first device |
| All windows hidden or minimised | The incident pauses, and ends after one is shown again. The exception is B2 |
| A card that never comes back, or comes and goes | Right: five tries, then one message. `m_tries` goes back to 0 only after a shown frame |
| Quitting during an incident | Sound. The watches go with their windows, `forget()` takes itself off the list first, and posted calls end with their receiver |
| Threads | Sound. The direct connections touch only atomics and post. `draws()` and `generation()` run while the GUI thread waits |
| Event filter on the application | One comparison for each event of the GUI thread. It always returns false, so it swallows and reorders nothing |
| Holding back Qt's requests | By documented means: an event filter and `QEvent::UpdateRequest`. Showing or resizing a window makes Qt draw without such a request. That is one more try, which does no harm. Animations and QML timers can stand still while the only visible window is blind |
| Reference window after an ordinary close and open | The same window object as before: only `visible` changes. Place, size, photo, keys and focus are as they were, and the transient parent is now set by hand. Nothing outside uses its ids |
| A healthy window that is deaf | None found. `m_alive` is set before the window can show anything, and `blind()` needs it to be false. Alt+F4 never reaches the filter on Windows |
| First start without a card | Message, then exit code 1 through the normal end of the event loop. Position, session and window slot are saved and released as at every exit. Closing the message in another way does the same |
| Message window | The interfaces are registered, belong to Qt's cache and are deleted before the window. Return, Enter, Space and Escape work, sizes are logical, and the colours are those of the theme |
| Compile errors | None found for GCC or MSVC in the headers, the canvas and the test. Every overridden function matches the 6.8.3 headers |
| Grant | Kept, with the files that the lead granted |

## Tests

- **They can fail for the right reason.** The steps of a trial are held by `Steps`, which stops the clock at each change. I found no race that the short times hide.
- **"At least one decode" is still worth something.** The test compares the count before and after the loss, and a step to an unseen photo shows that the counter still counts. An exact number before the loss would test the decoder's two steps, not this packet.
- **Missing:** B2; the order of the photos that come back; the button and Escape of the first-start message with the exit code (the test only lets the message go by itself).
- No new fixed wait and no deadline under 10 seconds.

## Advice: a smaller design with the same promises

1. Keep for the program: the number of tries, the time at which the last incident ended, the left-out photos, and one ordered list of photos that are held back.
2. Loss: try again with the growing waits, as now.
3. Second loss of an incident, or a loss within a minute after one: hold back what the visible canvases show, the active window first.
4. Each time the card holds, give back the first of the list. A loss right after that leaves this photo out.
5. A loss while everything is held back clears the list: the photos are innocent.

`m_drawn`, `m_cleared`, `m_innocent` and the hash order go. Nothing grows with the number of photos seen, and points 1 and 4 above are covered.

## Unverified

- Everything that needs a compiler, a test machine or a real card. B1 follows from Qt's sources and was not seen in a run.
- Real losses on every backend, and a device that really can't be made. How often a photo can stop a real card later than 3 seconds after each return.
- The message with a screen reader and at 200 percent scale on a real desktop.
