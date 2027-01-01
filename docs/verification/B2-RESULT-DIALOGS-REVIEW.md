# Review: the order of the result dialogs

## Head `cfeda6a6244ac6a31f6d998f8810a39d88cec4b2`

**APPROVED**, by reading only. Reviewed: `git diff 777e6343 cfeda6a6`. This head has no run results yet, which is an open item for the lead.

### `list.begun` in `ui/RestartReport.qml`

It can't stay false while the window is open. `UiDialog` emits `initialFocusGiven` each time Qt emits `opened`, whatever the list holds and whoever has the focus. With the Basic style there is no opening animation, so this happens before `open()` returns, and nobody can move in the list before it.

| Way of opening | Result |
| --- | --- |
| The notice, the menu, the full journal | All go through `show()` and `dialog.open()` |
| The window is open already | The list is only read again. `begun` stays true |
| Another window is opened by the closing of this one, or this one again at once | Right. `begun = false` is the first line of `onClosed`, and `flowClosed()` the last |
| A small window | The size plays no part |
| The list is empty at first and filled later | `begun` doesn't depend on the entries. The focus stays on Close, and a later move of the person scrolls |
| The folder tree in its own window | The dialog belongs to the main window. When that gets the keyboard, the focus is on Close already, not on a row |

The first focus goes to the row itself, never to one of its buttons, so `revealButton` needs no such condition. A click and the arrow keys scroll through `choose()`, without `begun`.

### Tests

| Test | Result |
| --- | --- |
| `itOpensAtItsBeginning` | Fails without the condition (Z85): the row had the focus at the closing, so it gets it first at the next opening. The last check shows that the same focus does scroll in this window, so the first check isn't empty |
| `itFitsASmallWindowWithLargeText` | Can still fail. It now asks once after the layout, without waiting for a better answer |
| `everyRowOfALongListIsInReach` | Can still fail: if Home leaves out the heading, or if the first entry doesn't exist, the answer is no |
| `nothingIsDrawnOutsideOfTheList` | Can still fail. Only the start is different; the 24 steps that look at the pixels are the same |
| `aLaterResultJoinsTheListBeforeIt` | Fails if only the title is announced (Z86). The title and the text are both up to date when they are said |

### Not verified

Anything by running, and the fail-before runs Z68 to Z86. Z85 was seen to fail only in `itFitsASmallWindowWithLargeText`, as the handoff says, not yet in the new test.

## Head `777e6343f2cc6d2fc959f8b1780adbca253572bf`

**APPROVED**, by reading only. Reviewed: `git diff b60f529f 777e6343`. The finding that was sent to the lead is dealt with, and nothing new blocks. This head has no run results yet, which is an open item for the lead.

| Point | Result |
| --- | --- |
| `ui/DetachedPaneHost.qml`, the condition on the focused item | Right. Only the window with the keyboard has such an item |
| `ui/Main.qml`, the line for a button of a pane's own window | Right for all four panes: the same values that `DetachedPaneHost.qml` sets. It does nothing once the keyboard is back in the main window, and nothing for a dialog there |
| `ui/Main.qml`, the line for something that belongs to no pane | Right. It does nothing while a dialog is open, so a command from the command search keeps its target |
| `theWindowWithTheKeysGivesTheTarget` | Can fail. Z82 breaks the row "grid", and by reading "divider" and "photo" too. Z83 breaks only "divider". So "photo" guards the first condition only |
| What that test touches | Only its own generated folder. The question about the deletion is opened and closed, never confirmed; the paste copies one file between two folders in there |
| The announcement of an open list | Right. It says the new title, and the check fails without the line (Z84) |

Note, doesn't block: if every item failed, before and now, the title is the same as before, so the announcement doesn't say that the list grew. Adding `resultsDialog.message`, which has the number, would.

### Not verified

Anything by running, and the fail-before runs Z68 to Z84. No test reaches the line for a button of a pane's own window, as the handoff says.

## Head `b60f529f30286c3cf73e51ac6c812107fe7050bd`

**CHANGES REQUIRED**, by reading only: one finding about this round was sent to the lead, with a small fix. Everything else is good: R1, the five notes and the left-over sentence are dealt with. Reviewed: `git diff 272af9aa b60f529f`. The verdict on `272af9aa` is below. This head has no run results yet.

| Point | Result |
| --- | --- |
| R1, the folder tree in its own window | Fixed. Who had the keyboard is noted when the dialog opens, before Qt moves the focus. By reading, the test can pass now, and fails without it |
| Note 1, a later result joins the list | Right for a list that waits and for one that is open. See below |
| Note 2, the second list and a pane in its own window | Fixed: an open dialog is looked at again in the next turn. It has no test, as the handoff says |
| Note 3, the sentence | True for a file and for a folder |
| Note 4, the test lets a batch end | Right. Without the words in `onFinished` it fails now |
| Note 5, the question behind the results | Fixed. It gets the keyboard after the list, on Cancel |
| The left-over sentence | Right in the program, the catalog and the tests |
| Translations | The same 122, 19 and 147 texts, complete, none left over |

### A result that joins an open list

- **Seen:** the title and the line above the list count it at once ("Moved 1 of 2 items" becomes "Moved 2 of 4 items"). New rows come last, so in a long list they can be out of sight. If everything went well, the title is the only sign, which the handoff says in decision 21.
- **Focus:** it stays on Close. Opening a dialog that is open does nothing, and the list isn't where the focus is. If the question about the second deletion was in front, the focus goes back to Close when that closes.
- **A list that was closed** isn't joined: the next result starts a new one.
- **The counts** are right in each order, because both numbers are carried on together.

Note, doesn't block: a screen reader isn't told that an open list grew. Smallest fix, in `onFinished` of `ui/DeleteFlow.qml` before `resultsDialog.open()`: `if (resultsDialog.visible) failureList.Accessible.announce(resultsDialog.title)`.

### Tests

The new ones can fail, as the handoff's Z73 to Z81 say. Z76 and Z77, which the handoff doubts, should be red off screen, by reading: the command runs in the same turn in which the other window is only asked to come to the front. No fixed sleeps, and every deadline is 10 s. Files are touched only inside the folder of the test.

### Not verified

Anything by running, and the fail-before runs Z68 to Z81.

## Head `272af9aaef97fc061e23b81aa9602d27996fb18c`

**CHANGES REQUIRED**, by reading only, for one small point that isn't about the result dialogs: the keyboard doesn't go back to a folder tree in its own window, and by reading, the new test for it can't pass. The order of the two lists and the new sentences are good, except for one sentence, see note 3.

PR 129, `claude/b2-slim-b3-report`, `git diff 66fef92c 272af9aa`. The review before is `B2-SLIM-B3-REPORT-REVIEW-LAST.md` at `66fef92c`. Nothing was built or run. This head has no run results yet, which is an open item for the lead and not a reason for the verdict. What Qt does was read in the source of 6.8.3. One finding was sent to the lead.

## To change

**R1. `focusBack()` looks at `focusRegion` too late** (`ui/Main.qml:561`, `:156`; `tests/restart_report_ui_tests.cpp:1087`).

| Step, with the folder tree in its own window | Where |
| --- | --- |
| The main window keeps a focused item of its own, normally the photo | `focus: !app.gridMode` on the canvas; every `focusContent()` sets it again |
| The kept-files window opens, the main window becomes active, and `focusRegion` stays "tree" | `onModalOpenChanged` |
| It closes. Before `closed` is emitted, Qt gives the focus back to the content of the main window, so to the photo. The grid gets it a moment later, when it is enabled again | `QQuickPopupPrivate::finalizeExitTransition` |
| `onInputFocusItemChanged` sets `focusRegion` to "canvas" or "grid". Unlike `keysHost`, this has no check for an open dialog | `ui/Main.qml:153` to `:156` |
| `focusBack()` runs afterwards, finds "canvas", and calls `focusContent()` | `ui/Main.qml:563` |

- So note 3 is solved only when the main window has no focused item at all. In the usual case the keyboard goes to the photo or the grid, as it did before this commit. Nothing is worse than before, but the handoff says otherwise.
- **By reading, the test can't pass its last line.** The case before it leaves the focus on the photo. `setTreeVisible(true)` only queues the focus for the tree, and `detachPane()` moves the tree at once when the settings file is free, so the main window never loses the photo as its focused item.
- A tree inside the main window isn't affected: there Qt gives the focus back to the tree itself.

Smallest fix, in `ui/Main.qml`: remember it when the dialog opens.

```qml
property bool treeHadKeys: false // when the dialog opened; closing it first gives the focus to this window's own pane
// in onModalOpenChanged, first thing:
if (modalOpen) treeHadKeys = focusRegion === "tree"
// in focusBack():
if (!treeHadKeys || !treePanel.visible || !item) { focusContent(); return }
focusRegion = "tree" // right already before the other window is active
// then focusDetachedPane("tree") and forceActiveFocus(), as now
```

The test can stay as it is. The alternative is to take note 3 and its test out again, because that note didn't block.

## Two lists, one after the other

| Question | Result |
| --- | --- |
| Can a waiting list be lost? | Not by Escape, the button, the window's question, a change of view, or a cancelled batch: every way of closing emits `closed`, and that shows the other one. Only by a third result, see note 1 |
| Shown twice? | No. `resultsWait` is cleared before the dialog opens, and both sides do it in one step |
| Blocked for good? | No. `otherResults` and `resultsOpen` follow the dialogs themselves. Neither dialog is destroyed before the window is. If the first is closed while the question is open, the end of the question shows the second |
| Both wait behind the question | The paste's list comes first, then the deletion's, then the small notices and a waiting paste |
| Over the question before closing | Neither list opens there |
| Over the kept-files window | That window doesn't open by itself over a list. A list can still open over it when a batch ends, as before this commit |
| Closing the window | The question names a list that waits. One that holds only what Stop left behind doesn't bring up the question, by the rule that already existed. After "Stop and close", both sides use the same rule, so the window can't hang between them |
| Focus | "Close" is the only button of both and has the focus. `keepFocus()` runs after a `focusContent()` that is still queued, so the second dialog keeps it. With a pane in its own window see note 2 |
| A key or click meant for the first | A held Enter or Space does nothing in the second, and neither does the rest of a double-click. A second press of Enter, or Escape held down, closes the second too. That was so with both on top of each other |

## Sentences

- "What you pasted last wasn't copied yet." and "… moved yet." are true in each state in which they appear: a paste that waits for its dialog, also one that comes back because it couldn't be recorded, and also after an earlier paste that went well.
- The sentence for a link is true for each message that leads to it.
- The sentence for something that couldn't be checked fits a file, but not every folder, see note 3.
- **Reasons:** the two constants are the ones that the core puts into its messages. No pattern matches the message of another.
- **Translations:** the three files have 122, 19 and 147 texts. Each is in the catalog once, none is unfinished, none is left over.

## The left-over sentence

"Nothing was moved to the Recycle Bin yet." is just as easy to correct, without new logic:

| File | Change |
| --- | --- |
| `ui/DeleteFlow.qml:41` | `qsTr("The last move to the %1 hasn't started yet.")` instead of `qsTr("Nothing was moved to the %1 yet.")` |
| `translations/glancelot_en_XA.ts:325` | The same source with `&apos;`, and `[Thé làst mõvé tõ thé %1 hàsñ&apos;t stàrtéd ýét.]` |
| `tests/operation_journal_ui_tests.cpp:818`, `:934`, `:935` | Look for "The last move to the" instead of "Nothing was moved to the" |

The title "Nothing was moved to the Recycle Bin" of the results is another text. In its own dialog it is clear. In the question it has the same weakness after an earlier deletion, and can stay.

## Tests

| Test | Can it fail? |
| --- | --- |
| `resultsAreShownOneAfterTheOther` | Yes: on the order, on the question and its text, and on the focus. But see note 4 |
| `whatStoppedByItselfIsShownBeforeTheWindowGoes` | Yes: on the second list opening too early |
| `noDialogOpensOverAnother` | Yes, for the paste |
| `whatIsSaidAfterTheWindowClosed` | Yes, on both changed sentences |
| `theKeyboardGoesBackToATreeInItsOwnWindow` | By reading, it can't pass, see R1 |

No fixed sleeps, and every deadline is 10 s.

## Notes, none blocks

1. **A third result can replace a list that nobody has read** (`ui/DeleteFlow.qml:295`). This needs the folder tree in its own window: its row menu still works while a list is open in the main window, so another folder can be moved to the trash. `onFinished` then replaces `failures`. If that second move goes well, an empty list opens later. Only a report is lost, never a file. Smallest fix: while `resultsWait` is set, add the new failures and the new count to the old ones, and decide by the combined list.
2. **With the grid or the photo in its own window, the second list can lose the keyboard** (`ui/Main.qml:2266`), when the deletion's list closes first. `focusContent` is queued before the paste's list opens, and then brings the other window to the front. No key does anything wrong there. Smallest fix, as in line 1541: `Qt.callLater(() => { if (!app.modalOpen) app.focusContent() })`.
3. **"Its path couldn't be checked. Make sure you can open it" misleads for a folder** in which one folder can't be read (`ui/RestartReport.qml:399`). The folder itself opens, and the next try fails again. The last review suggested these words, and they went too far. One text for both: "because not all of it could be checked. If it's a folder, make sure you can open every folder in it, then try again."
4. **`|| flow.otherResults` in `onFinished` has no test** (`ui/DeleteFlow.qml:307`). The test sets `resultsWait` by hand, and in the other test the question is open. Without these words every test stays green. Smallest fix: let the test set `executionId` and emit `fileOperations.finished(id, list)`.
5. **Older, next to this change:** `offerAgain()` in `ui/DeleteFlow.qml` can move the focus to Cancel in a dialog that the paste's list covers. `if (questionOpen || otherResults) focusWaits = true` is enough, because `showWaiting()` does the rest.

## Not verified

- Anything by running, on Linux or Windows, R1 included: it follows from the code and from Qt's source. If the run shows `theKeyboardGoesBackToATreeInItsOwnWindow` green, R1 needs another look.
- The fail-before runs Z68 to Z72 of the handoff.
- The order in which the two handlers of note 2 run.
