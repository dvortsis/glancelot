# D3 review, fourth round: the frame before the news, the kept pause and closing (PR 163)

**Verdict: CHANGES REQUIRED.** Two points block. Both are small, and the design can stay as it is. No test result exists yet, so this verdict counts only once the Linux runs `d3-7f68d6d1` and `d3-7f68d6d1-faults` are green.

- **Reviewer:** a fresh-context Opus subagent that implemented none of this packet and wrote no earlier review.
- **Reviewed:** `git diff 7e71b7bf06f33ed90c436dbce7cf11f9c0010174 7f68d6d175f7544bcbfee4baa42ffe55b80dd538` on head `7efa0e1c26c068585d09340b9c608258af271bd0`, and the finished files as a whole.
- **How:** by reading, next to the Qt 6.8.3 sources (threaded render loop, Direct3D 11 backend). The code compiles on Linux (run `d3-7f68d6d1-compile`). MSVC has not built it.
- **Third round:** B1 and B2 are solved. B3 is solved for the spinner. Its count of a second window still has gaps (B2 below).

Line numbers are those of the reviewed head.

## Blocking

### B1. While the app still tries to get the card back, closing can cut off a copy without a word

`ui/UnseenClosing.qml:26-30`; `src/render/graphics_watch.hpp:207-210`, `:436-440`, `:350-354`

For about the first 8 seconds after a loss the app tries again by itself. The window is frozen then, and no message is open. `closingStops(..., true)` calls `insist()`, which only calls `goOn()`, and that returns before `say()` while tries are left. So nothing appears.

What happens to the person while files are being moved or copied to a slow drive:

1. They close the frozen window. The files begin to stop. Nothing is said.
2. They close it again. `stopIsSlow` goes on, and the warning is meant to appear. Nothing is said.
3. They close it a third time. `mayClose()` lets the window go, perhaps with an unfinished copy in the new folder.

If the 5-second timer of `TransferFlow` runs, two presses are enough, because the timer sets `stopIsSlow` too. That also happens later, during the pause: close, Escape, wait 5 seconds, close. `onSentenceChanged` passes `false`, so the warning only changes a message that is already open.

**Smallest fix:**

- In `closingStops()`, when `show` is set and no message is open, clear `m_said` and call `say()` directly. It already works while tries are left, and `goOn()` takes the message away when the card is back.
- In `onSentenceChanged`, pass `flow.stopIsSlow` instead of `false`.

**Test:** one loss with a long `testFirstWait`, a held move, close: the message is there with the sentence. Close again: the warning is there and the window stays. A second row: close, Escape, set `stopIsSlow`: the warning opens by itself.

### B2. A window's own failure isn't counted if it was hidden during another window's loss, or if it comes right after the pause

`src/render/graphics_watch.hpp:312`, `:326-329`, `:282-286`, `:380`

A failure counts when `m_seen` equals the number of losses so far. A window whose device outlived another window's loss gets that number through `m_outlives`. But `count()` sets `m_outlives` only for windows that are in view at that moment, and not at the fourth loss. Two cases are left out:

- **Hidden or minimised during the loss.** Later it is shown and draws frame after frame, but `m_seen` keeps the old number. `back()` doesn't correct it either when the reference window makes its scene graph anew. This doesn't end with the incident: it can be hours later.
- **After the pause.** `retry()` lets every window draw again. Until `held()` runs 3 seconds later, a window that outlived the fourth loss still has an old number.

When such a window then fails, `lost()` takes it for a late report. Nothing is counted, nothing is written down, and `blame()` doesn't run. The photo that stopped the card is drawn once more, and the pause comes one loss too late, for each such window. The handoff promises the opposite: "a window that has shown a frame since the loss, and then fails as well, counts as a loss of its own."

**Smallest fix:** set `m_outlives` to the current number wherever a window is let draw again: in `count()` as now, in `drawAgain()`, and in the `Expose` branch when the window comes into view and isn't lost. A device that was lost meanwhile still reports late, because its first frame fails before `frameSwapped`.

**A related gap, in the same line:** a second window whose frame is stuck when the first one reports fails without having shown a frame. That isn't counted either. A card that was lost before answers at once, while a failure of its own takes a second or more. So keep the time at which the frame was asked for, and count a report that comes a second or more after it.

**Test:** hide the second window, lose and bring back the first, show the second, wait for `testOutlived()`, lose the second: it counts. The same after the pause. For the related gap: deliver only the first window's news, move the tests' clock on by 2 seconds, lose the second: it counts.

## Not blocking

1. **Quitting waits without a limit.** `m_writer` is a member, and the end of a `QThreadPool` waits until its work is done. If the settings folder doesn't answer, the program stays in memory after its windows are gone. `CopyMoveService` waits 5 seconds and then leaves its pool behind.
2. **A window that is destroyed while its news is on the way** isn't counted (`forget()`, `:429`). It could count there.
3. **The message jumps back.** `m_room` is the screen on which it opened. If the person moves it to another screen, the next sentence about the files puts it back (`graphics_message.hpp:83`). Take the message's own screen there.
4. **Every icon now has two animation objects,** also the many that never turn. One inside a `Loader` for the spinner alone would keep the cost of a grid cell as it was.

## The lead's questions

| Question | Result |
| --- | --- |
| A frame before the news | Right. The GUI thread waits while `unheard()` reads the list of windows. The photo isn't drawn in any window, `m_drawnName` stays, and `lost()` asks for a new frame |
| `graphics-losses.txt` | Right. At most 1 KB is read. A damaged, older or future entry is no loss. The longest wrong pause is a minute, and only if the computer's clock was also set back after a restart. A file never holds photos back for longer: "Try again" always leads on |
| Folder that can't be written | The pause then holds only until the app is closed. Nothing else changes |
| Two running copies | Each counts for itself and the last one writes. The handoff names it |
| `RotationAnimator` and `RotationAnimation` | Right. The switch goes on with the first loss and at a start with remembered losses, and only on. Programs without `ImageCanvas` keep the animator |
| Which window tells | Right: the first one in view that waits, and another one if that one is hidden. One message for the program |
| Presentation and reference window | Right, apart from B2 |
| Speed | Nothing worth naming is new: a few atomic reads for a frame, nothing for a step. No blocking work on the GUI thread, except one small read at the start |
| Textures | No path shows an older photo: whoever takes the spare texture uploads in the same frame. Room is given back when the photo is held back, left out or gone |
| A double click | Counts once, with the mouse and with Enter |
| A window that can't be closed | None on this base. Batches 21 and 22 bring some, see below |
| Compile errors for MSVC | None found |
| Grant | Kept, with the files that the lead granted |

## Batches 21 and 22

These don't block D3 on its own base. They have to be solved before it joins either batch. Git reports only some of them.

1. **`UnseenClosing` and the new `TransferFlow`** (both batches; no conflict in batch 21).
   - `closePhase` has a new value, "waiting": nothing runs, but something is still to be read. With an unseen window `ask()` then calls `stopAndClose()`, which doesn't close, and `lookBack()` closes again. While the text waits behind an open dialog, such as the one for renaming, this repeats without end. The window can't be closed, and the app is busy all the time.
   - `working` is now true for a rename and a new folder as well. `inTrash` takes them for the Recycle Bin, so the message says "Files are still being moved to the Recycle Bin" to somebody who renames a photo.
2. **`SavingMarks`** (batch 22). Its `mayClose()` has no way for a window that nobody can see. It says nothing, and the second close works only after a QML `Timer` has opened its dialog. That timer can stand still while nothing is drawn. If the drive doesn't answer, the window then can't be closed. Keeping both sides of the conflict in `onClosing` isn't enough.
3. **Stars, flags and labels** (batch 22) act on the photo on the canvas, but aren't in D3's list in `commandBlockedReason()`. They could mark a photo that is held back and that nobody sees.
4. **PR 134.** Its one-line Tab handler takes the place of D3's. The order has to be: `leftOutPhoto.focusButton()`, then `recoveryState.focusFirst()`, then `focusAfterPhoto()`. Its lists with `changedNotice` and `recoveryState` need `leftOutPhoto` too.
5. **PR 147.** Only the include lines of `image_canvas.cpp` meet. Its handling of a held key works with D3's filter.
6. **The metadata panel.** Batches 21 and 22 and PR 134 still have the old bar. The merge takes D3's spinner. Neither batch adds another motion on the render thread.

## The message as an interface

Skills used: application-interface-design and design-review. Method: source inspection. Nothing was rendered, so how it looks is unverified.

- **Blocking:** B1. The person gets no answer at the moment when they try to leave.
- **Polish:** the jump to the first screen (point 3).
- **Good:** one title, one reason and one next step in plain words. The text size follows the app. The arrow keys no longer reach "Close Glancelot". The button that is unavailable says for how long. The state isn't shown by colour alone.

## Tests

- The new tests can fail for the reason they name. The one for the frame before the news really draws without returning to the event loop. The rows about the file differ in one thing each.
- **Missing:** closing while the app still tries (B1), and a window that was hidden during the loss (B2). `closingWhileFilesAreMoved` covers only the pause, and closes again at once after Escape.
- No fixed wait without a reason, and no deadline under 10 seconds.

## Unverified

- Every test result and the run time of the test program, on both systems, and the MSVC build.
- Real losses. Whether the device of one window outlives a loss of another depends on the driver. B2 matters where it does.
- The message with a screen reader, at 200 percent, in both themes and on two screens.
