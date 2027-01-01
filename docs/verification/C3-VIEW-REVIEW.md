# Review: C3 part 2, photos side by side (PR 157)

**Verdict: CHANGES REQUIRED.** Four points block; each has a small fix.

- Reviewed: `git diff bd9e802e32fe09088f07ebc1f00863feef53ab9f baa539ad7ac4cc43f3065daa6b539c8c3b9392a6` (16 files, +1532/-32), against `docs/contracts/COMPARE-PANES.md`, `docs/handoff/C3-HANDOFF.md` and the lead's decisions. Part 1 (PR 156) has its own review.
- Method: reading only. Nothing was built or run, so every result below comes from the source. The packet's own runs were still queued.
- Design: read with application-interface-design, design-review, layout-spacing, component-geometry, iconography-ui, motion-ui, responsive-layout and typography-ui.

## Blocking

### 1. `everyCommandHasItsPlace` can't pass (tests/compare_panes_ui_tests.cpp:357)

It looks for a button "Info" inside `topBar`. The only one is `infoButton` in the status bar (ui/Main.qml:2505), and the status bar is hidden while photos are compared (ui/Main.qml:261). `withText()` returns null, so `QVERIFY(info)` fails on every run. The comment above it describes a bar that the window doesn't have. Press a button that is really there, or drop these three lines; the loop above already covers `toggle-metadata`.

### 2. Delete asks to delete the file while the info panel has the keys in its own window (ui/Main.qml:628)

`scopeAllows` allows the `compare` scope only with `keysHost === ""`. Compare is refused while the grid or the preview has its own window, but not while the info panel has one. That window uses the same key table, so there:

- Delete doesn't reach `compare-remove-pane` but the global `delete-selection`, which opens the question to delete the selected pane's file. The window itself still shows the facts of the *open* photo, which can be another one.
- Backspace, W and L do nothing. Right, Left, PgDown and PgUp get the meaning of the canvas: Right replaces the selected photo instead of selecting the next one, and PgDown goes to the next folder, which ends the comparison.

It doesn't take a detour: select two photos in the grid, click the info window, press Alt+C, press Delete. `focusContent()` only calls `compareFlow.focusPane()` (ui/Main.qml:565), which doesn't activate the main window, so the keys stay with the info window.

The question names the file and nothing is deleted without an answer. But the rule is that Delete and Backspace only take the photo out, and the notice, the tooltip and the handoff all say so.

Fix: leave `keysHost === ""` out of the condition. The tree is already excluded by `focusRegion`, and the two other windows can't exist meanwhile. `focusContent()` should also call `app.requestActivate()` while photos are compared. A test with the info panel in its own window belongs to it.

### 3. Photos marked in the filmstrip count as not selected once the strip has hidden itself (ui/CompareFlow.qml:83, ui/Filmstrip.qml:12)

In the photo view, with the normal window frame and the strip not pinned: Ctrl+click two photos, move the pointer onto the photo, look for three seconds, press Alt+C. The strip has gone with the other bars after 2.4 s, because `keepOpen` doesn't know about marks, and a Ctrl+click gives no cell the focus. `chosen()` asks for `strip.visible`, so the answer is "Select 2 to 4 photos in the grid to compare them, or Ctrl+click them in the filmstrip", which is what the person just did. The marks are still there. A second press works, because the first one brought the bars back, which makes it look random.

Fix: `|| (visible && marked.length > 0)` in `keepOpen` (with `visible`, because a strip that was switched off must not keep the other bars up). Then the marks stay in sight and the rule "never use a selection that nobody sees" still holds. `photosAreChosenInTheFilmstripToo` clicks and runs at once, so it can't see this; it needs a step in which the bars would hide.

### 4. A fixed sleep that waits for something to happen (tests/compare_panes_ui_tests.cpp:274)

`QTest::qWait(1500)` before the first snapshot in `nothingIsSavedByIt` hopes that the folder's settings are written by then. On a loaded machine they come later, land in `changed`, and the test fails for no reason. That isn't the case `sleep-ok` is for. Wait for the written value with a deadline, or compare only what a comparison could write (the content mode and the layout). The second wait, line 280, asserts that nothing is written and is fine.

## Not blocking

1. **The photo that is open already, dropped or opened by dialog.** `viewer.open()` with the same path leaves the comparison as it is, and `showCanvas()` then sends the keyboard to the canvas behind, which is disabled (ui/Main.qml:1821, 2630, 574). The person opened a photo and nothing happens. Ending the comparison first in `showCanvas()` solves both. For any other photo the order is right: the comparison ends inside `viewer.open()`.
2. **Commands of packets to come.** `onFile` already lets the star, flag and label commands through (ui/CompareFlow.qml:28), although nothing connects them to the selected pane yet. If the join forgets that, they mark the *open* photo without a word, and `everyCommandHasItsPlace` stays green. Safer: keep them in `notNow` until the join moves them together with its test.
3. **A silent refusal.** When `session.start()` returns false, `begin()` goes back without a notice (ui/CompareFlow.qml:115). Say what to do.
4. **Arranging panes.** `begin()` doesn't end `layoutEditing`, so the arrangement layer stays on top of the comparison, and Escape closes the comparison first.
5. **A two-key shortcut for `compare-remove-pane`.** `firstKeys` decides by `steps.length === 2` (ui/Main.qml:968), so with such a binding plain Delete and Backspace start a chord and take nothing out. They still reach no file.
6. **Screen readers.** The selected pane has no state of its own; only focus tells it, and that is elsewhere while a button of the bar has it. `Accessible.selectable` and `Accessible.selected` on the pane would say it. `compareStatus` is static text, so "copied" and the like aren't announced, unlike the status message it replaces.
7. **`zoom-50`, `zoom-200`, `zoom-400` and holding Z** act on the selected pane's canvas directly. If that pane shows no photo, the linked others don't follow, while `fit` and `zoom-in` do.
8. **Enter on the photo that is open already** decodes it again (`openAlone`), and its zoom isn't restored, because the image isn't ready yet when `onEnded` looks. `viewer.isCurrentImage()` is there for this, as the grid uses it.
9. **Escape held down** closes the comparison and goes on to leave the grid. The cascade is older than this packet; here it is easier to hit.

## Read and found right

- Every command of the registry at this head is in one of the lists, and an unknown one does nothing but say so. Menus, palette, title bar, tool buttons and shortcuts go through `invoke()`. Delete, rename, cut, copy and export take `viewer.compare.activePath` and do nothing while the selected photo isn't shown. The selection of the hidden grid is never used.
- Delete held down takes out one photo, and the last one stays. A Delete pressed just as the comparison begins takes a pane out; just after it has ended, it asks first, as always in the grid.
- Modals and text fields have the keys first; Tab goes from pane to pane and on to the buttons; the context menu opens from the keyboard too; the filmstrip marks with Ctrl+Space.
- The open photo's canvas lets go of its picture, gets it back, and gets its view back. Panes without a photo have no canvas. Panning and zooming run no per-frame work that grows, and no binding loop was found.
- Layout by calculation at 540x360 with 200% text, four photos: about 96 px of height and 268 px of width per photo, and the names stay. Selection shows by ring, bar and colour; nothing in the panes animates but the spinner.
- All new texts are in `glancelot_en_XA.ts`, with a plural form for the number of photos. The icons exist. CMake lists the files and the test.
- The changes to Main, Filmstrip, SettingsDialog and ShortcutCheatSheet change nothing outside a comparison, apart from Ctrl+click and right click in the filmstrip, which are the feature.

## For the joins

**PR 134 (stars and flags). The recipe in the handoff isn't enough: a star would end the comparison.** It lets `shown` and `current` return `activePath` and `settled` return false, "so keyboard advance never moves the viewer". But `CullingController::markShown()` doesn't ask `settled`. With "go on after marking" switched on it calls `viewer.next()` as soon as the key of `current()` equals that of `shown()`, which this recipe makes always true. The viewer then steps and the comparison ends. Leaving `current` at the viewer's own path isn't safe either when the selected pane is the open photo. So guard the `next` function with `!compare.isOpen()`, or call `markShown` with `mayAdvance` false meanwhile. Please correct the handoff, and test it with going on switched **on**.

Further for PR 134:

- All of this has to come in the same join: `shown` from `compare.activePath()` (empty marks nothing), `culling.follow()` on `CompareController::changed`, and the test that 1 to 5 and 0 mark the selected photo and leave the others alone.
- `CullingBar` is inside `previewVisuals`, behind the comparison, and so is its "what the key did" label. Until the captions show the marks, a star key has no visible effect. So the marks in the captions belong to the join, not to a later packet.
- `bar.hasPhoto` also depends on `host.previewState`. Check that it doesn't refuse because of the open photo's state.
- `actual` moves from 1 to Ctrl+1; the comparison's buttons show the live shortcut. `scopeAllows` and `resolveKey` change in both branches without a conflict: keep the `compare` lines before C2A's. Conflicts (`git merge-tree`) are in `CMakeLists.txt`, `viewer_controller.cpp`, `src/worker/main.cpp`, the translations, `ui/Main.qml` (`hideHud` and `statusToast`; both conditions are needed) and `shortcuts_help_tests.cpp` (the count becomes 65).

**PR 147** (keyboard layouts): merges cleanly. Holding Z in a pane uses the same `beginHold`, so try it there once. **PR 144** (hidden files): merges cleanly. The switch in Settings lists the folder again during a comparison; that must neither end it nor change a pane. **PR 141** (`claude/view-05-07`): conflicts only in the include lines of `CMakeLists.txt`; `exact-pixels` is in the lists, and the panes follow `nearest`.

## Unverified

Compiling, all test results and the run time of the new test program; how it looks in light, dark and high contrast, right to left and with large text; smoothness of linked zoom; video memory that is really freed; what a screen reader says; that the keys stay with the info window after Alt+C (blocking point 2; the plain way, clicking that window during a comparison and pressing Delete, follows from the condition itself); where the keyboard goes in point 1 of the second list.
