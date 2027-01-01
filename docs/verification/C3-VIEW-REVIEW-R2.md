# Second review: C3 part 2, photos side by side (PR 157)

**Verdict: CHANGES REQUIRED.** Two points block. Each has a small fix, and each makes one of the packet's own tests fail.

- Reviewed: `git diff 91c770f6 fa7cb954863515f94a87879138e45aaddd4e8528` (10 files, +281/-51), and the merge `91c770f6` itself. The first review, [C3-VIEW-REVIEW.md](https://github.com/dvortsis/glancelot/blob/claude/review-c3-view/docs/verification/C3-VIEW-REVIEW.md), read `baa539ad`. Another reader has part 1.
- Method: reading only, by a reader who saw neither round before. Nothing was built or run, so every result below comes from the source. The packet's own runs were still queued.
- Taken as decided by the lead: the star, flag and label commands stay in `notNow` until the packets are joined, and a held Esc is one step in every view.

## Blocking

### 1. Alt+C in the info panel's own window leaves the keyboard there (ui/Main.qml:565)

`focusContent()` brings the main window to the front only `if (!active)`. The info window belongs to the main window, and Qt counts the main window as active while such a window has the keys. The repository says so itself: the comments at ui/Main.qml:390 and :686, and tests/b1_followup_opened_ui_tests.cpp:1129. So `active` is true exactly when it matters, and `requestActivate()` never runs.

Scenario: put the info panel in its own window, select two photos in the grid, click the info window, press Alt+C. The comparison begins and the keys stay in the info window. Left, Right, Delete, L, W and Esc work, because that window has the same key table. Tab, Enter and the menu key don't reach the photos, and a held Z isn't let go, because the release goes to the other window.

The handoff says "Alt+C there brings the keyboard to the photos". `keysInTheInfoPanelsWindowMeanTheComparison` checks it at tests/compare_panes_ui_tests.cpp:464 and would wait there for a pane with the focus until its time is up.

Fix: call `requestActivate()` without the condition, as the first review asked. Suggestion for the test: `h->window->isActive()` is always true there, so compare `QGuiApplication::focusWindow()` with the window instead.

### 2. A held Esc still goes on in the grid (ui/PhotoGrid.qml:894)

Only the two window shortcuts got `autoRepeat: false`. The grid takes Esc before them: it accepts the `ShortcutOverride`, and `Keys.onPressed` doesn't ask for `isAutoRepeat`.

Scenario: select two photos in the grid, compare them, hold Esc. The press ends the comparison and the keyboard goes back to the grid. The next repeat clears the selection, and the one after that leaves the grid for the photo (:993). This is the usual way into a comparison, so point 9 of the first review is still open in its main case. Nothing is lost but the selection, which the handoff promises to bring back.

`aHeldEscapeEndsOnlyTheComparison` (tests/compare_panes_ui_tests.cpp:271) sends ten repeats and expects the grid with two selected photos, so it fails.

Fix: at the top of the grid's `Keys.onPressed`, above the branch for the filter (:902), accept a repeated Esc and do nothing. Further down, a held Esc would still clear the filter, then the search, then the selection. For "one step in every view", the handlers in ui/FolderTree.qml (:329, :657) need the same. Neither file is in the grant, and PRs 134 and 144 change `PhotoGrid.qml` too.

## Not blocking

1. **Marks in the filmstrip hold the bars until they are undone (ui/Filmstrip.qml:13).** The strip lets go after a plain click, when a comparison begins, when the folder or the number of photos changes, and when it is switched off. But Esc doesn't clear the marks, and neither does going to another photo with the arrows. So two marked photos keep all bars up, full screen included, until somebody finds out how to undo them. Let Esc clear the marks first.
2. **The notice for a command that doesn't work now shows only in the main window.** Closing the info window during a comparison is such a command, so it stays open, and the reason appears in the other window.

## The join recipe for C2A (PR 134)

Checked against `4c7e80f3`. The branch has one commit more by now, `1ce4380f`, which changes nothing that the recipe uses.

Steps 1 to 4, 6 and 7 are right: `markShown` never asks `settled`, `changed` also comes when the comparison ends, and `previewState` is about the open photo. The count of 65 is right (51 here, 54 there, both over 40), and so is the list of conflicts. Three things are missing. They belong to the commit that joins the packets and don't hold up this PR.

1. **A search for the next unreviewed photo ends the comparison.** Press N in a large folder, then Alt+C before it has found one. `onUnreviewedFound` (ui/CullingBar.qml:66 there) opens the photo whenever the grid doesn't have the keys, and it doesn't have them during a comparison, not even if N was pressed in the grid. `follow()` doesn't stop the search, because the open photo is still the same. Add `&& !host.comparing` there, and the same for `onNoneUnreviewed`.
2. **The hidden "what the key did" moves the notices.** With `allowed` false (step 5), `feedback.wanted` (:257 there) becomes true after every mark. It shows behind the comparison, and `noticeFloor` lifts the notices above it for 1.2 s. Add `&& !bar.host.comparing` to `wanted`.
3. **`marksOf()` alone doesn't know all stars (step 5).** Stars that are only inside a photo are known for the photo that was selected, and for the others only after the first mark in the folder. The sidecars are read for the open photo's folder only. The grid fills that gap with the rating of its own row. A pane has none, so its caption would show no stars until somebody selects it. Have the marks of all compared photos read when the comparison begins, and test it with a rating inside the file.

## Read and found right

- **Keys in the info window.** `compare` outranks the commands for files there too, so Delete and Backspace take the photo out. Text fields, dialogs and the folder tree still come first. With one such window, exactly one of the two copies of a shortcut is live, so nothing runs twice. Delete after the end asks first, as always.
- **Esc.** One press still does its step everywhere: dialogs, menus, full screen, arranging, a pending two-key shortcut. Nobody is trapped.
- **A two-key shortcut for "remove this photo".** Delete and Backspace always resolve to that command while photos are compared, in both files, and never to the file command. While the second key is awaited, Delete does nothing.
- **The open photo, dropped or opened by dialog,** goes to the selected place or ends the comparison, as described. Enter on it reads nothing again and brings its view back.
- **Zoom steps and a held Z** use another shown photo if all move together, and do nothing if the selected one is on its own and isn't shown.
- **A start that is refused** restores the view and says so. Arranging panes ends.
- **Screen readers.** Panes are items of a list with name, selected state and order. "Copied" is announced, also the second time. Nothing in the panes is read twice by construction. Not tried with a screen reader.
- **The merge `91c770f6`.** One conflict, the `Job` struct. Both new fields are kept and both are used.
- **The tests.** Apart from the two above, each new one can fail for the reason in its name, `starsWaitUntilTheyMeanTheSelectedPhoto` included. Waits have a deadline of 15 s and no result depends on speed. The two fixed waits assert that nothing happens. One window, and about 100 s for 34 functions by estimate.
- No error of compiling or of QML was found in the changed lines, and the new text is in `glancelot_en_XA.ts`.

## Unverified

Everything that needs a build or a run: the tests, the time they take, the focus between two real windows on Windows and Linux, and what a screen reader says.
