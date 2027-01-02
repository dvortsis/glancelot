# KEPT-FILES-CLEAR: review of how the list keeps the focus in sight

**Verdict: APPROVED**, also after the runs. Nothing blocking. One new test doesn't prove what it names and is to be repaired in the follow-up, pull request 172 (see "After the runs").

- Reviewed: `git diff 0c6b0473380f854ede212379b6733dd4612ff359 0cb74c7a43ed138be3e0a9cc39fa5ec76f5d29a5` (`ui/RestartReport.qml`, `tests/restart_report_ui_tests.cpp`), pull request 154.
- By reading, with the public source of Qt 6.8.3 (`qquickitemview.cpp`, `qquicklistview.cpp`, `qquickflickable.cpp`) for what the list does.
- The reviewer ran nothing. The runs came after the first version of this document.

## After the runs

| Run | Result |
|---|---|
| `0c6b0473`, without the fix, Linux and Windows | `itFitsASmallWindowWithLargeText`, row "200 %, large targets and longer texts", red on both: "Put back" had the focus and was out of sight |
| `0cb74c7a`, with the fix, Linux and Windows | green on both, that row included |
| U26: the list's `onHeightChanged` taken away | `aResultLeavesTheFocusInSight`, row "a button", red, as it should be; row "the row" green, as expected |
| U25: the step to the row by index taken away | `aButtonComesIntoSightWithTheFocus` **stays green** |

- **The older row is enough proof for the commit as a whole.** The same check was red before and is green after, on both systems, in the case that was reported.
- **It doesn't prove the step by index.** The commit changes three things for a button: it finishes the pending layout first, goes to the row by index, and remembers the button and aligns it again when a height changes. The runs don't tell which of them cured the older row, and U25 wasn't run against that row. The first version of this document called the estimate the cause. That is a reading of Qt's source, not a result.
- **What the green U25 means.** In that test either the row already had its real place, because Qt creates entries up to 320 pixels outside of the list in advance, or the remembered button was aligned again afterwards. It doesn't show that the step is never needed: for a current row that Qt doesn't count among its visible ones, `positionAt` works with an average height, and nothing promises a change of height afterwards that would correct it.
- **The product code can stay.** The step does nothing while any part of the row is in sight, and the button is measured after it in any case. Without a need it costs nothing, and I found no case in which the new code ends worse than the old one. What remains possible is a button that is cut off after a far jump, which the old code had too. No file is at risk.
- **For pull request 172:**
  1. Repair `aButtonComesIntoSightWithTheFocus`: a long list with entries of different heights, scrolled far away from the current row, and a check before Shift+Tab that `itemAtIndex` of that row gives nothing. It has to be red with U25. If no such test gets red, take the step out or say that it is only a precaution.
  2. Run U25 against `itFitsASmallWindowWithLargeText` too, so that it's known what cured that row.
  3. Take the first point under "Not blocking" along. It concerns the same far jump.

## What was checked

1. **`reveal()`, `revealButton()`, `showButton()`.**
   - By Qt's source, a current row that isn't among the visible ones stands at an estimate and moves with a later layout. The old code measured the button once and then forgot it. `positionViewAtIndex` first makes the row a visible one, so the button is measured at its real place. The runs don't prove this part (see above).
   - Row above, below or far away: it comes to the nearer edge, then the button is aligned. Qt limits its own step by an old estimate of the end, but the `contentY` after it makes up for that.
   - Row higher than the list: the button that has the focus wins. When the row itself has it, its beginning does.
   - Rebuilt list: `put()` either sets `toReveal` to -1 or goes through `choose()`, which clears the button. A button that was destroyed becomes null, and a late call then stops at `index !== list.currentIndex` or shows the current row.
   - No endless loop: for the same sizes a repeated call ends at the same place, and `Qt.callLater` joins the calls. Setting `contentY` calls it again only if Qt's estimate of the content's height changes the window's height, and that ends once the entries exist or the window has its greatest height (`UiDialog.qml:47`).
   - No fight with the person: wheel, touchpad and touch emit `movementStarted`, and the scroll bar now clears `toReveal` on its press. The arrow keys inside a high row already did.
2. **The list's `onHeightChanged`** acts only with the focus in the list (a list view is a focus scope). While the window opens, `put()` has set `toReveal` to -1 and `begun` is false, so it still opens at its beginning.
3. **A press on a partly visible button** works. Its row is already visible, so `ListView.Visible` doesn't move anything, and the list moves only by the hidden part of the button. The pointer therefore stays inside the button, at the top edge and at the bottom edge, and the release counts.
4. **Keyboard and screen reader.** The order of the tab stops is unchanged. Backwards goes through the last button to the first and then to the row from its beginning, forwards the reverse. A focus set by a screen reader takes the same way.
5. **Tests.** No fixed waits. `aResultLeavesTheFocusInSight`, row "a button", needs the new `onHeightChanged`, and U26 confirms it. `aButtonComesIntoSightWithTheFocus` aims at the estimate but doesn't notice when the step is missing (U25).
6. **QML by eye.** Ids, signals and the handlers' scope are right, and there is no new binding loop.

## Not blocking

- **`ui/RestartReport.qml:659`: an entry above can still push the button down.** A wrapped note, text or folder entry that is only created by the jump, in sight or just above it, can get its final height one layout later. Qt makes up for that only when it is the first entry that exists and ends above the visible part. Otherwise everything below it moves down, and only the open row's own height calls `reveal()`. Example: scroll up with the wheel until the open row is far below, then press Shift+Tab from Close; the button may be cut off by some lines until the next key. Read from Qt's source, not seen. Smallest fix: `onHeightChanged: if (open || list.activeFocus) Qt.callLater(flow.reveal)`. It doesn't work against a person who scrolls, because `toReveal` is -1 then.
- **`tests/restart_report_ui_tests.cpp`, row "the row" of `aResultLeavesTheFocusInSight`** passes without the new `onHeightChanged` too (U26): the row's beginning stays at the upper edge when the list loses height below. It is a guard against a later mistake, not evidence for this fix, and the handoff should say so.
