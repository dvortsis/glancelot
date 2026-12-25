# CHEATSHEET-LABELS handoff

Written for: the lead and the fresh-context reviewer. Implementer: a Claude Code (Opus) subagent. It did not review this packet.

| | |
| --- | --- |
| Branch / PR | `claude/cheatsheet-labels`, PR 95 |
| Base | `98fa2dcccabc80116ae14548e2b4ce872b60bd51` (`origin/main`), not stacked |
| Code tip | `c7a8eb1267b9f9248c67776c9156c1a674830a92` (the commit after it only adds this file, the screenshots and the queue state) |

Read before the QML edits: application-interface-design, component-geometry, typography-ui, iconography-ui.

## What the person sees

- Zoom in has one key cap, "+". It had two empty ones. Ctrl and the plus key show as two caps.
- A chord shows both presses with a comma between them.
- Every label is the command's own name, as in the menus and in Settings: "Move selected items to the Recycle Bin", not "Delete selection". Searching for "delete" still finds the three commands, by their ids and keys.
- A shortcut the user has cleared shows "Unassigned", the word Settings uses. It showed the default key, which no longer did anything (granted by the lead during the task).
- Long names wrap instead of losing their end. Large text gives the sheet one column.

## Decisions taken

1. The key text is the registry's binding, as in the menus and Settings, so the Delete key has the same name everywhere.
2. "Unassigned" is muted text without a key cap, because it isn't a key.
3. Select all shows Ctrl+A although its command has no shortcut of its own: the grid handles that key itself, and it can't be cleared. The other 36 default keys written into the sheet are gone.
4. The sheet's own strings are still not translatable, and "Unassigned" follows them. The labels are translated through the registry.

## Hosted CI: program or test?

`aPlusBetweenKeysSeparatesAndThePlusKeyIsOneCap` and `theSearchFindsTheNameTheIdAndTheKey` failed on Windows and Linux. **The program was wrong.** The first version drew the normalized key names (`steps`), where Delete is "Del", so the sheet differed from the menus and a search for "ctrl+shift+delete" found nothing. It now uses the binding text. The tests' expectations are unchanged.

## Found on the way

At 200 % text, or in a narrow window, the footer was wider than the sheet. Its hint and its button overlapped, and the whole content grew past the edge, which cut the keys off. The base does this too. Now the hint goes first, and then the button reads "Customize…"; a screen reader still hears the full text.

## Tests on Windows

Offscreen, on the performance cores. No test failed, so there is no baseline failure to name.

```
shortcuts_help   Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 4528ms
command_routing  Totals: 7 passed, 0 failed, 0 skipped, 0 blacklisted, 10605ms   (opens the sheet in the real window without QML warnings)
```

The programs were started directly with `-o <file>,txt`, not through `ctest`.

## Fail-before evidence

The same tests with `ui/ShortcutCheatSheet.qml` from the base: all 5 new functions fail, and the 4 older ones pass (`Totals: 6 passed, 5 failed`, with initTestCase and cleanupTestCase).

```
aPlusBetweenKeysSeparatesAndThePlusKeyIsOneCap   caps("zoom-in") size: 2, expected 1
aClearedShortcutShowsAsUnassigned                caps("rotate") size: 1, expected 0
everyLabelIsTheRegistrysOwn                      navigate-back is called "Back in folder history", not "Go back to previous folder"
longLabelsAreNotCutOff                           1180x780 at 200%: navigate-back is cut off
theSearchFindsTheNameTheIdAndTheKey              a search for "recycle" finds 0 rows, expected 3
```

Covered: the plus and comma keys alone, with modifiers and in chords; a cleared and a restored shortcut; 1180x780 and 540x360 at 100 % and 200 % text, also with the longest name beside the most keys. Screenshots: `docs/verification/CHEATSHEET-LABELS/` (`base-sheet-1180-200.png` is the base).

## Grant check

`git diff --name-only 98fa2dc..HEAD`: `docs/WORK-QUEUE.yaml` (this row's state), `tests/shortcuts_help_tests.cpp`, `ui/ShortcutCheatSheet.qml`, this handoff and `docs/verification/CHEATSHEET-LABELS/`.

Outside the row's grant: `CMakeLists.txt` (one include line, granted in the brief) and the new `cmake/ShortcutsHelpUiTests.cmake`. The row's acceptance names the existing test file, and its target had no Qt Quick, which loading the sheet needs. The new file adds that, the test resources and a longer time limit to the target.

`git merge-tree` against `origin/main` (`6bdc980`, with batch 10) finds no conflict. `main` was not merged in, so the two have not been built together.

## Unverified

- A real GPU window; all runs were offscreen with the software renderer. In screenshots of a tall test window, card icons that should be clipped were drawn below the sheet. I didn't look into it, or check it in a real window.
- The new head on Linux, until the hosted run finishes.

## Open questions for the lead

None.
