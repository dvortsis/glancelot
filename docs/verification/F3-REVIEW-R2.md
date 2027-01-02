# F3 review, round 2: the fixes only

**Verdict: APPROVED,** by reading. It counts once the head has been compiled, the rows under "Runs" are as listed there, and the pictures of the queued run have been looked at. When this was written, every log of this head was still empty.

| | |
| --- | --- |
| Pull request | 24, `claude/f3-gps-handoff` |
| Reviewed | the commits `60932f9c`, `3c7eb2e5`, `fbb57f28`, `2a32bede`; head `2a32bedea55d4dce467f26613f042c389bdc648f` |
| Before | `0add5973`, `docs/verification/F3-REVIEW.md` on `claude/review-f3` (B1, notes 1 to 6) |
| Method | Read only, by a fresh reviewer. Nothing was built or run. Sizes are worked out from the code and the widths in the font files, not measured |
| Conflicts | None in a trial merge with the newest `lead/integrate-27`, nor with `claude/small-jan2` at `cf67543d` |

## Blocking

Nothing.

## The points of the first review

**B1 is solved.** Everything below "Overview" and "All details" scrolls as one page. At 200 percent in 540x360, with the panel 320 px wide:

| | Panel | Page | A button |
| --- | --- | --- | --- |
| Filmstrip hidden, as in the test | 264 | about 143 | 42 |
| Filmstrip shown, as the app starts for a new person | 172 | about 51 | 42 |

- **Tab, and a screen reader's focus.** `focused` follows the item that has the focus and each move of the layout, and `revealFocus` runs after the focus has settled. Any reason but the mouse brings the control into sight, so also the focus that a screen reader gives.
- **Wheel.** The page takes it only where there is more than fits. Over the list of tags the list scrolls first and the page after it.
- **Keys.** The page is a stop for the Tab key only while it overflows, and takes the arrows, Page up, Page down, Home and End only while it has the focus itself. A key with Ctrl, Alt or Shift, and each key in the search field or on a button, goes where it went before.
- **The test can fail for this.** `hiddenBy()` compares with the window and with each item around the button that cuts it off. It has the photo with an exposure, 540x360 and right to left, and goes there by Tab, by given focus and by wheel. The fault patch puts back the panel of `dc618a1b`.

**Where everything fits,** the page doesn't scroll and takes no wheel, press or drag, and the content is as high as the page. Clicks and selecting text in the search field go on as before. The Tab order is the same.

**No scrolling by a click.** A control that got the focus by the mouse is left where it is. The focus that comes back when the question closes does bring the button into sight, which is right.

**In a comparison** the line about the photo is now part of the page. "All details" has its own copy above the list. `metadataAbout` is the one in the overview, which is what both tests look for.

| Note | Result |
| --- | --- |
| 1, https | Right. `openAddress()` refuses another scheme, an address without a host and an invalid one before anything is opened. The three addresses of the About page are https |
| 2, reset | Right. A reset of a section, a reset of everything and an import all end in `configurationReloaded`, and there a waiting agreement is dropped and the file read again. A waiting wish to be asked again stays. The file's lock works within one process on both systems, so the test does make the write wait |
| 3, double-click | Right. Only the same coordinates within the system's double-click time are ignored |
| 4, faults | Right. `faults2` and `faults3` take the single protections away, and `aResetTakesNearestAway` first checks that the key is there |
| 5, right to left | Right, and the clipboard has nothing added |
| 6, `copyGps()` | Gone, and nothing calls it any more. Nothing else left the shared header |

No fixed sleep and no deadline under 10 seconds. No compile error was found by reading. The four patches apply to this head.

## Not blocking

1. **The case with the filmstrip has no test and no picture.** The test turns the filmstrip off, but it is shown by default. At 540x360 and 200 percent the button then has only about 9 px to spare, by reckoning. This doesn't block: on the base the button ended at 217 or 252 in a panel of 172, so it was out of sight, and now it can be reached. One more row in `nothingIsCutOff` with the filmstrip on would hold that. With the folder panel open as well, the information panel is 260 px wide, its two view buttons stand below each other, and about 5 px are left for the page: nothing of the overview can be seen. That is three panels in the smallest window, and it was no better before this packet. If it is to work, the view buttons have to scroll too.
2. **Some windows scroll now at 100 percent,** because the list of tags keeps 144 px, where it shrank to nothing before. At 560x400 that is a gain. In the window as it first opens, 1180x780 with the filmstrip, content and room are nearly equal (about 483 of 488 px), so one more line, such as the one about a read-only drive, makes the page scroll around a list that scrolls itself. Look at it once in a picture. If it looks restless, a smaller least height while the text is at 100 percent settles it.
3. No test shows that a click doesn't scroll. One that clicks a button which is half in sight, and compares `contentY` and the clipboard, would.
4. The comment in `cmake/TestLabels.cmake:169` still names `copyGps`.

## Runs that must be seen

**Green,** `f3-2a32bede-plain.log` and the plain part of `win-f3`: every test in the list. Above all `map_link_ui` with all eight rows of `nothingIsCutOff`, `theKeysScrollTheOverview`, `thePanelsOwnWindowInAComparison`, `theOpenerTakesOnlyHttps`, `aDoubleClickOpensOneTab`, `aResetEndsTheAgreementThatWaits` and `theTwoNumbersKeepTheirOrder`; and `metadata_inspector_ui`, `info_pane_ui`, `capability_ui`, `compare_panes_ui`, `about_page_ui`, `dialog_frame_ui`, `metadata`, `metadata_inspector`, `contract_headers`, `persisted_format`, `portable_settings`, `translation_coverage_ui`, `literal_text_ui`, `input_ui`.

**Red,** `faults`:

- `map_link_ui`: in `aPosition` "north and east", "south and west", "CR3", "RAF", "on the equator", "zero" and "zero, south and west"; `nothingOpensBeforeTheAnswer`, `theAnswerIsAboutThePhotoThatWasAsked`, `aBrowserThatDoesNotOpen`, `anotherWindowChangesTheAnswer`, `theAnswerStaysOnThisComputer`, `copyingSendsNothing`, `withoutAPositionItSaysWhy` (three rows), `whileTheDetailsAreRead`, `aPhotoWhoseDetailsAreNotRead`, `theMenuHasItForAPhotoWithAPosition`, `inTheGridNoPhotoIsMeant`, `thePanel`, `thePanelsOwnWindowInAComparison`, `theSwitch`, and the five rows of `nothingIsCutOff` with 200 percent
- `persisted_format`: `everySettingIsInTheFile`, `thePreferencesAreRead`, `aResetTakesNearestAway`; `compare_panes_ui`: `everyCommandHasItsPlace`; `translation_coverage_ui`
- Everything else in `map_link_ui` is green there: the other seven rows of `aPosition`, the three rows of `nothingIsCutOff` with 100 percent, `theOpenerTakesOnlyHttps`, `aDoubleClickOpensOneTab`, `aResetEndsTheAgreementThatWaits`, `theTwoNumbersKeepTheirOrder`, `theKeysScrollTheOverview`

**Red,** `faults2`, all in `map_link_ui`:

- B1: `nothingIsCutOff` "560x400-200", "540x360-200", "560x400-200-rtl", "540x360-200-rtl", each because a button is outside the window or cut off; `theKeysScrollTheOverview`; `thePanelsOwnWindowInAComparison`
- `whileTheDetailsAreRead`, `aPhotoWhoseDetailsAreNotRead`; `theSwitch` at its last line; `theOpenerTakesOnlyHttps`, `aResetEndsTheAgreementThatWaits`, `aDoubleClickOpensOneTab`, `theTwoNumbersKeepTheirOrder`
- Everything else is green there, also the other four rows of `nothingIsCutOff`. "540x360-100" has about 34 px to spare by reckoning

**Red,** `faults3`: `persisted_format` `aResetTakesNearestAway`, at its last line; `map_link_ui` `theSwitch`, at the line with the reset. Nothing else.

The three lists hold for Linux and for the same three parts of `win-f3`. A red row that isn't listed needs an explanation before the verdict counts.

## Pictures that the lead must look at

From `f3-2a32bede-shots.log`:

| Picture | What to look for |
| --- | --- |
| `2-panel-show-on-map-540x360-200-*`, `2-panel-copy-540x360-200-*` | The whole button with its focus ring is inside the page, in light, dark and right to left |
| `2-panel-page-focus-*` | The ring around the page doesn't touch the view buttons, and the bar stands beside the page, on the left side in right to left |
| `2-panel-top-*`, `2-panel-end-*` | No icon is drawn over the header or the view buttons. The list shows about two tags at the end |
| `1-panel-1180x780-100-*` | No bar; it looks as before |
| `3-zero-*`, `3-no-tag-*` | The reason is readable; "No tags match filter" and its button stand in the middle of the free room |
| `4-question-540x360-200-*` | Both buttons are in sight; in right to left the latitude stands first |
| `5-own-window-360x400-200-copy`, `5-own-window-360x280-200` | The button is whole at 360x400. At 360x280 the page is lower than a button (about 35 px for 42), so look whether a person can still find it |
| `6-setting-*` | The switch, and the line that it couldn't be saved |

Worth adding to `shots.patch` if that run hasn't started, but no condition: the panel with the filmstrip on, at 1180x780 with 100 percent and at 540x360 with 200 percent (notes 1 and 2).

## Unverified

Every run and every picture, a real browser, a screen reader, a touch screen, and the exact pixels.
