# CONTRAST-AFTER-E6 review: PR 143

**Verdict: APPROVED** at `3d4eeefe5f4ff2c26ac6a263fb08737e2d2709d5` (round 2), from reading. Nothing has been compiled or run yet, so the targeted runs, the three pictures and the fail-before output are still needed. **The row stays open** for the filter pin, which isn't in this pull request.

## Round 2: the fix

- **Reviewed:** `git diff f974a925e5606b0fd89ca431290871baf3b5a61b 3d4eeefe5f4ff2c26ac6a263fb08737e2d2709d5`, and the merge of `main` before it. Only the include lines in `CMakeLists.txt` were joined by hand, and all are kept.
- **How:** by reading, together with the Qt 6.8.3 source for when a button counts as focused by the keyboard. I built and ran nothing.

| Round 1 | Now |
| --- | --- |
| **B-1** the status bar cuts the ring off | Fixed. The ring is the button's own border again, so nothing around it can cut it. The fill is an item of its own and becomes smaller by the ring and 2 px |
| **N-1** no handoff | Added, with the ratios for three families. The pictures are still to come |
| **N-2** overlap in high contrast | Gone with the same change |
| **N-3** how the dot is measured | The pull request and the handoff now say it |
| **N-5** conflict with `main` | Solved |

| Question | Result |
| --- | --- |
| A mouse click that gives the focus | Nothing changes. Qt gives the focus with the mouse as its reason, so there is no ring and the fill keeps its size |
| A click on a button that has the keyboard's focus | If the ring goes, the fill grows back in the same step, without an animation. The button, its icon and its text stay where they are |
| Ring for the keyboard only | Yes, as before. It also shows when a dialog gives its first button the focus, which was so before |
| Ring against the surface around it | Measured right: the line against the pixel outside the button and the one in the gap, in all 80 palettes |
| Small icon buttons | The fill is 24 px, 22 in high contrast. The icon is 16 |
| Large targets | The fill is 36 px, 34 in high contrast |
| The 48 px bar | The ring has the button's rectangle, so 2 px of room are enough |
| Close in the title bar | Its red fill gets the gap only while it has the keyboard's focus. Without it, the button is drawn as before, which the tests in `grid_ui` check |
| Hover and pressed | They cover exactly the fill, at both sizes |
| Large text | The text fits the smaller fill at the sizes that the settings offer. At 200 %, which only the settings file allows, the line is already taller than the button, and the ends of letters can reach the gap |

**PR 147** (`takesEveryKey` in the Enter handlers of the same file) joins without a conflict. I read the joined file: both changes are whole, and neither touches the other's lines.

**Tests:** seven buttons, with and without high contrast and large targets. They compare the ring with the button, the gap with the fill, and the button and its text before and after the focus. A ring outside, a ring on the fill and text that moves would each fail.

**For the batch's fresh reviewer.** These lines of `ui/UiButton.qml` are more than mechanical:

- 26-27: when the fill stands apart, and by how much
- 80-95: the background becomes transparent and the new item draws the fill
- 96-102: hover and pressed follow the new item

**No new findings.** N-6 of round 1 stays for a later packet.

## Round 1

**Verdict of round 1: CHANGES REQUIRED** at `ee5bdeb42fc928537f23eabf4c1635fcfeb03b9c`. One blocking finding: with large targets, the status bar cuts off the top and bottom of the new focus ring.

**The filter pin isn't in this pull request.** The row's outcome and acceptance ask for its marker. The author left it out because `ui/PhotoGrid.qml` is being changed elsewhere (PR 134), and the queue row says so. That is a fair reason and doesn't block the code, but merging this can't close the row.

- **Reviewed:** `git diff d3abeefe07cc42a3851c252973946f5dd9123d32 ee5bdeb42fc928537f23eabf4c1635fcfeb03b9c`, 8 files.
- **How:** by reading, and with a small script that calculates contrast from the palette catalog. I built and ran nothing. The packet's own test runs are still waiting, so there is no output to check.

## Blocking

**B-1. With large targets, the ring of Open in the status bar has no top and no bottom.**

| | Normal | Large targets | Large targets, high contrast |
| --- | --- | --- | --- |
| Height of the status bar (`ui/Main.qml:275`, `src/app/layout_defaults.hpp:11`) | 48 | 48 | 48 |
| Height of the button (`ui/Theme.qml:56`) | 32 | 44 | 44 |
| Room above and below it (`ui/Main.qml:2310`) | 8 | 2 | 2 |
| Room that the ring needs (`ui/UiButton.qml:95`) | 4 | 4 | 5 |

- The status bar doesn't grow with large targets. `Theme.barHeight` does, but only the grid's header uses it.
- The bar's `ScrollView` clips (`ui/Main.qml:2300`). The gap of 2 px uses up all the room, so the horizontal lines lie completely outside. Two vertical lines at the sides are left.
- Before this packet the ring was inside the button and was whole. So this is a step back for people who turn on large targets.
- The packet's own test should fail here: `theFocusRingStandsOutsideAFilledButton`, row "primary, in the status bar", with large targets, at `tests/contrast_ui_tests.cpp:183`.

Two ways to fix it:

- **In `UiButton.qml` (my preference):** while a filled button has the focus, draw the ring at the button's own edge and make the fill smaller by the ring and the gap. The ring still stands outside the fill with a gap, needs no room around the button, and can't be clipped or touch a neighbour anywhere. The test's measure of "outside" then has to compare the ring with the fill instead of with the button.
- **In `Main.qml`:** let the bar grow with large targets. That file isn't in the grant, and the change moves the layout, so it needs the lead.

## Notes, not blocking

- **N-1. The handoff is missing.** The branch has no `docs/handoff/CONTRAST-AFTER-E6-HANDOFF.md`. The acceptance asks it to show the delete confirmation in three theme families with the measured ratio. It is needed before the merge, with the fail-before output.
- **N-2. In high contrast the ring touches the neighbour.** The status bar leaves 4 px between buttons and the ring needs 5, so it overlaps "Back to photo" by 1 px. The first fix above solves this too.
- **N-3. The dot is measured from the items' colours, not from the picture.** The comparison is with the dialog's background, which is what lies behind the dot, so the result is right. The pull request says that both are measured in the real window; only the ring is measured in pixels.
- **N-4. The new check in `theme_tests` can't fail on the base,** because no colour in the catalog changed. It guards the palettes from now on. The proof for this packet is in `contrast_ui`.
- **N-5. `CMakeLists.txt` conflicts with `main`** and with PR 142, in the list of includes. Keep every line.
- **N-6. The same weakness in places outside the grant,** for a later packet:
  - The chosen tab in the Displays dialog is filled with the primary colour and has its ring on that fill (`ui/MonitorSettings.qml:59`). Only the ring's outer side can be seen well.
  - The accent is the colour of text and of an icon in `ui/SettingsDialog.qml:964` (the message after an import, export or reset) and `ui/MetadataHud.qml:143` and `:243`. On a light surface it has 1.47:1 to 2.77:1, and text needs 4.5:1. The message in the settings is the one that matters most.

## What I checked

Contrast, calculated from all 40 families:

| | Light, lowest | Dark, lowest |
| --- | --- | --- |
| Ring against the surface | 12.99 | 13.19 |
| Ring against the background | 12.09 | 15.79 |
| Ring on the primary fill, as before | 1.48 | 1.24 |
| Ring on the danger fill, as before | 1.66 | 1.46 |
| Dot, now primary, against the surface | 3.73 | 7.27 |
| Dot, before, accent | 1.47 | 7.06 |

These match the numbers in the pull request.

- **Hover and pressed:** they change only the fill. The ring stands on what is around the button, so its contrast stays the same.
- **Dialogs:** the footer leaves at least 12 px around the buttons and 8 px between them, and nothing there clips. The ring fits, also with large targets and in high contrast.
- **High contrast:** the ring is 3 px wide there, and its offset and corner radius follow from that.
- **Large text:** the buttons' height doesn't depend on it, so the ring's room is the same.
- **Character of the palettes:** no colour in the catalog and no token changed. Only the dot changes its colour, and it now matches the switch beside it. In high contrast the two colours were already the same.
- **The ring test** reads the drawn line and the pixels on both sides of it in all 80 palettes, so it would fail for a ring on the fill.
- **The test of selected items** compares a selected item with one that isn't, and looks for the mark in the picture. It can fail for the reason it names.
- **Test rules:** no fixed sleeps, deadlines of 10 s.
- **Files:** all inside the grant. `pr_guard.py` reports no error.

I found no compile error by reading.

## Unverified

- Everything that needs a run: `contrast_ui`, `themes`, `dialog_frame_ui` and `grid_ui`, on Linux and Windows.
- B-1 is calculated from the code, not seen on a screen.
