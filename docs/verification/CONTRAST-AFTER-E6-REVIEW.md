# CONTRAST-AFTER-E6 review: PR 143

**Verdict: CHANGES REQUIRED** at `ee5bdeb42fc928537f23eabf4c1635fcfeb03b9c`. One blocking finding: with large targets, the status bar cuts off the top and bottom of the new focus ring.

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
