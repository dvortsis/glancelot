# RATING-BADGE review: PR 122

**Verdict so far: CHANGES REQUIRED.** One finding needs a fix: at 200 % text in a low window, the badge hangs out of the photo into the file name. I measured it on Windows, so it doesn't depend on the open runs. In what I could check, the rest holds: the data, the 100 to 150 % text sizes, clicks and the accessible names.

**The review isn't complete.** Testing on the user's PC ended before the four neighbouring suites had run, and nothing has run on Linux. An approval needs the runs under "Still to run".

- **Reviewer:** a fresh-context local Opus subagent on the lead's Windows PC. I implemented none of this packet.
- **Reviewed:** `git diff bc17add8c1cc0dc0358b5f927f4221a4e841f683 87debc08d7416e26f888ff8afa09a461ade14852` on `claude/rating-badge`.
- **Environment:** detached worktree at `87debc08`, with the two root `CMakeLists.txt` lines from the handoff added locally. Windows 11, MSVC 2022, Qt 6.8.3, Release, off screen, software renderer, in build slots. The PC was in use and other builds were running, so all run times are disturbed.

## Must be fixed

### F-1. At 200 % text, the badge leaves a short photo and reaches into the file name

`ui/PhotoGrid.qml`, in `ratingSlot`: `lower: width > parent.room` and the `anchors.topMargin` that follows from it. The badge moves under the type or link badge when the top row is too narrow. Nothing checks that there is room below.

Example: window 540 x 360 (the smallest allowed), text 200 %, grid size 1, an ordinary `.jpg` that isn't a link. The photo area is 105 x 45 px and the badge sits at (57, 26) with 44 x 32 px. It ends 13 px below the photo and 7 px inside the box of the file name. In my picture the badge touches the name; no letter was hidden.

I swept 5,355 combinations: windows 540 to 1,400 px wide and 360 to 520 px high, five grid sizes, text at 150, 175 and 200 %.

| Text | Photo | Grid size | Window heights affected | Into the name's box |
| --- | --- | --- | --- | --- |
| 200 % | plain | 1 | 360 to 500 | up to 7 px |
| 200 % | link | 1 | 360 to 500 | up to 7 px |
| 200 % | link | 2 and 3 | 360 to 380 | up to 7 px |
| 175 % | plain and link | 1, and 2 for links | 360 to 370 | 0 (leaves the photo only) |
| 150 % | any | any | none | none |

A second sweep, of 2,000 combinations with four text sizes from 100 to 200 %, windows up to 1,400 x 800 and longer type names, found it at 200 % only.

**Who sees it.** Settings offers 100, 125 and 150 %, so today it takes an edited settings file; the program accepts up to 200 %. I still count it as blocking, for three reasons:

- The review brief names 200 % text and the smallest tiles.
- `E6-PART2` raises the setting to 200 %, and its acceptance is "at 540x360 and at 200 percent text scale no control in the main window ... is clipped or overlaps another".
- `theBadgeFitsEveryTile` says that this fits, and its grid of sizes misses it. It tests one window width (1,200) and two heights (800 and 440).

If the lead prefers to move it to `E6-PART2`, nothing else here stands in the way.

**Needed:** the badge stays inside the photo area at every size. Where neither place has room, something must give way; the file type is the least important mark there. The test needs 540 x 360 at 200 %, with a plain photo and a link in grid sizes 1 to 3. It should fail on `87debc08`.

## Not blocking

- **N-1. Some correct behaviour isn't tested.** These changes to the QML left the tests green:

  | Change | What it would break |
  | --- | --- |
  | the badge goes under the type badge only for links | plain photos on narrow tiles, the case of F-1 |
  | no rating in the names of the details rows | screen readers in the details list |
  | a mouse area on the badge | clicks on the badge |
  | the rejected flag drawn without its cross | reject would look like C2's pick |
  | marks hidden as soon as a tile is partly out of view | software renderer only |
  | the scroll check active on every renderer | the claim that nothing follows the scrolling on a GPU |
  | no eye on an unrated tile | "Viewing" at 200 % text |

  I checked the first five by hand: all are right in the code as it is, apart from F-1. The flag's cross matters most, because C2 adds the flag without a cross.
- **N-2. The badge can cover part of the "No preview" badge.** At 100 and 125 % text this needs a link with a failed preview on a short tile, for example badge (81, 26, 20 x 20) over (4, 36, 79 x 20) in a photo area of 105 x 60. From 150 % it also happens without a link. The tile still says "Preview unavailable" in the middle, and so does its description. The packet's test lists `gridErrorBadge`, but no preview fails there, so it never compares the two. In many of these cases the error badge was already wider than the photo before this packet.
- **N-3. The eye sometimes disappears although it fits.** `visible` on `gridViewingTag` looks only at the space to the left of the rating, not at the space below it. I saw 7 cases at 150 % and 4 at 200 % in the sweep, all links in the smallest grid size, for example window 540 x 385. The tile's name still says "current photo".
- **N-4. Handoff.** It gives the test limit as 60 s; `cmake/RatingBadgeTests.cmake` says 120.

## For the lead

- **Without the line for `ui/RatingBadge.qml` in the root `CMakeLists.txt`, the shipped grid doesn't load, and no test notices.** The handoff says so too. Check it when the PR lands.
- **C2's row grants neither `ui/PhotoGrid.qml` nor `ui/RatingBadge.qml`.** It needs both for the pick flag and the colour label.
- **C1: limit the sidecar's rating to -1 to 5.** `src/app/metadata_keys.cpp:749` takes the overlay's value as it is, unlike the embedded one (`ratingFrom`). A 7 would show as "Rated 7 of 5".

## What I checked

| Question | Result |
| --- | --- |
| Wrong or stale ratings | None in the packet's tests or my probes. From reading: every model signal that puts another file or revision under a row includes the rating or all roles |
| Values outside -1 to 5 | Embedded ones are dropped by the reader. For sidecars see above |
| RAW + JPEG, folders, other files | Each file is its own row with its own rating; nothing is merged. Folders and other files show none |
| File access from tiles | None; the packet's test counts it |
| Nothing rated | The badge's `Loader` stays inactive, so an unrated tile gets no badge objects. "Viewing" is now built only for the photo being viewed; before, every tile had one |
| QML warnings and binding loops | None from the two files in any run, my sweeps included. The test fails on them |
| Rating over type badge or link badge | Never, for 41,613 badges with jpg, jpeg, tiff and webp names |
| Mouse | A click and a Ctrl+click on the badge select its tile |
| Details list | No badge. The names have the rating, also when it is read from files: "p000000.jpg, Rated 1 of 5, current photo" |
| Accessible names | Said once, by the tile. "Rejected" has its own shape and word |
| Contrast | Worst of 40 theme families, light and dark: text 12.99, error colour 7.82. High contrast: error colour 8.37. The handoff's figures are right |
| Marks hidden outside the view | On 195 partly visible marks, at most 1 px of a mark was hidden while in view. Software renderer only |
| Detached grid window | 900 x 600, 420 x 330 and 360 x 280, at four scroll positions: ratings right, marks shown, no badge outside its photo at 100 % text |
| Ready for C2 | Yes for the rating slot. The pick flag and the label need their own chip at the bottom right, and a rule for short tiles, where a badge in the lower place already reaches the bottom |
| With DIALOG-FRAME | `git merge-tree` with `lead/integrate-16` (`e0ffd525`, which contains PR 103) and with `main` (`e252d4f1`): no conflicts. That batch changes neither `PhotoGrid.qml`, `UiIcon.qml` nor `Theme.qml` |
| Test rules | No fixed sleeps, deadlines of 15 s, bundled fonts |
| Grant | Inside the grant, plus the translation file, which AGENTS.md asks for |

## Test output

`rating_badge_ui`, at `87debc08` with the two CMake lines, unchanged tests and QML:

```text
QINFO  : RatingBadgeUiTests::theBadgeFitsEveryTile() Viewing: 154 times the word, 34 the eye, 4 nothing
QINFO  : RatingBadgeUiTests::theBadgeFitsEveryTile() 416 neighbours checked; the smallest photo area was 74 x 36
Totals: 7 passed, 0 failed, 0 skipped, 0 blacklisted, 30593ms
```

I made ten changes to the QML and ran the test after each. The seven in N-1 passed. These three were caught:

```text
the type badge ignored when looking for room:
  FAIL!  : theBadgeFitsEveryTile() ... text 200 % ... the badge (173, 108, 44 x 32) covers gridTypeBadge (171, 108, 53.1719 x 20)
a badge for a rating of 0:
  FAIL!  : aRatedPhotoShowsItsStars() 'shown(cell) == rating' returned FALSE. (zero.jpg shows -99)
the eye drawn over the rating:
  FAIL!  : theBadgeFitsEveryTile() ... text 200 % ... the badge (120, 100, 44 x 32) covers gridViewingTag (122, 112, 16 x 16)
```

## Still to run

All off screen, on the Linux test machine, with `ui/RatingBadge.qml` and the `include` line added to the root `CMakeLists.txt`.

On `87debc08`, or on the fixed head instead:

1. `ctest -R "^(rating_badge_ui|meta_roles_ui|command_routing|translation_coverage_ui|asset_group_ui)$" --output-on-failure`. The last four have not run in this review. The handoff reports them green at `1d7bb22f`.
2. Build the `glancelot` target, so that the QML module with `ui/RatingBadge.qml` is compiled.
3. The same two steps on the merge with `lead/integrate-16`.

After the fix of F-1:

4. `rating_badge_ui_tests theBadgeFitsEveryTile` with the new sizes, once with the fix and once with the QML of `87debc08`, where it must fail.
5. My sweep over 5,355 combinations (`zzShort`, a test function I added locally and did not commit). It must find no badge outside its photo. On Windows it took 227 s.
6. In `ui/PhotoGrid.qml`, `lower: width > parent.room` changed to `lower: cell.isLink && width > parent.room`, then `theBadgeFitsEveryTile`. It must fail now; it passed on `87debc08`. If the fix changes that line, the matching change.

## Unverified

- The four neighbouring suites and everything on Linux, as listed above.
- Hover over the badge. Off screen, no tile reacted to the mouse moving over it, with or without a badge. The badge has no mouse handling of its own.
- A real screen, display scaling, a GPU renderer and a real screen reader.
- The cost per frame. I did not repeat the measurements.
