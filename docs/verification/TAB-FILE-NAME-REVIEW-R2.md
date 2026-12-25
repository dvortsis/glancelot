# TAB-FILE-NAME: review, rounds 2 and 3 (PR 78)

**Verdict of round 3, at `065925c4653e2f4b5e4f9d35e75beaa15dcf5858`: APPROVED** ([Round 3](#round-3)). The rest of this document is round 2.

**Verdict of round 2, at `791c7420`: CHANGES REQUIRED** (one finding)

- Reviewed head: `791c74200aa31ecc4a99ed8fb0053eecd1b6dd70`
- Base: `0b3bdfe562ddb70904efe2b262b9fa841f5f04c6` (integration batch 10). This PR's own content is `git diff 0b3bdfe5 791c7420`.
- Fresh reviewer, who worked on neither the packet nor its first review. Windows 11, Release, offscreen, software renderer. All line numbers are those of the head.

Round 1's points are closed, and wherever Delete takes something, the bar named exactly that in every state that I tried. Where Delete takes nothing, the bar names the photo shown (note 9). The one fault is in what this PR adds for the keyboard in narrow windows.

## Finding

### 1. After the keys were on a tab, the name can stay cut short, or be in neither bar (blocking)

`ui/Main.qml` 2006 to 2011 and 2040 to 2043. `tabStrip.focusedTab` says which tab has the keys. Only that tab's own `onVisualFocusChanged` (2103, 2113) clears it. The tabs come from `viewer.tabs`, and every photo step and every tab switch replaces that list, so all tabs are built again. The old tab goes without telling the strip, and `focusedTab` keeps its number after the keys have left.

A user gets there in these ways, all measured with three tabs in a narrow window. The keys go to another tab first, then:

- **Right**, to the next photo
- a slideshow that moves on
- **Enter**, then the command for the next tab

Afterwards the keys were put back on the photo and the pointer was left at rest:

```text
700 px, bars awake (probeStaleFocus)
700 base          | focus canvas | focusedTab 2 | browsing false | width 247   (tab 2 is active)
700 keys on 0     | focus tab-0  | focusedTab 0 | browsing true  | width 120
700 then next     | focus (none) | focusedTab 0 | browsing true  | width 120
700 canvas        | focus canvas | focusedTab 0 | browsing true  | width 120

540 px, frameless, 200 % text, bars at rest (probeStaleQuiet)
never               | keys on canvas | focusedTab -1 nameAway false | active tab px 238 | labels with the name 1
right key           | keys on canvas | focusedTab 0  nameAway true  | active tab px 96  | labels with the name 0
slideshow           | keys on canvas | focusedTab 0  nameAway true  | active tab px 96  | labels with the name 0
enter then next tab | keys on canvas | focusedTab 0  nameAway true  | active tab px 96  | labels with the name 0
```

- At 700 and 540 px with 100 % text, the tab with the name keeps about half its width, so the name is cut much shorter than it needs to be.
- In the frameless window at 540 px with 200 % text, `nameAway` stays true. The name is then only in the status bar, and that bar hides while the pointer rests. So **neither bar names the photo**, although the top bar is on screen. When the third tab is active, it is also cut off at the edge of the strip. The pictures show both.

It lasts until a tab gets and loses the keys again, or until the tab with the old number becomes the active one.

**Suggested fix**, one line in `tabRepeater`, tried in my worktree:

```qml
onItemRemoved: index => { if (index === tabStrip.focusedTab) tabStrip.focusedTab = -1 }
```

With it, all three ways end with `focusedTab -1`, the full width (238 px) and one label with the name. `theNameStaysWhileTheTabsScroll` and `aClickOnATabLands` still pass.

**Test to add:** put the keys on another tab, step to the next photo, put the keys back on the canvas, and compare the active tab's width and the name with the state before. In the frameless window at 200 % do it without waking the bars. The tests miss the fault for two reasons: they return to the canvas without a step, and `problem()` wakes the bars.

## The 3 seconds after a drag

Good for a user, and better than dropping the drag at once: without it, the tab that was dragged into view could not be tapped. Measured at 540 px: after a drag of 120 px in about a quarter of a second, the tab stayed, and a tap 0.8 s later opened it (4 of 4). By reading, the strip doesn't move under a finger that is held down: a finger counts as hovering, and the timer then leaves the strip alone. I have no run in which a finger was held on a visible tab until the time ran out, so whether that tap lands is open.

Note 1 is worth taking along in the same push.

## Notes, not blocking

1. **A hard flick shows no other tab.** `ui/Main.qml` 1988: `rightMargin` lets the strip run on past its last tab. Beside the named tab that room is empty: after 120 px in about 30 ms, `contentX` was 247 where 95 is the end, both other tabs were behind the named tab, and there was nothing to tap until the 3 s were over. The wheel already leaves that room out (`topPanel.nameInTab ? 0 : tabStrip.rightMargin`); the margin could do the same. The drag in `aClickOnATabLands` is such a flick, so its line "the tab it brought can be tapped" checks only `contentX > 0`. A real tap there would prove it. I haven't tried this change.
2. In the Photo view the bars hide 2.4 s after they were last woken, so the 3 s can end early there.
3. `theFolderTreeNamesItsFolder` failed in my runs whenever the temp folder was inside a worktree (`.worktrees\...\t`): `'tree->isVisible() && rowOf(south) > 0' returned FALSE`, in the set-up. With a temp folder elsewhere it passed 3 of 3, and it passes on the hosted machines. I didn't establish the cause.
4. While Delete asks about a folder from the tree, the bar behind the question names the photo. The question itself is about the folder.
5. In a narrow bar with several tabs, the active tab is blank while a folder loads. On a slow network drive that can last (by reading).
6. "Reveal in file manager" takes the cursor's file even when one other file is ticked (`ui/PhotoGrid.qml` from about 1399; the author's open question 2).
7. "Info" in the status bar is partly off the window at 540 px with 200 % text. I didn't compare this with the version before the PR.
8. `targetReads` (`ui/Main.qml` 1813) is a counter in the product that only a test reads. The test's `problem()` gives C4834 warnings where its result is dropped.
9. When Delete takes nothing, the bar names the photo shown. The handoff says so. It happens when a filter hides everything in the Grid view, and with the keys in the folder tree after a switch to a tab with another folder. Nothing wrong can be deleted, but the lead's rule was "exactly what a command such as Delete would take", so the lead should know.

## Round 1 and the points from reading round 2

| Point | State | Shown by |
| --- | --- | --- |
| 1. Grid and Both name another file than Delete | closed | `theBarsNameWhatDeleteTakes`, random sequences |
| 2. Slideshow in the Both view | closed, without an exception for it, as decided | `theSlideshowNamesThePhotoOnScreen` |
| 3. Name gone with the top bar hidden and larger text | closed | `theStatusBarKeepsRoomForTheName` |
| 4. A turn of the wheel removes the name | closed for the wheel; finding 1 is a new way to lose it | `theNameStaysWhileTheTabsScroll` |
| Tree rows change while the keys are there | closed | `theFolderTreeNamesItsFolder`, twelve tab switches |
| Cost of a large selection | closed | `aHugeSelectionIsOnlyCounted`, timing below |
| "No photo open" and a jump while a folder loads | closed, see note 5 | `theBarKeepsStillWhileAFolderLoads` |
| The named tab stays narrow after a touch drag | closed | `aClickOnATabLands`, and the section above |

## What was checked

**The name against Delete and Rename.** When Delete takes something, there were 0 differences in the runs below. When it takes nothing, there is no name to compare with, so those looks count for nothing here.

- six random sequences of 260 actions each (views, keys in the grid, photo, tree and toolbar, ticks, ranges, filter, tabs, slideshow, files renamed and removed outside, a broken photo, an empty folder): 25,109 looks, 7,046 of them with nothing to take. The folder icon and the target of Rename for a single file were compared too.
- twelve tab switches with the keys in the folder tree: 115,013 looks. After each switch Delete ended up taking nothing, and I didn't count how many looks had a target.
- the grid in its own window: four situations

**Tests that fail without their fix.** I undid one thing at a time in `ui/Main.qml` and ran one test function each. 12 of 12 were caught:

| Undone | Caught by |
| --- | --- |
| The bar names the viewer's photo again | `theBarsNameWhatDeleteTakes` |
| Rename as before with one ticked file | `theBarsNameWhatDeleteTakes` |
| Changes in the tree not followed | `theFolderTreeNamesItsFolder` |
| Huge selection listed instead of counted | `aHugeSelectionIsOnlyCounted` |
| Nothing kept while a folder loads | `theBarKeepsStillWhileAFolderLoads` |
| Slideshow exception back in the Both view | `theSlideshowNamesThePhotoOnScreen` |
| A press moves the tabs | `aClickOnATabLands` |
| Hidden status bar not looked at | `aClickOnATabLands` |
| A drag never ends | `aClickOnATabLands` |
| Named tab not held in view | `theNameStaysWhileTheTabsScroll` |
| No description for screen readers | `theNameStaysWhileTheTabsScroll` |
| Status bar keeps no room for the name | `theStatusBarKeepsRoomForTheName` |

**Pictures.** 171 of my own (1, 2 and 5 tabs; dark, light and high contrast; 540, 760 and 1180 px by 360; 100, 150 and 200 % text; names with several dots, Hebrew, Japanese, stacked accents and a direction mark). The automatic check found the name in each. I looked at 27 of these and at the author's as contact sheets. Names stay plain text and keep their extension. Two things come from the offscreen set-up: close icons drawn outside the strip (software renderer) and boxes instead of Hebrew and Japanese letters (no fonts).

**Keyboard and screen reader.** The focus order at 540 px, framed and frameless with 200 % text, is sensible and has no trap. Names, roles and the active tab's description are right. The wheel over the tabs is covered by the author's tests, which the changes above show to work.

**Speed.** The name is worked out about 7 times per photo step in the Photo view, not per frame or per file. With 20,003 files, one step took 0.6 ms with 1 ticked file, 0.8 ms with 400 and 16.5 ms with 10,000 (that includes the grid's own work on the range).

**Test runs.**

- `tab_file_name_ui`, my build with other builds running: 15 passed, 1 failed (note 3), 148.7 s of the 240 s limit. Hosted: 42.7 s on Windows, 26.3 s on Linux. No fixed sleeps; one window per table.
- Hosted run 51501958550 on this head: Windows 91 of 91, including `folder_grid` (which runs `grid_ui_tests`), `input_ui`, `b1_followup_opened_ui` and `info_pane_ui`. Linux 89 of 90: `failed_open_ui` failed in the 48 MP case that PR 84 fixes, not in code of this PR.
- `guard` is red only for files of batch 10. `pr_guard.py --base 0b3bdfe5` gives 0 errors.

**Merges.**

- The merge of batch 10 (`daf1d21b`) is right: the Info button has both this PR's room rule and PR 79's name, checked state and command, and both include lines are in `CMakeLists.txt`. The second merge needed no resolution.
- With `main` (`6bdc9807`) and batch 11 (`63dbd610`, which contains PR 91) there is no conflict. With PR 69 (`827a882f`) there is one, in `CMakeLists.txt`.

## Not verified

- A pinned photo and the reference window: I found no test of the bar's name for them and didn't try them. Full screen and hidden bars are covered by the author's `theBarsNameThePhotoInEveryWindow` and `theNameStaysWhereverTheBarsAre`, which passed.
- A real screen, graphics driver, touch screen, screen reader or fonts for Hebrew, Arabic and Japanese. Touch was simulated.
- The full Windows run on this PC, which is the tester's.
- `folder_grid`, `input_ui`, `b1_followup_opened_ui` and `info_pane_ui` were not run locally. The hosted results stand for them.

## Round 3

**Verdict: APPROVED**

- Reviewed head: `065925c4653e2f4b5e4f9d35e75beaa15dcf5858`. Scope: only what is new since `791c7420`.
- New in this round: `7170b22e` (the fixes and their tests) and `065925c4` (the handoff and one line in a test). The merges `0672d354` (`main` at `6bdc9807`) and `a950730c` (`main` at `a3df49fc`) needed no resolution. In the PR's other product, translation and build files, its own changes are the same as before.
- Same machine and set-up as round 2, built from this head.

### The points of round 2

| Point | State |
| --- | --- |
| Finding 1: the name stays short or missing after the keys were on a tab | closed. `focusedTab` is cleared when that tab goes (`ui/Main.qml` 2065, 2066). In my own check all three ways end with the full width and the name in the top bar. |
| Note 1: a hard flick shows no other tab | closed. The strip has no `rightMargin` beside the named tab (1989), and the wheel uses the same margin. |
| Note 3: `theFolderTreeNamesItsFolder` in a worktree | closed. The test compared paths with case. It passes here with the temp folder inside the worktree, where it failed before. |
| Note 9: Delete takes nothing | the handoff records that the lead confirmed it |

### Tests

`tab_file_name_ui_tests`, temp folder inside the worktree: `Totals: 17 passed, 0 failed, 0 skipped, 0 blacklisted, 53910ms`.

With one part undone:

```text
without onItemRemoved
FAIL!  : theNameHasItsPlaceBackAfterTheKeysWereOnATab() 'failures.isEmpty()' returned FALSE. (
700 px, right: 120 px, named by: tab; before: 247 px, named by: tab
... the same for slideshow and enter ...
-540 px, right: 96 px, named by: statusBarTitle; before: 238 px, named by: tab
... the same for slideshow and enter)

with the old margin, wheel as it is now
FAIL!  : aClickOnATabLands() 'clicks >= 12' returned FALSE. (9)

with the old margin and the old wheel, as at 791c7420
FAIL!  : aClickOnATabLands() 'inScene(strip).contains(tabRect(2)) && ...' returned FALSE. (tab 2 at 201, tab 0 to 319, strip to 456)
```

### The wheel and the margin

My own check used 3 and 6 tabs with short and long names, every tab active once, left-to-right and right-to-left layout, at 1180, 700 and 540 px and frameless at 540 px with 200 % text. It compared this head with the same head with the old margin and wheel, 388 looks each. In the narrow bar, where the active tab carries the name:

| Question | This head | Old margin and wheel |
| --- | --- | --- |
| Strip past its last tab | 0 | 39 |
| First or last tab out of reach by wheel | 0 | 0 |
| Active tab cut off | 0 | 0 |
| Strip in another place after a photo step | 0 | 0 |
| Strip in another place after flicks both ways, once it has settled | 0 | 0 |

- **After a hard flick** at 700 and 540 px the strip ends at its last tab, and the new test taps that tab. The active tab was alone in view 4 times, against 27. All 4 were in right-to-left layout with the first tab active and a flick towards the end where the strip already stood, so nothing had moved.
- **No jump when another tab becomes active.** The strip goes to its place in one step, about 10 to 30 ms after the switch, as before the change.
- **Right-to-left** is supported (`LayoutMirroring`). At rest the bars look the same as with the old margin, in both directions.

### Notes, not blocking

10. **The strip can stay scrolled with no pointer over it.** In the check above, after the wheel had turned both ways and the pointer had left, `scrolled` sometimes stayed true. The name then keeps its shorter place (152 px in these windows) until the next photo or tab. It is still shown in its tab. This isn't new: it happened with the old margin too, in one of two runs (19 cases there; 39 and 15 in the two runs of this head). I couldn't reproduce it on purpose: in 144 targeted tries for each version the strip always went back. I don't know the cause, or whether a real mouse can do it. By reading, only a change of `stripHover` ends a turn of the wheel, so a wheel that arrives while the strip doesn't count as hovered has nothing to end it. Starting `scrolledRest` in that case would be a small safeguard for a later change.
11. In the frameless window at 540 px with 200 % text, my simulated finger didn't move the strip, with either version. Wheel and keys do. I didn't look into why.

### Not verified in round 3

- The hosted run 51695616120 on this head was cancelled during the tests. `guard`, `core` and `fuzz-smoke` had passed. There is no hosted Windows or Linux UI result for this head.
- Neighbouring test programs were not run by me. The handoff lists the author's runs.
- What round 2 lists: a pinned photo, the reference window, and a real screen, finger, screen reader and graphics driver.
