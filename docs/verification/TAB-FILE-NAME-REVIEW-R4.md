# TAB-FILE-NAME: review, round 4 (PR 78)

**Verdict: CHANGES REQUIRED** (two findings, each with a small fix that I tried)

- Reviewed head: `cc6cfe40dab51a6bdd7555cdde8c2b2b29cc2e5c`. Scope: `git diff 065925c4 cc6cfe40` only.
- Fresh reviewer, who worked on neither the packet nor its earlier reviews. Windows 11, Release, offscreen, software renderer. Line numbers are those of the head.

The repair for the state change works, and the old test's fault was named correctly. But the new test fails in about one run of six on this PC, so batch 12's gate could stop on it again. And a real photo step still moves the tabs under the finger.

## Findings

### 1. `aClickOnATabLands` still fails at random (blocking)

`tests/tab_file_name_ui_tests.cpp` 553 to 555. Unchanged head, unchanged program:

```text
FAIL!  : aClickOnATabLands() 'strip->property("scrolled").toBool() && qAbs(tabRect(2).left() - before.left()) < 0.5' returned FALSE.
         (under the finger: tab 2 goes from 408 to 398)
```

| How it was run | Failed |
| --- | --- |
| Alone, one after another, first four | 0 of 4 |
| Six at a time with two busy processes | 0 of 24 |
| Alone, one after another, later | 6 of 14 |
| Eight at a time | 3 of 24 |
| Inside the whole program | 2 of 3 |
| **Together** | **11 of 69** |

**Cause.** It is the fault that the handoff describes, in a new place. The window holds back finger moves until its next frame. After the last six moves of 10 px the test waits only for the first tab to be narrow, which it already is, and then for two equal pictures. `settle()` can see those before the held moves arrive. The test then reads `before`, and the strip moves on afterwards. The step is always the moves still held: 10 px above, and all 60 px when I limited the window to one frame every 20 ms:

```text
frames at most every 20 ms:  3 of 12 failed (under the finger: tab 2 goes from 458 to 398)
frames at most every 40 ms:  0 of 12 failed
frames at most every 150 ms: 0 of 6 failed
```

So very slow frames, which the author tried, hide it.

**Suggested fix.** Before `settle()`, wait until the window has drawn, so that the held moves have arrived:

```cpp
QSignalSpy frames(h.window, &QQuickWindow::frameSwapped); h.window->update();
QTRY_VERIFY_WITH_TIMEOUT(frames.count() >= 2 || (h.window->update(), false), 10000);
```

With it 0 of 24 runs failed at 20 and 40 ms a frame (without it 3 of 24, all at 20 ms). At the normal rate it passed 14 of 14, but the same build without the wait then passed 14 of 14 too, so that says nothing. The failures come and go with the state of the machine. The cause is sure from the size of the steps; the fix needs more repeats, inside the whole program as well.

### 2. Another photo during a drag, or in the three seconds after it, throws the tabs to the start (blocking)

`ui/Main.qml` 2055, with 1988. The comment and the handoff say that another photo doesn't end the scrolling "under a finger or before its tab could be tapped". `scrolled` does stay true, but the tabs jump anyway. `x` is the strip's `contentX`, with five tabs at 540 px:

| A photo step (key or slideshow) | `065925c4` | This head | With the fix below |
| --- | --- | --- | --- |
| Finger still down | 231 -> 105, name wide | 225 -> **0**, name short | 231 -> 231 |
| Finger lifted 0.4 s before | 231 -> 105, name wide | 225 -> **0**, name short | 231 -> 231 |
| Dragged with the mouse, pointer still there | 315 -> 105, name wide | 315 -> **0**, name short until the pointer leaves | 315 -> 315 |

The tab that the finger brought is gone, and the name also stays at its short width (120 instead of 225 px). Before this change the name at least had its width back at once, so here the change makes things slightly worse.

**Cause, by reading and from the fix.** A state change leaves the list of tabs equal, so nothing is rebuilt. That is all the test tries. A photo step changes the list (each tab holds its photo), so all tabs are rebuilt. Meanwhile `tabRow.childrenRect.width` shrinks, and the strip is pulled back to 0.

**Suggested fix**, one word in line 1988, tried in my worktree. A `Row` sets its implicit width only once its items are placed:

```qml
contentWidth: tabRow.implicitWidth
```

With it `contentX` stays put in all six cases above, a finger that is still down goes on from there, and the name has its full width once the scrolling ends. I tried only these cases, so the whole `tab_file_name_ui`, `input_ui` and right-to-left layout need a run with it.

Taking the guard out instead (`onPhotoChanged: scrolled = false`) gives back what `065925c4` did.

**Test to add:** a photo step in place of the bare `stateChanged()` in one of the two places. Today nothing checks these lines, see note 1.

## Notes, not blocking

1. **Two of the three new rules have no test.** With only the guard (2055), only `onPhotoChanged`, or only `onTabSetChanged` (2053) taken out, `aClickOnATabLands` passed 3 of 3 each time. My own check below shows that `tabSet` works.
2. **The repair is for the narrow bar only.** At 1180 px with eight tabs, where the name stands beside the tabs, a state change under the finger still moves the strip from 174 to 0, at both heads. `revealActive` on `main` does the same, so this isn't new, but the handoff should say so.
3. **`scrolled` can stay true for longer without a pointer** (note 10 of round 3). A wheel turn that arrives while the pointer isn't over the strip has nothing to end it. Any state change used to; now only another photo or tab does. After 3.5 s and a move of the mouse elsewhere, the name was still 120 of 225 px wide. I sent that wheel turn artificially and don't know whether a real mouse can do it. Starting `scrolledRest` in the `WheelHandler` when `stripHover` isn't hovered would close it.

## Which events end the scrolling

My own check, five tabs at 540 px, the second one active, on both heads. It covered five starts: wheel with the pointer over the strip, wheel with it elsewhere, finger down, finger lifted, and mouse drag with the pointer still there.

| Event | This head | Right? |
| --- | --- | --- |
| Next tab by command, also to a tab with the same folder and photo | ends at once | yes |
| New tab | ends at once | yes |
| A tab closed before, after or at the active one | ends at once | yes |
| Viewer state only | goes on; ends when the pointer leaves or 3 s after a drag | yes |
| Photo step or slideshow after a wheel turn | ends once the photo has changed | yes |
| Photo step or slideshow during or just after a drag | goes on, but the tabs jump | no, finding 2 |

- In every case with a pointer or finger the name had its full width in the end: 225 of 225 px. The only exception is note 3.
- `tabSet` is the number of tabs and the active one. Closing a tab before the active one changes both; closing one after it changes the number. No action changes the tabs and keeps both, by reading `newTab`, `activateTab`, `closeTab` and the restore at start. Tabs can't be moved in this version.
- First values and restored tabs, by reading: `scrolled` starts false, so the first change does no harm. Both properties are followed while the strip is hidden too.

## Test runs

- **Old program, new test:** 3 of 3 failed, as they should: `under the finger: tab 2 goes from 398 to 563`.
- **Old test, frames at most every 150 ms:** 6 of 6 failed at `scrolled`, like the gate. New test: 6 of 6 passed.
- **Test rules:** no fixed sleeps, all waits have at least 10 s, the loop for the drag is bounded. Apart from finding 1 it checks more than before. After the drag, the extra check took 5 to 18 ms of the 3 s.
- **Whole program**, three runs: finding 1 in two of them. `unusualNamesShowAsWritten` failed in two, in a temporary folder with a very long path, which is a known limit of its long names. With a short one it passed 3 of 3. The other 15 tests passed each time.
- **Neighbours:** `tabStripSwitchesLocationsAndHidesAtOneTab` passed. `b1_followup_opened_ui_tests`: 59 passed, 116 skipped (they run as their own tests), and of those the rows "tab, same folder" for the grid and the preview passed.

## Not verified

- Linux and the gate's own failure. There is no finished hosted run on this head.
- A real finger, mouse, screen or graphics driver. Touch was simulated.
- The rest of `input_ui_tests` and the full suite.
