# COMMAND-LIST-ENTER review

**Verdict: APPROVED**

Written for: the lead. Reviewer: a fresh-context Claude Code (Opus) session that implemented none of it.

| | |
| --- | --- |
| PR / head | PR 94, `687e6a6c6749b43a1f6b7f5f2cd958b2856c93e0` (code tip `50d01eaa`) |
| Base | `98fa2dcccabc80116ae14548e2b4ce872b60bd51` |
| Diff | `git diff 98fa2dcc 687e6a6c` |

Skills read: design-review, application-interface-design.

## Findings

Nothing blocks the merge.

1. **Low, for the lead: `CMakeLists.txt` conflicts with batch 11 and with PR 95.** All three add an include after the same line. Keep every line. `main` at `6bdc9807` merges cleanly.
2. **Note: the contrast test measures one palette, against the dialog's surface.** The bar also touches the row's own selection fill, where the contrast is lower. I computed all 40 palettes in dark and light, and both high contrast modes, from the catalog's colours. The lowest is 3.06:1 (Olive, light) for the bar on its fill, 3.73:1 on the surface, and 4.62:1 (Midnight, light) for the muted name and reason on the fill. All pass, so nothing needs to change now.

## What was checked

| Question | Result |
| --- | --- |
| Which row Enter runs | The marked one. In 400 random steps (typing, Backspace, Up, Down, Tab) there was never a mark on another command than the one Enter would run, and a focused row was always the marked one. The keypad's Enter works too. |
| Ranking | Six groups, each in the registry's order, so the same text always gives the same list. |
| Enter or a click on a command that can't run | Nothing runs, the list stays open, and the row shows its reason. |
| Screen reader | One announcement per pause, with name, reason and "1 of 4". The rows are list items with a selected state. |
| Long names | All 130 rows at 1180x780 and 540x360, at 100 % and 200 % text, in grid view: no name or reason cut off, no rows overlapping. |
| Focus when the list closes | Back to the photo or the grid, after Escape and after running a command. |
| Text from an input method | Unfinished text doesn't filter. Committed text does, marks the best match and runs nothing. Sent as synthetic events: there, Down during unfinished text moved the mark. A real input method normally takes that key itself. Enter during unfinished text was not tried. |
| The changed tab test | The test was wrong. `newTab()` puts the current place and its copy into an empty list, which makes two, and the PR changes no C++. |
| Translations | Every `qsTr` text of `SettingsDialog.qml` is in the catalog, and the catalog has no stale one. |
| Grants | The translations file is the only file outside the grant. The handoff names it. |
| Complexity | Fair for the job. One property holds the mark and one function ranks. The rows no longer have to be rebuilt after a shortcut is saved. |
| QML names, sleeps | No property named `on...`, and no fixed sleep. `pr_guard.py`: 0 errors. |

## Tests

Windows, offscreen, software renderer, on the performance cores, started directly:

```
command_list_ui          Totals: 16 passed, 0 failed, 0 skipped, 0 blacklisted, 59325ms
command_routing          Totals: 7 passed, 0 failed, 0 skipped, 0 blacklisted, 10936ms
high_contrast_ui         Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 6151ms
translation_coverage_ui  Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 25768ms
```

With `main` at `6bdc9807` and PR 95 merged in: `command_list_ui` 14 of 14 functions, `shortcuts_help` 11 passed and `command_routing` 7 passed, no failures. Batch 10 changes neither the command registry nor the match helper, so the names stay the same.

## Can the tests fail?

Nine changes to the program, one at a time. Each made its test fail:

```
marker in the border colour     theMarkIsVisibleInEveryContrast: dark, high contrast 0: 1.5254:1
name elided, not wrapped        aLongNameAndItsReasonAreNotCutOff: 1180 px at 200%: cut off: Pin this photo in a reference window
Enter runs the first row        downThenEnterRunsTheSecondRow: sortDescending() 0, expected 1
mark kept when the text changes typingMovesTheHighlightBackToTheBestMatch: 'h.viewer.sortKey() != key' returned FALSE
held Enter accepted             aHeldEnterRunsNothing: 'modal(h)' returned FALSE
no scrolling with the mark      theHighlightStaysInView: 540x360 at 100%: 60 down: the marked row is out of view
unavailable commands left out   aCommandThatCannotRunNowKeepsItsPlaceAndSaysWhy: "presentation-view-rotate", expected "rotate"
count left out                  theScreenReaderHearsTheRowAndTheCount: "Zoom in, Not in grid view"
prefix ranked as substring      betterMatchesComeFirst: "rotate" marks: presentation-view-rotate
```

The first two are the checks that the handoff had not seen fail. Both can.

## Unverified

- A real screen reader, a real input method and a real GPU window.
- This head on hosted CI. Its run was cancelled, so Linux has not run the corrected tests. The last finished run, on `463133e6`, failed on the two tests corrected since and, on Linux, also on `failed_open_ui`.
- `grid_ui` and `input_ui`, which I was asked not to run. The handoff reports both green.
