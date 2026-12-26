# RATING-BADGE handoff

- Branch `claude/rating-badge`, draft PR #122. Exact base: `bc17add8c1cc0dc0358b5f927f4221a4e841f683` (integration batch 15), which is now in `main` through PR #117.
- The branch merges into `main` at `e252d4f1` without conflicts, and `pr_guard.py --base origin/main` reports 0 errors.
- Code tip: `a57dde751529f52da4c3e24c15747badb1d9fc88`. **It is not built, tested or measured.** It holds the fixes for the review of `87debc08` (`docs/verification/RATING-BADGE-REVIEW.md` on `claude/review-rating-badge`).
- Last tested code: `4e39b68d2b392e0f00187cabed659ed5ef407ef7`. All results and measurements below are from that code or earlier.

## What the user gets

- A photo rated 1 to 5 has a small badge at the top right of its tile: one filled star and the number.
- A rejected photo (rating -1) has a flag with a cross cut out of it, in the theme's error colour. The flag is a different shape, so it reads without colour.
- An unrated photo, or one rated 0, has no badge. A number that is no rating counts as none: another program's file can hold a 7.
- A screen reader hears it in the tile's name: "p1.jpg, Rated 3 of 5" or "p1.jpg, Rejected".
- Ratings that arrive late appear in place. Nothing in the tile or the grid moves.
- The badge isn't clickable and doesn't change on hover.
- The details list shows no badge, but its rows' accessible names contain the rating.

## For the lead: root `CMakeLists.txt`

Not committed, because the file is lead-owned. Two lines are needed:

1. In `qt_add_qml_module(glancelot ...)`, the line that ends with `# B1` becomes:
   `    ui/AssetCompanions.qml ui/TransferFlow.qml ui/UiRadioButton.qml ui/RatingBadge.qml) # B1, RATING-BADGE`
2. After `include(cmake/GifClearPixelsTests.cmake) # GIF-CLEAR-PIXELS`:
   `  include(cmake/RatingBadgeTests.cmake) # RATING-BADGE`

**Without the first line the shipped grid fails to load, and no UI test shows it**, because the tests load QML from the source folder. With both lines in place locally, the `glancelot` program built at `4e39b68d`.

## Files

`git diff --name-only bc17add8..HEAD`, all inside the grant:

- `ui/RatingBadge.qml` (new)
- `ui/PhotoGrid.qml`: the badge, the accessible name, and two changes that the lead allowed during the work: "Viewing" gives way at large text, and the link icon gets the remedy for stray marks
- `tests/rating_badge_ui_tests.cpp`, `cmake/RatingBadgeTests.cmake` (new)
- `translations/glancelot_en_XA.ts`: "Rejected" and "Rated %1 of 5". `lupdate` isn't installed here, so the two entries were added by hand and then run through `pseudolocalize.py`.
- `docs/handoff/RATING-BADGE-HANDOFF.md`

## Where things sit on a tile

| Place | What |
|---|---|
| top left | file type (from 96 px photo width) |
| top right | link badge, with the rating to its left |
| bottom left | "Viewing", or the failed-preview badge |
| bottom right | free, kept for C2 |

The rating takes the first of these places that lies inside the photo:

1. in the top row, beside the file type and the link badge;
2. under them;
3. in the top row without the file type, which is then hidden. The file name still says the type. The rating stays at the right, so that ratings line up from tile to tile.
4. Nowhere. Then only the tile's accessible name says it. At 200 % text this happens to a link in a very short tile.

"Viewing" and "No preview" at the bottom left keep clear of the rating. Where the words don't fit beside or under it, they shrink to an eye or a warning sign, and where even that doesn't fit they are hidden. "Preview unavailable" in the middle of the tile stays. "No preview" also shrinks where it was wider than the photo.

**For C2**

- The pick flag is the same flag without the cross, in `Theme.text`. On the 16-unit grid its path is `M2.4 0.9 H15.1 V11.1 H4 V15.1 H2.4 Z`. The rejected flag adds the cross as a second subpath with `OddEvenFill`. They are one pair; only the rejected one is shown now.
- Put the pick flag at the bottom right of the photo, in the same 20 px chip. Put the colour label beside it as a swatch plus its initial, never colour alone. Both need the same give-way rule as "Viewing" on short tiles and at 200 % text.
- A photo has one rating slot: rejected takes the place of the stars.

**For C1**

After writing a rating, invalidate the photo's `MetadataKeyCache` entry and call `requestMetadata` for its row. The badge disappears for the moment in which the rating is unknown. If the new value is stored and announced directly instead, the badge changes without a gap (tested).

## Tests

`rating_badge_ui`, five cases. The brief asks for less than 60 s; with the sizes added after the review the lead allows up to 200 s, and CTest stops it after 300. The run time of the new version is not known yet. The last run, on `4e39b68d`, while other builds were running (18.6 to 28.1 s in earlier runs):

```
    Start 101: rating_badge_ui
2/2 Test #101: rating_badge_ui ..................   Passed   41.11 sec
100% tests passed out of 2
```

The grid's neighbours, at `1d7bb22f`. The QML has not changed since, except for one comment:

```
1/5 Test #13: input_ui .........................   Passed   93.74 sec
2/5 Test #49: translation_coverage_ui ..........   Passed   28.58 sec
3/5 Test #51: command_routing ..................   Passed   12.71 sec
4/5 Test #58: asset_group_ui ...................   Passed  147.16 sec
5/5 Test #96: meta_roles_ui ....................   Passed   11.93 sec
100% tests passed out of 5
```

`folder_grid`, `fs_watch_budget` and the full suite were not run, as briefed.

### After the review: written, not run

- `theBadgeFitsEveryTile` now also covers a 540 x 360 window, 175 % text, unrated photos and failed previews. It works out from the sizes which place the rating must take, and whether each word or sign fits. It is expected to fail on `87debc08`.
- The seven changes that the review found untested, and the check that should now catch each:

| Change | Check |
|---|---|
| the badge goes under the type badge only for links | the place rule in `theBadgeFitsEveryTile`, plain photos |
| no rating in the names of the details rows | the details rows in `aTileShowsOnlyItsOwnPhotosRating` |
| a mouse area on the badge | click and Ctrl+click on badges, same case |
| the flag without its cross | the middle and an arm of the cross in `aRatedPhotoShowsItsStars` |
| marks hidden as soon as a tile is partly out of view | small scrolling steps in `aTileShowsOnlyItsOwnPhotosRating` |
| the scroll check active on every renderer | another renderer played through the property `renderer`, same case. It is writable for this. |
| no eye on an unrated tile | unrated photos in `theBadgeFitsEveryTile` |

- New for a number that is no rating: 6, 7, -2 and 100 in `aTileShowsOnlyItsOwnPhotosRating`.
- **To run on the test machine:** the review's list "Still to run", and one run of the named case for each change in the table above.

### Fail-before evidence at `4e39b68d`

Each fault was put into the QML, the named case was run, and the file was restored:

| Fault | Case | Failure |
|---|---|---|
| no badge at all | aRatedPhotoShowsItsStars | r1.jpg shows 0 |
| a badge on every tile | aRatedPhotoShowsItsStars | zero.jpg shows -99 (a badge that says nothing) |
| the rating missing from the tile's name | aRatedPhotoShowsItsStars | name has a rating: 0, expected 1 |
| the badge visible to screen readers too | aRatedPhotoShowsItsStars | "Rated 1 of 5" found a second time |
| a star for a rejected photo | aRatedPhotoShowsItsStars | 25 dots differ, more than 30 needed |
| a tile that asks for its own metadata | noTileReadsAFile | 374 reads, expected 0 |
| the same, only for tiles far down | noTileReadsAFile | 199 reads, expected 0 |
| the badge never goes under the link badge | theBadgeFitsEveryTile | covers gridTypeBadge at 200 % text |
| the link badge ignored | theBadgeFitsEveryTile | covers gridLinkBadge at 100 % text |
| "Viewing" never gives way | theBadgeFitsEveryTile | the tag leaves the photo at 200 % text |
| "Viewing" always an eye | theBadgeFitsEveryTile | no word at 100 % text |
| the badge height fixed at 20 px | theBadgeFitsEveryTile | the badge cuts the number at 200 % text |
| rating marks drawn outside the view | aTileShowsOnlyItsOwnPhotosRating | the check for marks outside fails |
| link icons drawn outside the view | aTileShowsOnlyItsOwnPhotosRating | the check for marks outside fails |
| the badge keeps its first rating | aTileShowsOnlyItsOwnPhotosRating | shows 2, expected 5 |
| the badge stays after its rating is gone | aRatingComesAndChangesInPlace | shows -99 (a badge that says nothing), expected 0 |
| the file name makes room for the rating | aRatingComesAndChangesInPlace | part 2 of p000012.jpg changed its place or size |

The first round of these checks found two gaps in the tests, both closed: a badge saying "0" on unrated photos passed, and so did a badge that kept its first rating when the value changed directly.

Covered failure cases: files without a rating, other files and folders, a held-back reader, a rating changed by another program, a changed sidecar, sorting and filtering under live tiles. There is no new asynchronous work, so nothing new to cancel.

## Measurements

Taken before the review's fixes and not repeated. The lead accepted the cost with every photo rated. The fixes add a few bindings to every tile and no new items; their cost is not measured.

Off screen, smallest tiles (78 live), 1200 x 800, Release. The versions were alternated in 6 to 7 rounds of short runs, because other builds were running on the PC. The figures are millions of processor cycles that the GUI thread really used: **median of the rounds (lowest round)**. The spread between rounds is large, often a factor of two, so small differences mean nothing: about 3 for a frame, about 50 for a page of tiles.

Scrolling, one frame, D3D11 on the integrated GPU:

| Rows, rated | before | after |
|---|---|---|
| 10,000, 0 % | 19.0 (12.9) | 18.6 (14.7) |
| 10,000, 20 % | 18.8 (15.5) | 19.5 (14.9) |
| 10,000, 100 % | 20.1 (13.6) | 22.9 (18.2) |
| 100,000, 0 % | 18.1 (14.1) | 16.8 (14.5) |
| 100,000, 20 % | 16.5 (14.1) | 20.6 (13.6) |
| 100,000, 100 % | 16.5 (14.5) | 22.1 (16.8) |

Making a page of 78 new tiles (nothing but creating and dropping them). This was measured under the software adaptation, where a rated tile also follows the scrolling, which it does not do in the app:

| Rows, rated | before | after |
|---|---|---|
| 10,000, 0 % | 288 (226) | 232 (210) |
| 10,000, 20 % | 282 (234) | 276 (228) |
| 10,000, 100 % | 285 (245) | 305 (224) |
| 100,000, 0 % | 264 (203) | 241 (196) |
| 100,000, 20 % | 248 (184) | 236 (185) |
| 100,000, 100 % | 265 (183) | 336 (222) |

- **No photo rated: no measurable cost.**
- **One photo in five rated: no consistent difference.** At 100,000 rows the median frame rose by 4 while the lowest round fell, so a small cost can't be ruled out.
- **Every photo rated, smallest tiles: there is a cost**, about 2 to 6 a frame. In the best rounds a frame took 7.1 ms instead of 5.3 (10,000 rows) and 6.5 instead of 5.5 (100,000 rows). That stays inside the 16.7 ms of a 60 Hz frame in those rounds; under load some frames of both versions did not.
- **Creating a tile** takes about 3.0 to 3.7 before and after when no photo or one in five is rated. With every photo rated it goes from 3.7 to 3.9 (10,000 rows) and from 3.4 to 4.3 (100,000 rows).
- **The brief asked for no measurable cost. For fully rated folders that is not met.**
- Only live tiles have badges, so the cost should not grow with the number of rows. The figures are too noisy to confirm that.
- Alternatives at 10,000 rows, 100 % rated, D3D11: stroked marks 25.0 (19.6), marks from a text glyph 25.7 (16.3), chosen version 22.9 (18.2). None is measurably cheaper.
- Qt's software renderer, which the app doesn't use, shows the same picture: no clear difference at 0 and 20 %, 10 to 16 more per frame at 100 %.

## Stray marks below the grid

- The marks seen in the first screenshots come from Qt's *software adaptation*, which paints a `Shape` that lies wholly outside a clip. The base has them too, from link icons (51 to 52 dots).
- The app doesn't use that renderer. Its safe mode and PCs without a GPU use D3D11 on WARP (`app/startup_environment.cpp`).
- On D3D11 the count is 0 on WARP and on the integrated GPU, with 18 badges lying below the grid's edge. The control, the same count with the view's clip switched off, finds 5,084 to 34,699 dots, so the count does see what is drawn there. The control counts everything in the uncovered row, not the badges alone.
- The badge and the link icon are still hidden outside the view under the software adaptation, which the off-screen tests use. On other renderers that check is one constant, and nothing follows the scrolling.
- Not fixed: folder, file and warning icons have the same problem in that renderer. The right place is `ui/UiIcon.qml`, which is outside this packet.

## Decisions taken

- **One star and a number**, not five stars: five don't fit on the smallest tile.
- **A filled star**, not an outline: easier to read at 13 px.
- **An opaque chip in theme colours**, so any photo can lie behind it. From the theme catalogue, text on it has a contrast of at least 12.99 and the error colour at least 7.82.
- **A `Loader` per tile, active only with a rating.** Timed against a badge that is always there and hidden without a rating (10,000 rows, 5 to 6 alternating rounds, software adaptation, millions of cycles, median (lowest)):
  - No photo rated, frame: Loader 30.8 (23.2), always there 35.1 (28.7), before 34.7 (24.7). Page of tiles: 290 (182), 301 (219), 288 (193).
  - Every photo rated, frame: Loader 41.2 (36.3), always there 42.4 (36.2), before 32.4 (26.3). Page of tiles: 307 (254), 311 (256), 270 (209).
  - So the Loader is the cheaper one or equal, and an unrated tile gets no badge objects.
- **The marks have their own `Shape`**, because `UiIcon` draws outlines only and the interface font has no star or flag. `GeometryRenderer`, because the curve renderer ignores the view's clip in Qt 6.8.3.
- **The badge is hidden from screen readers**, because the tile's name already says it.
- The ui-design-skills were used for size, spacing and iconography.

## Open questions for the lead

1. Icons drawn with `Shape` have slightly jagged edges on D3D11 at 100 % display scaling, everywhere in the app, because the window asks for no multisampling. This badge shares that. It could be a small packet of its own.
2. At 200 % text the file-type badge keeps its height of 20 px, which is smaller than its text. This was so before.

## Unverified

- Everything in the code tip, as said at the top.
- Real screens, display scaling above 100 %, and a discrete GPU. All pictures were drawn off screen.
- A real screen reader. The accessible names were read through Qt's accessibility interface.
- Linux.
- The shipped program with the badge: it was built at `4e39b68d`, not started.
