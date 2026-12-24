# INFO-PANE-FIX review

**Verdict: CHANGES REQUIRED** (one test; the product code can stay as it is)

- **PR:** [#79](https://github.com/dvortsis/glancelot/pull/79), head `73788b063d8c26dbccfe002004db8a9a9b417ae2`
- **Compared with:** `origin/main` `ae63f0558cf7a29762f4fbb64b61e964b8cfbe45`
- **Built and tested:** `b63ea5fcc0bff2655ec453949b304bfd9ca84777`. The head moved during the review. `git diff b63ea5f 73788b0` changes only the handoff, so every result holds for the head.
- **Reviewer:** fresh session that worked on neither the packet nor its base. Windows 11, Qt 6.8.3, MSVC 2022, offscreen platform, software renderer.
- **Read:** `AGENTS.md`, the queue row, the handoff, the diff and its neighbours, and the design-review, application-interface, responsive, spacing, typography, icon and geometry skills.

Info, the I key and the close button now work on a new profile, and a saved layout comes back after a restart. The block is that one acceptance test usually passes without its fix.

## Blocking

### The word-wrap test usually passes when the wrap fix is missing

`longValuesWrapBetweenWords`, `tests/info_pane_ui_tests.cpp`, from line 167. I put the base's `ui/MetadataHud.qml` back and ran the author's program:

```text
base file, author's test, no pictures: Totals: 3 passed, 0 failed, 0 skipped, 0 blacklisted, 2090ms
base file, author's test, no pictures: Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 2139ms
base file, author's test, no pictures: Totals: 3 passed, 0 failed, 0 skipped, 0 blacklisted, 3659ms
base file, author's test, with pictures: Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 4414ms
```

`Text.WrapAnywhere` put back by itself also passed, in both runs. So four of five runs without pictures missed the defect. The two runs that saved pictures both caught it.

- **Likely cause:** after `resize` the test waits for the pane's width and for more than one line. The value already has two lines from the width before, so nothing waits for the value itself to get its new width. Of the three widths only 300 px is known to break inside a word, so an old width there hides the defect. Saving a picture forces the layout. I did not catch the old width in the act.
- **Fix:** wait until the value's own width has followed the pane (measured: 220 px in a 260 px pane, 260 px in a 300 px pane). Then show the failure on the base several times without `GLANCELOT_INFO_PANE_EVIDENCE`.

The product change itself is right: with it, lines end between words at all three widths.

## Not blocking

Line numbers are those of `ui/Main.qml`.

1. **A preset or a reset does not always set the inspector to its saved value**, as the handoff says it does. Open it with I while the layout is locked, unlock, then reset:

   ```text
   locked, I:                pane OPEN   button ON  saved closed
   unlocked:                 pane OPEN   button ON  saved closed
   then reset:               pane OPEN   button ON  saved closed
   then the Default preset:  pane OPEN   button ON  saved closed
   ```

   `onInspectorSavedChanged` (line 216) runs only when the saved value changes, and here it was closed all along. The next press of I puts it right.
2. **A frozen inspector that the user closes is open again after a restart.** The handoff lists this as a decision: the frozen layout keeps its saved state. It departs from "closed stays closed until Info is pressed", so the lead should confirm it.
3. **An older profile whose layout has the pane on opens the inspector at the first start.** Before, it needed I as well. Closed once, it stays closed (three starts checked).
4. **In the Grid view, and in the Both view while the grid has the keys, I searches for a file name** ("i: No matches"), as the grid does with every letter. In the Grid view the Info button is hidden too, so only command search or the pane's close button works there. This is not from this PR.
5. **With the inspector in its own window**, the first Escape in the main window changes the hidden docked state and shows nothing. Not from this PR.
6. **Two guards have no test that needs them.** Removing `!paneLayout.locked && !pane.frozen` (line 222) changes no result, because `PaneLayout` refuses the change itself. Removing the button's new `Qt.binding` on a click changes none either.

## The questions asked

| Question | Result |
|---|---|
| New profile | Closed at the start; I, Info, the close button and Escape work, also with a locked layout |
| Saved open or closed, restart | Kept. Also checked in the app's own order, with the layout loaded before the window: open, closed, open |
| Closed by the user | Stays closed; notes 2 and 3 are the exceptions |
| Own window | Info and its close button bring it back closed; I then opens it docked. With a locked layout the window stays, and the button stays on |
| Left, right, top, bottom | Opens there; the photo gets the rest |
| Button and pane agree | In every state above |
| Photo view, full screen, frameless, Both with the photo focused | I opens and closes it |
| Covers the photo | No, it is always beside it. At 540 px the photo keeps 220 px |
| Bars hide and show | The inspector stays in place and its column stays filled |
| Themes | Light, dark and high contrast looked at in rendered pictures, with the inspector open. All colours are theme tokens |
| Screen reader | The button reports the checked state (author's test) |
| Blank IPTC keyword | No longer hides the XMP keywords; the row stays listed as before |
| Translations | No new or changed interface text |
| Fixed sleeps, `pr_guard` | None; 0 errors |
| Grant | `src/app/metadata_parser.cpp` and `tests/metadata_tests.cpp` are outside the row's file list, but the row's note asks for the keyword fix |

## Tests

```text
info_pane_ui_tests, 100 %   Totals: 8 passed, 0 failed, 0 skipped, 0 blacklisted, 23247ms
info_pane_ui_tests, 150 %   Totals: 8 passed, 0 failed, 0 skipped, 0 blacklisted, 22523ms
metadata_tests              Totals: 78 passed, 0 failed, 0 skipped, 0 blacklisted, 411ms
```

Mutations, each on its own:

| Change | Result |
|---|---|
| The pane needs both settings again | fails, `everyWayShowsAndHidesTheInspector` |
| A change is not saved | fails, `aRestartKeepsTheSavedLayout` |
| The saved value is not brought back | fails, `aRestartKeepsTheSavedLayout` |
| The button ignores the pane's own window | fails, `theButtonKnowsTheDetachedInspector` |
| Info does not close the pane's own window | fails, `theButtonKnowsTheDetachedInspector` |
| The pane moves with the bars | fails, `theInspectorStaysWhenTheBarsHide` |
| The column is not filled | fails, `theInspectorStaysWhenTheBarsHide` |
| Values break anywhere | **usually survives** (blocking) |
| Lock and freeze guard removed | survives, no effect (note 6) |
| The button's binding on a click removed | survives, no effect seen (note 6) |

## Fit with the other pull requests (`git merge-tree`)

- With PR 78 (`61303d6468216f772c7aafaf947c2378482e8863`): one conflict, the include line in `CMakeLists.txt`. Both lines stay. With the merged QML both test programs pass, 8 of 8 each.
- With PR 59 (`f0fa213a2918d0251bfe762aff73603a719d7afc`) and with `main` (`07c5398`): none. The combination with PR 59 was not run.

## Unverified

- A real display, Direct3D rendering and a real screen reader.
- A second display: the pane's own window was opened on the one offscreen screen.
- `input_ui`, `folder_grid` and the full suite. The handoff says the hosted suite passed on `a76c220`; I did not check that run.
