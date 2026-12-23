# TAB-FILE-NAME review

**Verdict: CHANGES REQUIRED**

- **PR:** [#78](https://github.com/dvortsis/glancelot/pull/78), head `61303d6468216f772c7aafaf947c2378482e8863`
- **Compared with:** `origin/main` `ae63f0558cf7a29762f4fbb64b61e964b8cfbe45`
- **Built and tested:** `96d923e567da1da7f878c94ce92865a84a6615a6`. The head moved during the review. `git diff 96d923e 61303d6` changes only the handoff, so every result below holds for the head.
- **Reviewer:** fresh session that worked on neither the packet nor its base. Windows 11, Qt 6.8.3, MSVC 2022, offscreen platform, software renderer.
- **Read:** `AGENTS.md`, the queue row, the handoff, the diff and its neighbours, and the design-review, application-interface, responsive, spacing, typography, icon and geometry skills.

The top bar's layout is solid: in 1,080 combinations of window, tabs, text size and lock nothing overlaps and the active tab is always in view. What blocks is that the bar can name the wrong file (1, 2) and that the name can disappear (3, 4).

## Blocking

Line numbers are those of `ui/Main.qml` at the head.

### 1. In the Grid view and the Both view the bar can name another file than Delete and Rename take

`topPanel.shownFile`, line 1738. The probe asked the app for its delete and rename targets and cancelled every time:

```text
grid, cursor End                        | bar: b.png | delete: c.png | delete-current: b.png | rename: c.png
both, on entry                          | bar: b.png | delete: c.png | delete-current: b.png | rename: c.png
both, photo focused, Right key          | bar: c.png | delete: a.png | delete-current: c.png
both, grid focused, nothing moved       | bar: c.png | delete: a.png | delete-current: c.png
```

- **Why it matters:** the row exists because "the user must always see which file Delete, rename or a rating acts on". Delete asks first and names the file. A rating will not.
- **What is new:** the targets are as on `main`. There, one tab has the same mismatch in the Grid view, but with two or more tabs no name stood there. Now a wrong one does.
- **Fix for the Grid view:** name what the command takes, which is the cursor's item, or "3 selected" when several are ticked. The handoff raises this as open question 2, so the lead may decide otherwise. PR 59 does not change what the bar shows in this view.
- **Both view:** PR 59 gives the commands one rule (`actionTarget`) and moves the grid's cursor to the opened photo. By reading, that closes these cases. Either land it first or state the dependency, and add a test that compares the bar's name with the command's target.

### 2. During a slideshow in the Both view the bar names a photo that is not on screen

Move the grid's cursor, then start the slideshow:

```text
slideshow in both: photo a.png | bar a.png | state
slideshow in both: photo b.png | bar a.png | state loading
slideshow in both: photo a.png | bar a.png | state
slideshow in both: photo b.png | bar a.png | state loading
```

`slideshowStep` (line 716) calls `viewer.next()` and leaves `previewFollowsCursor` on. The preview's wrong "loading" state is on `main` too, but the title there uses `viewer.fileName` and is right, so the wrong name in the bar is a regression, with one tab as well. By reading, PR 59's `onPhotoOpened` fixes the cause.

### 3. With the top bar hidden, the name disappears in narrower windows with larger text

`statusBarTitle`, line 2205, gets only the room left over. The Review layout hides the top bar. Name of 68 characters, Photo view:

```text
text 150 %, 540 px: name 28 px "…"
text 200 %, 540 px: name  0 px
text 200 %, 680 px: name 70 px "A …ng"
text 200 %, 760 px: name 31 px "…"
text 200 %, 900 px: name 51 px "A…g"
```

At 200 % the Both view is similar (49 px at 760 and 900 px). A framed window still has the name in its system title bar. The row asks for it in the bars, and the handoff says that the status bar shows it. `theNameStaysWhereverTheBarsAre` runs at 100 % text only. **Fix:** reserve `topPanel.nameMinimum` and let Previous, Next, Fit, Rotate or the counters yield, as the top bar does. Test at 150 % and 200 %.

### 4. A turn of the wheel over the tabs removes the name, and it stays away

When the active tab carries the name, the strip still scrolls (`WheelHandler`, line 1927). At 700 px with three tabs:

```text
wheel: NONE
pointer away, 1.5 s: NONE
after rotating: NONE
delete now: confirm:p.png NONE
```

It returns with the next photo or another change of state. **Fix:** bring the active tab back when the pointer leaves the strip or a command runs, or keep the name outside the scrolling part. Add a test.

## Not blocking

1. **Commands that lose their button have no shortcut.** In the narrowest layout (`yieldLevel` 2) New tab and every tab's close button go (lines 1975 and 1988). The handoff says "their commands and shortcuts stay", but `tab-new` and `tab-close` have no default key (`src/app/command_registry.cpp:130`). Command search still runs them, so they can be reached.
2. **The accessible text has no test.** Without `Accessible.description` on the tab (line 1967) all 8 cases still pass. The tab's description is the only place where the tab itself tells a screen reader the file.
3. **`if (!interactive) { contentX = 0; return }`** (line 1908) has no effect that I could find. Without it both programs pass, and scrolling while narrow and then widening to 1180, 1400, 1700 and 1900 px gives the same positions. Remove it, or show what needs it.
4. **"Keeps its extension" has an exception:** 540 px, frameless, large targets, layout locked. The name is 82 px wide there, not 96. At 200 % text it reads "A …ng".
5. **A new warning in the log:** `horizontalStretchFactor requires fillWidth to also be set to true` (the tab strip, line 1888), when a side or hidden top bar comes and goes. `Layout.fillWidth` follows `visible` there.
6. **The second tab can be out of view.** At 1180 px frameless with short folder names the bar keeps Sort and "Show frame" and hides the second tab. The updated handoff says so and asks (question 3). The tab can be reached by the wheel, the keyboard and the tab commands. I would let Sort give way first.
7. In a narrow bar the tab's child text and its description both hold the name (roles 41 and 37). A screen reader that reads children may say it twice. In a wide bar it is there once.

## The questions asked

| Question | Result |
|---|---|
| Photo view: stepping, renaming on disk, taking the file away, switching and closing tabs | Right at 1180 and 540 px |
| A photo that won't open, no photo | Its own name; "No photo open" |
| An empty folder | The folder's name, which is also what the viewer reports |
| Grid, Both | Findings 1 and 2 |
| 540 px to 1900 px; 1, 2 and 8 tabs (the most there can be); 100, 150 and 200 % text | 1,080 windows: no overlap, nothing off the right edge, active tab always in view; 15 are the exception in note 4 |
| Display scale | The same 1,080 windows at 200 %: the same result. The author's program passes at 150 % |
| Unusual names | No extension, `.png`, `JPEG_large`, `50% & more.png`: as written. Right-to-left: covered by the author's test |
| Full screen | The bars hide with the pointer at rest; the next key brings them back with the new name |
| Keyboard | Tab goes through the bar in order, and each focused tab scrolls into view |
| The changed assertion in `tests/input_ui_tests.cpp` | Justified. The old one demanded that the title hide, which is the defect. The new one also compares the text |
| The changed scrolling of the tabs | The narrower tab width is justified (`twoTabsStayInViewBesideTheName`). The added line is note 3 |
| Themes | Light, dark and high contrast looked at in rendered pictures. All colours are theme tokens |
| Translations | No new or changed interface text |
| Fixed sleeps, `pr_guard` | None; 0 errors |
| Grant | Four paths outside it, each named and explained in the handoff. The status bar and the button icons follow from the outcome |

## Tests

```text
tab_file_name_ui_tests, 100 %     Totals: 8 passed, 0 failed, 0 skipped, 0 blacklisted, 20270ms
tab_file_name_ui_tests, 150 %     Totals: 8 passed, 0 failed, 0 skipped, 0 blacklisted, 18156ms
```

A first run failed in `unusualNamesShowAsWritten`, because my temporary folder made the 166-character name exceed the Windows path limit. With a shorter folder it passes.

Mutations of `ui/Main.qml`, each on its own:

| Change | Result |
|---|---|
| The bar always names the viewer's photo | fails, `theBothViewNamesWhatThePreviewShows` |
| Title cut at its end | fails, `unusualNamesShowAsWritten` |
| The name never moves into the tab | fails, `theBarsNameThePhotoInEveryWindow` |
| The buttons never become icons | fails, `theBarsNameThePhotoInEveryWindow` |
| The status bar doesn't name | fails, `theNameStaysWhereverTheBarsAre` |
| The status bar names as well | fails, `theNameStaysWhereverTheBarsAre` |
| The name's room depends on the name | fails, `tabsKeepTheirPlaceWhileStepping` |
| The active tab is never scrolled into view | fails, `theBarsNameThePhotoInEveryWindow` |
| Scroll reset removed | **survives**, also `input_ui` (note 3) |
| The tab's accessible description removed | **survives** (note 2) |

## Fit with the other pull requests (`git merge-tree`)

- With PR 79 (`73788b063d8c26dbccfe002004db8a9a9b417ae2`): one conflict, the include line in `CMakeLists.txt`. Both lines stay.
- With PR 59 (`f0fa213a2918d0251bfe762aff73603a719d7afc`) and with `main`: none. After PR 59 `shownFile` can use `previewItem`, as the handoff says.

## Unverified

- A real display, Direct3D rendering and a real screen reader. The accessibility tree was read through Qt.
- PR 59 together with this change. What it fixes is read from its diff, not run.
- `input_ui`, `folder_grid` and the full suite. The hosted Windows and Linux jobs were still running when I looked.
- `main` was not built. What it shows is read from its code.
