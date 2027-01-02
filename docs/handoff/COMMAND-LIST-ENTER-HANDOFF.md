# COMMAND-LIST-ENTER handoff

Written for: the lead and the fresh-context reviewer. Implementer: a Claude Code (Opus) subagent. It did not review this packet.

| | |
| --- | --- |
| Branch / PR | `claude/command-list-enter`, PR 94 |
| Base | `98fa2dcccabc80116ae14548e2b4ce872b60bd51` (`origin/main`), not stacked |
| Code tip | `50d01eaa74e3bc1f6d2f900718354274f25985cc` (the commit after it only adds this file, the screenshots and the queue state) |

Read before the QML edits: application-interface-design, component-geometry, typography-ui, iconography-ui.

## What the person sees

- Typing "tab" lists New tab first, marked. Enter opens a tab. Before, it switched the split orientation, and no row was marked.
- Order of the matches: the exact name, names that start with the text, names with a word that starts with it, names that contain it, the words in another order, then loose letter matches. Equal matches keep the registry's order. Case and extra spaces don't matter.
- One row is marked, with the selection fill and the bar in the primary colour that Settings already uses for its sections. Up and Down move it from the search field and stop at the ends. Any change to the text marks the first row again.
- Enter runs the marked row and nothing else. If that command can't run now, the list stays open and the row says why.
- The search field stays above the scrolling part, so it doesn't leave the window on a long list.
- Tab goes from the field to the marked row. The arrow keys work there too, and Up on the first row returns to the field.
- A screen reader hears the marked row, its reason and its place ("Zoom in, Not in grid view, 1 of 4") when typing or a held arrow key pauses.
- A long name wraps, and the reason goes under it when both don't fit side by side.

## How it works

All of it is in `ui/SettingsDialog.qml`. `commandMatches` is a binding on the current text, and Enter reads the marked command from it, never from a row, so Enter straight after typing can't run an older match. The rows are places in the list, not commands: a new query changes what they show and creates nothing. Tab order and screen order are the same. `fuzzyMatch` in `ui/Main.qml` is unchanged and is used only for the last group.

## Decisions taken

1. The order doesn't depend on whether a command can run now. Skipping to another command is the fault this packet fixes. Alternative: list commands that can't run last.
2. Hovering doesn't move the mark; a click runs the row under the pointer. Alternative: the mark follows the mouse, which moves it when the list scrolls under a resting pointer.
3. The arrows stop at the ends. Alternative: wrapping, which is easy to overshoot with a held key in a list of 130.
4. The first row is marked with an empty field too, so Enter is never a surprise. It ran that row before as well, unmarked.
5. A held Enter is ignored in the field. Otherwise "Find a command" would reopen the list and the same key press would run its first row.
6. The rows are list items for a screen reader, not buttons, because "selected" belongs to list items. Their default action still runs the command.
7. Saving a shortcut keeps the row, the mark and the focus. The rows used to be rebuilt.

## Hosted CI: program or test?

`tabAndEnterOpensATab` and `theScreenReaderHearsTheRowAndTheCount` failed on Linux. **The test was wrong, not the program.** A fresh window has an empty tab list, and the first New tab makes two (the place you were and the new one). The test expected one more than before. It now expects two.

## Tests on Windows

Offscreen, on the performance cores; `grid_ui` and `input_ui` under the gate lock. `ui/` didn't change after their run. No test failed, so there is no baseline failure to name.

```
command_list_ui          Totals: 16 passed, 0 failed, 0 skipped, 0 blacklisted, 58853ms
high_contrast_ui         Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 8361ms
command_routing          Totals: 7 passed, 0 failed, 0 skipped, 0 blacklisted, 13996ms
translation_coverage_ui  Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 29425ms
grid_ui                  Totals: 74 passed, 0 failed, 4 skipped, 0 blacklisted, 244064ms   (the 4 capture functions)
input_ui                 Totals: 35 passed, 0 failed, 1 skipped, 0 blacklisted, 86376ms    (the capture function)
```

The programs were started directly with `-o <file>,txt`, not through `ctest`. The hosted run of the earlier head `463133e` failed `command_list_ui` (above) on both systems, and on Linux also `failed_open_ui largePhotosOpenReloadAndFollowEachOther`, the known flake that batch 11 fixes.

## Fail-before evidence

The same tests with `ui/SettingsDialog.qml` from the base: 14 of 14 test functions fail (`Totals: 2 passed, 14 failed`; the 2 are initTestCase and cleanupTestCase).

```
tabAndEnterOpensATab          first row: "Switch grid and preview side by side or stacked", expected "New tab"
downThenEnterRunsTheSecondRow, aCommandThatCannotRunNowKeepsItsPlaceAndSaysWhy, theMouseDoesNotMoveTheHighlight,
aNewShortcutKeepsTheListAndTheHighlight, theHighlightStaysInView, theMarkIsVisibleInEveryContrast
                              no row is marked
betterMatchesComeFirst        "copy file": copy-path, copy-file, copy-selection (expected copy-file first)
                              "tab": combined-orientation, storage-profile-hdd, tab-new, tab-close
                              "clockwise rotate" and "  COPY   File ": nothing found
typingMovesTheHighlightBackToTheBestMatch   'h.viewer.sortKey() != key' returned FALSE
nothingMatches, theScreenReaderHearsTheRowAndTheCount   nothing is announced
tabContinuesFromTheHighlight  Tab doesn't reach the second row
aHeldEnterRunsNothing         the dialog closed
aLongNameAndItsReasonAreNotCutOff   "pin this" finds presentation-fit first
```

`theMarkIsVisibleInEveryContrast` stops at the missing mark on the base, so its 3:1 check has not been seen to fail. `aLongNameAndItsReasonAreNotCutOff` stops at the order, so its cut-off check has not either.

Covered: a command that can't run, no match, typing straight into Enter, a held Enter, the mouse and the keyboard together, 540x360 and 1180x780 at 100 % and 200 % text, normal and high contrast in both modes. Screenshots: `docs/verification/COMMAND-LIST-ENTER/`.

## Grant check

`git diff --name-only 98fa2dc..HEAD`: `CMakeLists.txt` (one include line), `cmake/CommandListTests.cmake`, `docs/WORK-QUEUE.yaml` (this row's state), `tests/command_list_ui_tests.cpp`, `ui/SettingsDialog.qml`, this handoff and `docs/verification/COMMAND-LIST-ENTER/`.

Outside the row's grant: `translations/glancelot_en_XA.ts`, one string replaced and two added by script in `lupdate`'s format, because `lupdate` isn't on this PC. The granted `ui/Main.qml` is unchanged.

`git merge-tree` against `origin/main` (`6bdc980`, with batch 10) finds no conflict. `main` was not merged in, so the two have not been built together.

## Unverified

- A real screen reader. The tests check the roles, states, announcements and the default action that Qt hands to the platform.
- A real GPU window; all runs were offscreen with the software renderer.
- The new head on Linux, until the hosted run finishes.

## Left alone

At 200 % text the shortcut box keeps its 168 px, so "Unassigned" and long shortcuts are shortened in it. That was so before and belongs to the layout notes in SETTINGS-PAGES-POLISH.

## Open questions for the lead

None.
