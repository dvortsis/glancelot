# CONTRAST-AFTER-E6 handoff

Written for: the lead and the fresh-context reviewer. Implementer: a Claude Code (Opus) subagent. It did not review this packet.

| | |
| --- | --- |
| Branch / PR | `claude/contrast-after-e6`, PR 143 (draft) |
| Base | cut from `d3abeefe07cc42a3851c252973946f5dd9123d32`; `main` at `f4e12ffd` is merged in |
| Diff | `git diff origin/main...claude/contrast-after-e6` |
| Reviewed | `ee5bdeb4`, CHANGES REQUIRED (`docs/verification/CONTRAST-AFTER-E6-REVIEW.md` on `claude/review-export-contrast`) |
| State | Nothing has been compiled or run yet. The targeted Linux runs are waiting, see "Tests" |

The row stays open after this pull request: the filter pin's marker is still to come (see "Left out").

## What the person notices

- The focus ring of a filled button (Delete, Replace, Export, Open) can be seen in every palette. While the button has the keyboard focus its fill is a little smaller, and a gap separates it from the ring. The button and its text don't move.
- The close button of the title bar has the same ring on its red fill.
- The dot beside a changed setting can be seen in the light palettes too.

## How it works

- `ui/UiButton.qml`: the ring is the button's own border, as on every other button. On a button with a primary or danger fill, the fill is an item of its own, inset by the ring and 2 px while the button has the focus.
- `ui/SettingRow.qml` and `ui/UiSwitch.qml`: the dot uses the primary colour instead of the accent. No token and no catalog colour changed.

## After the review

| Finding | Change | Test |
| --- | --- | --- |
| B-1: the status bar cuts the ring off with large targets | The ring is at the button's edge and the fill becomes smaller, as the reviewer preferred | `theFocusRingLeavesAGapToTheFill`, with and without large targets and high contrast |
| N-1: no handoff | This document | |
| N-2: 1 px over "Back to photo" in high contrast | Solved by the same change | the same test: the ring has the button's rectangle |
| N-3: the dot is measured from the items' colours | Not changed. The pull request now says so | |
| N-4: the new check in `theme_tests` passes on the base | It guards the palettes. Two fault runs show that it can fail | `themes_fault_ringonfill`, `themes_fault_accentdot` |
| N-5: conflict with `main` | Merged. Only the include lines in `CMakeLists.txt` conflicted, and both are kept | |
| N-6: places outside the grant | Not changed, the lead adds a row | |

## Measured ratios

Calculated from the palette catalog, over all 40 families. The run measures the drawn ring.

| | Light, lowest | Dark, lowest |
| --- | --- | --- |
| Ring against the surface | 12.99 | 13.19 |
| Ring against the background | 12.09 | 15.79 |
| Ring on the primary fill, as before | 1.48 | 1.24 |
| Ring on the danger fill, as before | 1.66 | 1.46 |
| Dot, now | 3.73 | 7.27 |
| Dot, before | 1.47 | 7.06 |

The delete confirmation with the danger button focused:

| Family | Mode | Ring against the dialog | Ring on the danger fill, as before |
| --- | --- | --- | --- |
| slate-ice | light | 12.99 | 1.66 |
| slate-ice | dark | 13.19 | 1.51 |
| olive | light | 14.37 | 1.84 |
| olive | dark | 13.73 | 1.52 |
| amber | light | 15.02 | 1.92 |
| amber | dark | 14.04 | 1.51 |

The ratios in this table are calculated too. The pictures and the measured ratios come from the run `contrast_ui_fault_shots`.

## Tests

`contrast_ui` (new, one window):

- `theFocusRingLeavesAGapToTheFill`: seven buttons (delete confirmation, status bar, and icon-only ones: danger, primary, title bar close under the pointer, quiet, selected), each with and without high contrast and large targets. The ring has the button's rectangle, nothing cuts it off, the gap is there, and the button, its icon and its text stay where they were.
- `theRingsAndTheDotAreSeenInEveryPalette`: one pass over all 80 palettes. For the same buttons, the drawn line against the pixels on both sides of it, at least 3:1. The dot against the dialog's background, on a row and on a switch. It reports every miss, with the button and the palette.
- `everySelectedItemHasAPrimaryMark`: grid item, folder, favourite, view button, button that stays on, type chip, palette card, filmstrip photo, each in three families, light and dark. It reports every miss too.

In its first run, in batch 20, the program passed its limit of 240 s: it went through the 80 palettes once for each button, and a change of palette is what takes the time. Lesson: change the palette in the outer loop and look at everything in it. To have all buttons on screen in that pass, the delete confirmation is opened without its dimmed background. The pictures show it with that background.

`themes` has a new function for the three colour pairs over all 80 palettes.

Actual output, with the fail-before evidence: to follow from the runs.

| Broken copy | What is broken | Expected to fail |
| --- | --- | --- |
| `base` | the three files as on `main` | `theFocusRingLeavesAGapToTheFill` and the pass over the palettes (rings and dot) |
| `onfill`, `nogap` | no inset; no gap | `theFocusRingLeavesAGapToTheFill` and the pass over the palettes |
| `outside` | the ring outside the button, as in the first version | `theFocusRingLeavesAGapToTheFill` |
| `moves` | the text moves with the focus | `theFocusRingLeavesAGapToTheFill` |
| `nocaption` | no gap on the title bar's close button | the same two, for that button |
| `marks` | no marks on selected items | `everySelectedItemHasAPrimaryMark` |

## Grant check

`git diff --name-only origin/main...claude/contrast-after-e6`: `CMakeLists.txt` (one line), `cmake/ContrastUiTests.cmake`, `docs/WORK-QUEUE.yaml` (own row), `docs/handoff/CONTRAST-AFTER-E6-HANDOFF.md`, `tests/contrast_ui_tests.cpp`, `tests/theme_tests.cpp`, `ui/SettingRow.qml`, `ui/UiButton.qml`, `ui/UiSwitch.qml`. All are in the row's grant.

## Decisions taken

| Decision | Alternatives |
| --- | --- |
| The fill becomes smaller (the lead's decision after the review) | A ring outside the button, which the status bar cuts off; a taller status bar, which moves the layout |
| The fill changes at once, without an animation | An animated inset: the focus should be seen at once |
| The title bar's close button gets the gap too, but only while it has the focus | Leaving the ring on the red fill, with as little as 1.46:1 |
| The dot takes the existing primary colour | A new token for one dot |
| The row's acceptance now says that the ring stands outside the fill, not outside the button | |

## Left out

- **The filter pin.** `ui/PhotoGrid.qml` is being changed on another branch. Its marker, and its row in `everySelectedItemHasAPrimaryMark`, come after that.
- A grid item that is selected and has the keyboard cursor shows the focus ring instead of the primary one. That is as before, and the test doesn't cover it.

## Unverified

- Everything that needs a run, on Linux and Windows.
- A real screen at 125 % and 150 %, where the gap of 2 px falls between pixels.

## Notes for the history

The message of `fbccc93d` says that nothing in the app sets the favourites' current folder. That is wrong: `app/main.cpp` does. `7ea52d8b` has the subject of a test change but only adds the pull request's number to the queue row.

## Open questions for the lead

None.
