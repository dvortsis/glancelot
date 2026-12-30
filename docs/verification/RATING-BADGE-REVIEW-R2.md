# RATING-BADGE review, fix round, second reviewer: PR 122

**Verdict: APPROVED** at `be484383e55a825791be7c4a8db9ca478ea8a8ad`. R2B-1 is fixed. The three notes that don't block stay open for `E6-PART2`.

## Confirmation of the fix

- **Reviewed:** `git diff 48127c2035e8963fdb5b09824fd615cd0f9d84bd ddae1f6c86ebb67a521873c7c4b96e421f144040 -- ui tests`. After `ddae1f6c` only the handoff changed. By reading; I ran only `pr_guard.py`, which reports 0 errors.
- **The fix:** `clears` takes the room beside the rating from the badge's width and margin, as proposed. Left to right the value is the same as before; right to left it is the mirror image.
- **The test:** `theBadgeFitsEveryTile` also runs right to left in the two narrow windows, with grid sizes 0 to 2 and 100, 150, 175 and 200 % text. It measures the room on the side where the mark is, checks which corner "Viewing" is in, and restores the direction. These rows include the cases of R2B-1 at 100 and 150 %. The 125 % case isn't among them; it is the same comparison.
- **Linux log at `ddae1f6c`:** 7 of 7 programs passed, `rating_badge_ui` in 17.74 s, `input_ui` and `folder_grid` among them.
- **Linux log with only the QML line taken back:** fails as it should, at the first case of R2B-1:

```text
FAIL!  : RatingBadgeUiTests::theBadgeFitsEveryTile() 'whole == fits(said->implicitWidth(), said->implicitHeight())' returned FALSE. (tile 1 of size 1, window 540 x 360, text 100 %, high contrast 0, right to left: the word "Viewing" is missing)
Totals: 6 passed, 1 failed, 0 skipped, 0 blacklisted, 16166ms
```

  The test stops there, so no log shows a mark on top of the rating right to left. The check for it is the one that caught such overlaps left to right at `11f73842`.
- **Still unverified:** Windows with the fixed code, which the full gate must cover, and the last section below except R2B-1.

## Test fix in integration batch 17

**APPROVED:** `git diff e2a2b5fc 96c8ea1f`, which changes only `tests/rating_badge_ui_tests.cpp`. By reading; I ran nothing.

- **The cause is right.** The test's photos exist only in the grid's made-up listing, so the viewer sees an empty folder and has no photo. With STEP-WITHOUT-LISTING it lists a folder that had just changed once more after 3.2 s (`kOrderSettleMs`). For an unchanged folder it says nothing, but only if it has a photo in it (`snapshot().row >= 0` in `takeFreshOrder`). Here it has none, so it reports `stateChanged`, and `followViewer` sets the grid's current photo to an empty path. The red logs agree: "current 0, preview status 1", at the second and fourth tile of the same window size. It fails only if the report falls between setting the mark and the check, which is why one of two runs alone passed.
- **The test proves as much as before.** It checks sizes and places. `disconnect` cuts only the viewer's state from the grid model: its sort, its folder and its current photo, none of which changes from there in this test. The QML still follows the viewer's text size and contrast. Only this one case is affected, and its `QVERIFY` fails if the wiring is ever built differently. The shipped wiring keeps its own tests. The new message only describes a failed wait.
- **It can't happen to a person.** In the app, `followViewer` is the only code that sets the grid's current photo, always from the viewer's own path, and every change of that path is followed by `stateChanged`. Listing the folder again doesn't clear the path of an open photo. So the mark and the viewer's photo differ only while one report is being handled.
- **Runs at `96c8ea1f`:** alone, 3 of 3 passed on Linux (16.4 to 17.3 s). The run beside other tests had not finished when I wrote this. Windows is left to the full gate.

---

# First pass: `f1e1e656`, CHANGES REQUIRED

**Verdict: CHANGES REQUIRED** at `f1e1e65637ca9f8addc8b5d1b8c80cf40d1b8abd`, for one finding: in a right-to-left layout, "Viewing" and "No preview" are placed against the wrong side of the rating. Left to right I found nothing blocking.

- **Reviewed:** `git diff 87debc08d7416e26f888ff8afa09a461ade14852 48127c2035e8963fdb5b09824fd615cd0f9d84bd`. After `48127c20` only the handoff changed.
- **Reviewer:** fresh context, no part in the packet or in the first review.
- **How:** by reading the code and the Linux logs at `11f73842` and `48127c20`. I built and ran nothing. The pixel figures below come from a small calculation outside the repository: the placement rules, the grid's tile sizes and the character widths of the bundled fonts. It agrees with the sizes in the logs and in round 1 to within about 1 px. None of them was seen on a running program.

## Must be fixed

### R2B-1. Right to left, a mark covers the rating, or "Viewing" disappears although it fits

`ui/PhotoGrid.qml:1223`, in `ratingSlot.clears`: `Theme.gapXs + markWidth + Theme.gapXxs <= item.badge.x`.

`ui/Main.qml:19-21` (and `ui/DetachedPaneHost.qml:23-25`) mirror all anchors when the layout direction is right to left. The rating then sits at the left of the photo and the marks at the bottom right. `badge.x` isn't mirrored: it is now 4 px plus the link badge, and no longer the room beside the rating. So the check is wrong in both directions.

| Case, right to left | Now | Left to right, same tile |
| --- | --- | --- |
| Text 100 %, window 540 x 360, grid size 1, the current photo is a rated link (photo area 105 x 60) | no "Viewing" and no eye | the word |
| Text 150 %, window 540 x 440, grid size 0, the current photo is a link rated 1 (79 x 44) | the eye covers about 3 x 6 px of the rating | no eye |
| The same tile with a failed preview | the warning sign covers about 7 x 10 px of the rating | no sign |
| Text 125 %, the same window and size, failed preview (79 x 48) | the warning sign covers about 4 x 2 px | no sign |
| Text 150 %, window 540 x 360, grid size 2, the current photo is rated and not a link (148 x 53) | the eye | the word |

- **Severity:** medium. It happens at text sizes that Settings offers. It needs a right-to-left layout, and the app has no such translation yet; but `docs/SUPPORTED-CAPABILITIES.md` lists right-to-left mirroring, and the brief for this review names it. At `87debc08`, "Viewing" already used `mark.x` in the same way; the fix extends that to "No preview". Before the packet, "Viewing" always showed its word.
- **Fix:** measure the room from the badge's own margin, which has no direction: `preview.width - item.badge.width - item.badge.anchors.rightMargin` in place of `item.badge.x`. In the calculation, right to left then gives the mirror image of left to right in all 210,600 cases, and no mark touches the rating.
- **Test:** `theBadgeFitsEveryTile` never runs right to left. It needs some of its sizes in that direction, with a guard that restores the direction. Its own `fits` (`tests/rating_badge_ui_tests.cpp`, `4 + width + 2 <= mark->x()`) makes the same assumption, so it must use the mirrored distance. The new rows must fail on `48127c20`.

## Not blocking

- **R2B-2. A photo can lose its visible rating at 150 % text too**, not only from 175 % as R2-1 of the first review says. By calculation it takes a link in a photo area 96 to about 101 px wide and at most 51 px high. The main window at its full width doesn't get there; a grid beside other panes or in its own window can. The tile's tooltip (`ui/PhotoGrid.qml:1087`) doesn't mention the rating, so only a screen reader still gets it. For `E6-PART2`: drop the word "Link" first, or add the rating to the tooltip.
- **R2B-3. "Viewing" lies over "No preview"** when the current photo's preview failed: both use the bottom left corner. This was so before the packet. The test puts a tile in exactly this state and doesn't compare the two. The text in the middle of the tile still says it. For `E6-PART2`.
- **R2B-4. The file type and the link badge can overlap each other** on narrow tiles from 125 % text: by calculation up to about 127 px wide for JPG at 200 %, and wider for longer types. This was so before the packet, and the rating doesn't make it worse. For `E6-PART2`, with R2-2.

## What I checked

| Question | Result |
| --- | --- |
| The rating leaves the photo or covers another badge, left to right | Never. The three places follow from the sizes alone, and each requires the badge to fit. Same result in the calculation, 100 to 200 % text, JPG, DNG and WEBP |
| Narrow, wide and tiny photos | All badges sit on the tile's photo area, not on the drawn picture, so the picture's shape changes nothing |
| Ratings outside -1 to 5, or unknown | No badge and nothing in the name (`stars`); tested with 6, 7, -2 and 100 |
| Accessible name | Has the rating also where the badge isn't drawn; the test checks that on every tile |
| Binding loops | None. The place depends on the badges' sizes, never on their visibility. The test fails on any QML warning from the two files |
| Work while scrolling | None on a GPU: `inView` runs under the software renderer only |
| Cost per tile | A few bindings more on every tile, no new items and no new text to measure. The placement check for "No preview" runs only after a failure. Not measured |
| The changed tests can fail | Yes: 30 of 32 faults were caught at `11f73842`, and the other two and F-1 at `48127c20`, in the logs. A fault in the right-to-left layout isn't caught |
| Speed | No fixed sleeps, deadlines of 15 s. 14 s on Linux, with a limit of 300 s |
| `underPlain > 0` on Windows | Should hold. It rests on one tile (window 540 x 440, 200 % text), where the badge needs 44 px and has 39.8, with the widths that round 1 measured on Windows. In height about 25 px are to spare. The font is the bundled one |

## Unverified

- R2B-1 on a running program, and which system languages switch the shipped program to right to left.
- Windows with the fixed code, a real screen, display scaling, a real screen reader, and the cost of the fix.
