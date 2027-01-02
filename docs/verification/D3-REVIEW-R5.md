# D3 review, fifth round: what counts for the pause, the colour table and the corrected tests (PR 163)

**Verdict: APPROVED, on two conditions.** Nothing blocks by reading. The verdict counts once the lead has checked both:

1. **The fault run `d3-6b25c501-faults`.**
   - `d3_control` and `d3_control_app` pass.
   - Each of the 76 `d3_fault_*` rows is red, apart from `d3_fault_ag1`, which depends on timing and may be green.
   - Each is red at an assertion of the test that it names, not through a crash, a time limit or a test that wasn't found.
   - These rows belong to this round: `Y1`, `Z1`, `aa1`, `ab1`, `ac1`, `ad1`, `ae1`, `af1`, `ah1`, `N2`, `U2`.
   - These show that the corrected tests still catch what they were for: `a3`, `h2`, `r1`, `B1`, `51`, `C1`, `w1`, `o1`, `u1`, `61`, `71`, `Q1`.
2. **The program itself, `glancelot`, builds at this code.** The last run that built it is `d3-e9d546ad`. After that `image_canvas.cpp` and `graphics_watch.hpp` changed, and the later runs built only test programs.

- **Reviewer:** a fresh-context Opus subagent that implemented none of this packet and wrote no earlier review.
- **Reviewed:** `git diff 7efa0e1c26c068585d09340b9c608258af271bd0 8905695b93907c81024a40d1daf50f29330a7158`. The code is that of `6b25c501`; the last commit changes only the handoff.
- **How:** by reading, with `graphics_watch.hpp` as a whole. Nothing was run for this review.
- **Runs that exist:** `d3-6b25c501-app` is green on Linux (`render_reuse` 18.1 s, `render_reuse_app` 19.7 s). `view_quality` and `view_quality_ui` passed in `d3-7db4f67a-two`, and their code hasn't changed since.

Line numbers are those of the reviewed head.

## The fourth round

Both blocking points are solved.

- **B1, closing without a word:** `closingStops()` now opens the message while the app still tries, and the warning opens it by itself (`graphics_watch.hpp:217-224`, `UnseenClosing.qml:26`).
- **B2, a failure that wasn't counted:** a window gets the current number with its first frame after it was shown, after the pause and after another window's loss (`:239`, `:311`, `:369`). A frame that was stuck for a second counts too (`:302`).
- **Smaller points 1 to 3** are in. Point 4 (two animation objects for each icon) stays, with a reason that I accept.

## Not blocking

1. **The countdown can stop by itself.** `graphics_watch.hpp:359`. The person has pressed "Try again" and the button counts down. If a frame that was still on its way in another window now fails, `enter()` stops `m_wait`, which is the countdown. The button says "Try again" again, and the press is forgotten. Smallest fix: stop `m_wait` only if `m_stopped` wasn't set yet. `retry()` then goes on waiting with the new time.
2. **A late report right after the pause can stop the app again.** `:346-361`. One window fails at 0, 10, 20 and 30 seconds while another one is hidden, and the hidden one is shown during the pause. At 60 seconds both may draw. The second window's old device fails at once, which counts, and the oldest of the last four is now the one at 10 seconds. So the message is back for another 10 seconds and wants another press. This is on the careful side and ends after that press. But the handoff says that nobody has to press twice. Either keep the press until the card is back, or say it in the handoff.
3. **`forget()` reports while the message still belongs to the dying window.** `:467-474`. `report()` tells the canvases, and `m_teller` is cleared only afterwards. If a handler ever called `say()` from there, it would ask a window that is already destroyed (`:503`). I found no such handler today. Moving the report below the lines that clear `m_teller` removes the trap.
4. **Handoff and pull request text** still say that the fixes of two tests haven't run. They have: `d3-6b25c501-app`.

## What was checked

| Question | Result |
| --- | --- |
| A window closes with its news on the way | Right. Its render thread has ended by then, it is out of the list before the report, and the report reads only the watch's own members. Nothing of the graphics is touched |
| Which thread | Right. The render thread only reads the clock, changes atomics and posts. `m_seen`, `m_expects` and `m_lost` belong to the GUI thread. Textures are still released only by the renderer |
| Late report or a failure of its own | Right. The time is taken on the render thread, so a busy GUI thread doesn't turn one into the other. A new loss sets the time anew |
| A new device before the news | Right. The posts keep their order: lost, back, outlived |
| Photos one at a time | Right. `m_asking` closes with the first complete answer, and each new wait clears it. A photo can't skip its turn when two windows answer together |
| A card that keeps failing gets a pause first | Right. Each window's failure counts, at most three of one round. After a window is back, its next failure always begins a round. At the stop every try that was allowed is taken back (`:360`) |
| Hidden, shown, another screen | Right. A window shown during the stop is kept back and draws after it. The message takes the screen on which it stands now |
| Quitting | Waits two seconds at most for the file, then leaves the thread behind, as `CopyMoveService` does |
| Colours | Right. Both passes give the table one sampler when it stands in for the smaller levels. The shader doesn't read that place then. Direct3D 11 and Vulkan have a sampler for each place and were not affected. `main` binds only the photo and the table, so it never had this |
| What the person sees and hears | The message opens with the sentence about the files, also in the first seconds. A screen reader gets the message and then that sentence |
| Compile errors for MSVC | None found |
| Files | In the grant, plus two lines in `tests/view_quality_tests.cpp`, which the handoff names as asked for by the lead |

## The corrected tests

- **First upload** (`theShippedWindow`): right. The pipeline is made before the upload in the same frame, so the count starts after it. A pipeline for each step is still seen.
- **Keyboard focus** (`activated()`): stricter than before, and right.
- **The played return** asks the window for a frame, as the app does. Only a renderer that draws ends the wait.
- **The colour table** is now compared with the exact colour that is expected, not only with another table's picture. That is stricter.
- **`threeLossesAMinute`:** the row with one window and the row with two failing together cover the two ways to reach the limit. Neither can pass without a stop at the right failure.
- **`aDestroyedWindowHasFailedToo`** plays the order that failed before, each time.
- No assertion that can't fail, no fixed wait without a reason, no deadline under 10 seconds.
- **Could be better:** the fault `ag` is seen only by chance. A test that sends both windows' frames before the event loop runs would see it each time. Run `d3-e9d546ad` did fail on the old code there, at `photoWaiting()`.

## Unverified

- **Windows:** nothing was built or run. The tests that now need the real keyboard focus are `nothingHappensUnseen`, `onlyOneOfTwoPhotosIsLeftOut` and `theWayBackFromALeftOutPhoto`.
- **The fault `af` on Windows:** it puts the OpenGL fault back. With Direct3D 11 that changes nothing, so `d3_fault_af1` should be green there. That is no gap in the test.
- **On Linux since `d3-e9d546ad`:** `photo_canvas`, `viewport`, `monitor_output`, `monitor_customization`, `monitor_customization_ui` and `reference_pin`, which use the changed canvas. The gate runs them.
- A real card and driver, a real loss, Vulkan, two screens, and the message with a real screen reader.
- The user interface was read, not rendered. The only QML change is one line.

The list "Before D3 joins batch 21 or 22" in the handoff stays open and has to be done when the batch is joined. PR 141 must not land without this one.
