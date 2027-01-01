# KEPT-FILES-CLEAR: review of how the list keeps the focus in sight

**Verdict: APPROVED.** Nothing blocking.

- Reviewed: `git diff 0c6b0473380f854ede212379b6733dd4612ff359 0cb74c7a43ed138be3e0a9cc39fa5ec76f5d29a5` (`ui/RestartReport.qml`, `tests/restart_report_ui_tests.cpp`), pull request 154.
- By reading, with the public source of Qt 6.8.3 (`qquickitemview.cpp`, `qquicklistview.cpp`, `qquickflickable.cpp`) for what the list does.
- **Unverified:** nothing was compiled or run. The logs of the run at `0cb74c7a` and of the run with the fix taken out were still empty. The verdict needs both: the first green, the second red in the new tests.

## What was checked

1. **`reveal()`, `revealButton()`, `showButton()`.**
   - The cause is right. Qt places a current row that isn't among the visible ones by an estimate, and moves it with the next layout. The old code measured the button at the estimate and then forgot it. `positionViewAtIndex` first makes the row a visible one, so the button is measured at its real place.
   - Row above, below or far away: it comes to the nearer edge, then the button is aligned. Qt limits its own step by an old estimate of the end, but the `contentY` after it makes up for that.
   - Row higher than the list: the button that has the focus wins. When the row itself has it, its beginning does.
   - Rebuilt list: `put()` either sets `toReveal` to -1 or goes through `choose()`, which clears the button. A button that was destroyed becomes null, and a late call then stops at `index !== list.currentIndex` or shows the current row.
   - No endless loop: a repeated call ends at the same place, `Qt.callLater` joins the calls, and the list's height follows `contentHeight` only while the window isn't at its limit, where nothing has to scroll.
   - No fight with the person: wheel, touchpad and touch emit `movementStarted`, and the scroll bar now clears `toReveal` on its press. The arrow keys inside a high row already did.
2. **The list's `onHeightChanged`** acts only with the focus in the list (a list view is a focus scope). While the window opens, `put()` has set `toReveal` to -1 and `begun` is false, so it still opens at its beginning.
3. **A press on a partly visible button** works. Its row is already visible, so `ListView.Visible` doesn't move anything, and the list moves only by the hidden part of the button. The pointer therefore stays inside the button, at the top edge and at the bottom edge, and the release counts.
4. **Keyboard and screen reader.** The order of the tab stops is unchanged. Backwards goes through the last button to the first and then to the row from its beginning, forwards the reverse. A focus set by a screen reader takes the same way.
5. **Tests.** No fixed waits. `aButtonComesIntoSightWithTheFocus` aims at the estimate. `aResultLeavesTheFocusInSight`, row "a button", needs the new `onHeightChanged`: the button stands at the lower edge, and the status line takes that edge away.
6. **QML by eye.** Ids, signals and the handlers' scope are right, and there is no new binding loop.

## Not blocking

- **`ui/RestartReport.qml:659`: an entry above can still push the button down.** In a larger window, a wrapped note, text or folder entry that is only created by the jump can get its final height one layout later. Qt then moves everything below it, and only the open row's own height calls `reveal()`. Example: scroll up with the wheel until the open row is far below, then press Shift+Tab from Close; the button may be cut off by a line or two until the next key. Read from Qt's source, not seen. Smallest fix: `onHeightChanged: if (open || list.activeFocus) Qt.callLater(flow.reveal)`. It can't work against a person who scrolls, because `toReveal` is -1 then. It can follow later.
- **`tests/restart_report_ui_tests.cpp`, row "the row" of `aResultLeavesTheFocusInSight`** should pass without this fix too: the row's beginning stays at the upper edge when the list loses height below. It is a guard against a later mistake, not evidence for this fix, and the handoff should say so.
