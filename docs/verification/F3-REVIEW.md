# F3 review: a photo's location on a map, on request

| | |
| --- | --- |
| Pull request | 24, `claude/f3-gps-handoff` |
| Reviewed | `git diff 5952c9a4 0add5973` (code `dc618a1b`), base `lead/integrate-27` |
| Method | Read only, by a fresh reviewer. Nothing was built or run |
| Compiled | Not yet: no finished log for this head when the review ended |
| Verdict | **CHANGES REQUIRED** (B1) |

## Blocking

### B1. With large text in a small window the two buttons lie below the panel, and the test doesn't notice

`ui/MetadataHud.qml:171-271` (the overview card), `tests/map_link_ui_tests.cpp:322-338`.

The card of the overview has a fixed height and nothing in the panel's column scrolls it. The position now takes two lines at 200 percent, and the buttons stand below each other. Worked out from the code and the metrics of the fonts (line height 1.3), for a panel of 320 px:

| Window, 200 percent | Panel's height | "Show on map" | "Copy coordinates" |
| --- | --- | --- | --- |
| 560x400, photo without exposure (the test's) | 304 | 247 to 289 | 293 to 335 |
| 560x400, photo with exposure | 304 | 282 to 324 | 328 to 370 |
| 540x360 (the smallest window), photo with exposure | 264 | 282 to 324 | 328 to 370 |

- What lies below the panel is under the status bar or outside the window. The mouse can't reach it, and Tab gives the focus to a button that nobody sees. With the filmstrip shown there is less room still.
- On the base the one row with "Copy GPS" ended at about 217, or 252 with exposure, so it was in view in all three cases. This is new with this packet. E6-PART2's acceptance asks for 540x360 and 200 percent without clipped controls.
- Both actions can still be reached through the command list, and "Show on map" through the photo's menu too. But the panel is where a person finds them.
- `nothingIsCutOff` has the rows 560x400 at 200 percent, but `cutOff()` looks at each text in its own item and at the left and right edge only. So the rows pass while a button is outside the panel.

Wanted: both buttons can be reached and seen in the smallest window at 200 percent, for example by letting the overview scroll and follow the focus. The test needs a photo with exposure, the size 540x360, and a check that each button, once scrolled to or focused, lies inside the panel. That check must fail on `dc618a1b`.

## Not blocking

1. `src/app/open_address.hpp:13`: the shared way to open an address does **not** enforce https. It only holds because today's callers pass constants. Please take it along with B1: one line, `if (url.scheme() != "https") return false;`, with one row in a test.
2. `src/app/map_link.cpp:49`: if the settings file is busy, the agreement waits for up to four seconds. "Reset viewing" in that time removes the key, `refresh()` returns early because of the waiting write, and the write then puts the agreement back, although the reset promised that the app asks again. `canvas_backdrop.hpp:31` cancels its waiting write on `configurationReloaded`; do the same here.
3. `ui/MapFlow.qml:41`: once agreed, a double-click on "Show on map" counts as two presses and opens two tabs. Ignoring the second one is enough.
4. The fault run takes back too much at once, so three protections aren't proven by it:
   - `whileTheDetailsAreRead` and `aPhotoWhoseDetailsAreNotRead` stop at `routeBlockedReason`, and the change in `Main.qml` alone does that. So they don't show that they notice the change of `problem` in `MapFlow.qml`, as the handoff says. The position of the photo before isn't at risk: `cancel()` in `viewer_controller.cpp` empties the details at each step, and the comparison of the paths is a second guard.
   - `theSwitch` stops at the reset, before the part about a switch that can't be saved.
   - `aResetTakesNearestAway` in `persisted_format` can't fail, because the same patch takes the key out of the file it reads.

   Two more small fault runs settle it: one with only the change of `problem` in `MapFlow.qml` (both checks gone, as in the patch now), and one with only the resets taken back and the file left as it is. The rollback in `MapLink::saved()` can go with the first.
5. In a right-to-left language "48.858370, 2.294481" inside a sentence is shown with the two numbers swapped. No such translation ships. Isolating the coordinates in the question and the notice (U+2066, U+2069, not in the clipboard) avoids it.
6. `MetadataModel::copyGps()` has no caller in the app any more, only tests.

## Looked at and found right

- **Nothing leaves without a press and a first yes.** Every path goes through `MapFlow.show()`, which reads the stored answer again first. An unreadable settings file, or a value that isn't `true`, means that it asks. Cancel has the focus, and Escape, Cancel and Close store nothing. The question names website, photo and coordinates.
- **What the address holds.** A fixed https address and two numbers with a point and six digits, in every language, with the sign of S and W. Limits come from the parser and again from `problem()`. No text of the file gets in.
- **Which photo.** The path of the details must be that of the open photo, and the details must have been read. A change of photo while the question is open empties the coordinates and closes it. The controller also empties the details at each step. In a comparison the commands are off, and the panel's own window names the photo that it is about.
- **Photos only online** have no details, and nothing here starts a read.
- **The About page** uses the same opener with the same guard for programs that are opened, and its addresses are unchanged.
- **Settings.** The key isn't exported or imported, and both resets remove it.
- **Key repeat.** Neither command repeats with a held key.
- **Scope of the diff.** The files outside the packet's own are named in the handoff and needed. It merges with `claude/keys` without a conflict.
- **Compile errors.** None found by reading.

## Runs that must be seen before an approval counts

They must be on the fixed head, since B1 changes code.

- `plain`, Linux and Windows: every test of the list green, above all `map_link_ui`, `about_page_ui`, `metadata_inspector_ui`, `info_pane_ui`, `persisted_format`, `portable_settings`, `compare_panes_ui`, `command_routing`, `translation_coverage_ui` and `literal_text_ui`.
- `faults`, red in `map_link_ui`:
  - `aPosition`: "north and east", "south and west", "CR3", "RAF", "on the equator", "zero", "zero, south and west"
  - `nothingOpensBeforeTheAnswer`, `theAnswerIsAboutThePhotoThatWasAsked`, `aBrowserThatDoesNotOpen`, `anotherWindowChangesTheAnswer`, `theAnswerStaysOnThisComputer`, `copyingSendsNothing`
  - `withoutAPositionItSaysWhy` (three rows), `whileTheDetailsAreRead`, `aPhotoWhoseDetailsAreNotRead`, `theMenuHasItForAPhotoWithAPosition`, `inTheGridNoPhotoIsMeant`
  - `thePanel`, `thePanelsOwnWindowInAComparison`, `theSwitch`
  - `nothingIsCutOff`: the three rows with 200 percent
- `faults`, red elsewhere: `persisted_format` (`everySettingIsInTheFile`, `thePreferencesAreRead`), `compare_panes_ui` (`everyCommandHasItsPlace`), `translation_coverage_ui`.
- `faults`, green: the other seven rows of `aPosition`, and `nothingIsCutOff` at 100 percent.
- New fault runs (note 4): with only the two checks in `problem` gone, `whileTheDetailsAreRead` and `aPhotoWhoseDetailsAreNotRead` red; with only the rollback gone, `theSwitch` red at its last line; with only the resets gone, `aResetTakesNearestAway` and `theSwitch` red.
- New: the check of B1, red without its fix.

The runs that wait for `0add5973` only count as a compile check. A green `nothingIsCutOff` there says nothing against B1.

## Pictures to look at

None exist. Before it counts: the overview with a position at 1180x780 and 100 percent, and at 560x400 and 540x360 with 200 percent, light, dark and right to left; the text for 0, 0; the question at 100 and at 200 percent in the small window; the panel's own window during a comparison; the switch in Settings with and without "couldn't be saved".

## Unverified

A real browser on both systems, a screen reader, and the exact pixels in B1, which are worked out and not measured.
