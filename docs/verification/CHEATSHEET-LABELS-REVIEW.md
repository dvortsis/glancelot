# CHEATSHEET-LABELS review

**Verdict: APPROVED**

Written for: the lead. Reviewer: a fresh-context Claude Code (Opus) session that implemented none of it.

| | |
| --- | --- |
| PR / head | PR 95, `725de430f8bb5eba637edd7b727e1dc107956e90` (code tip `c7a8eb12`) |
| Base | `98fa2dcccabc80116ae14548e2b4ce872b60bd51` |
| Diff | `git diff 98fa2dcc 725de430` |

Skills read: design-review, application-interface-design.

## Findings

Nothing blocks the merge.

1. **Low, not new, needs a queue row: a cleared grid shortcut still works.** With "Clear grid selection" cleared, the sheet says "Unassigned", but Ctrl+D in the grid still clears the selection (4 items selected, then 0). `PhotoGrid.qml` handles that key itself. By the code the same holds for Ctrl+I and the two thumbnail zoom keys. Settings and the menus say "Unassigned" too, so the sheet is right to agree with them, and the grid needs the fix. The handoff's "the default key, which no longer did anything" isn't true for these four.
2. **Low: the search by command id isn't tested.** With the id match removed, `theSearchFindsTheNameTheIdAndTheKey` still passes, because "delete" also matches the Delete key. Clearing `delete-selection` first, then searching for "delete", would prove it. The feature itself works.
3. **Low: the one-column rule isn't tested.** With the old limit of 620 px, `longLabelsAreNotCutOff` still passes, because the names now wrap.
4. **Low, not new: the footer names fixed keys.** "Press ? or F1" and the button's "(Ctrl+,)" stay the same after those shortcuts are changed.
5. **For the lead: merge order.** `claude/diag-open-folder` conflicts in `ui/ShortcutCheatSheet.qml` and adds a Help card with two rows. Whichever lands second has to drop that card's `label` and `defaultKeys` and raise the expected row count from 37 to 39. `CMakeLists.txt` conflicts with batch 11 and with PR 94, where every include line stays.

## The icons below the sheet

They are real, but only in Qt's software renderer, which the offscreen tests use. The base has them too. An icon that is scrolled completely out of the list is drawn without the clip.

| Pixels drawn below the sheet | Base, software | This PR, software | This PR, Direct3D 11 |
| --- | --- | --- | --- |
| 1180x1400, 100 % text | 0 | 0 | 0 |
| 1180x1400, 200 % text | 0 | 128 (one icon) | 0 |
| 540x1400, 100 % text | 181 | 128 | 0 |
| 540x1400, 200 % text | 128 | 128 | 0 |

At 1180x780 there are none on either version. The Direct3D 11 pictures come from the software adapter, drawn into a texture without a window. The app normally draws through Direct3D, and safe mode asks for the same kind of adapter, so people shouldn't see this. It needs no fix here.

## What was checked

| Question | Result |
| --- | --- |
| Names and keys equal those in the menus and Settings | All 37 rows, in the app's own `Main.qml` with `main` and PR 94 merged in, with one shortcut cleared, one set to Ctrl+Alt++ and one to a chord. The only difference is Select all, which shows the grid's own Ctrl+A on purpose. |
| Plus key, chords, cleared shortcuts | One cap for "+". A chord shows both presses. A cleared shortcut says "Unassigned" without a cap. |
| Search | By name, id and key: "recycle bin", "zoom-in", "pgdown" and "ctrl+=" find the right rows. |
| Names and keys in narrow windows and with large text | From the smallest window width (540 px) to 1240 px, at 100, 125, 150 and 200 % text: no key leaves its row or the sheet. |
| Footer in the same windows | 880 sizes, also at 175 % text: nothing overlaps, is squeezed or leaves the sheet. The hint goes first, then the button's text gets shorter. |
| Keys do what the sheet says | I pressed 30 of the 37 in the app's window. For 27, the right command ran. T, Ctrl+B and Page Up resolve to the right command, but my check didn't watch their effect. Ctrl+A was pressed in a separate check and selects all. The other six are under "Unverified". Exception: finding 1. |
| Focus when the sheet closes | Back to the photo. |
| Grants | `CMakeLists.txt` and `cmake/ShortcutsHelpUiTests.cmake` are outside the row's grant. The handoff names both. |
| Complexity | Less than before: 36 default keys and 37 names written by hand are gone. |
| QML names, sleeps, translations | No property named `on...`, no fixed sleep, no new translatable text. `pr_guard.py`: 0 errors. |

## Tests

Windows, offscreen, software renderer, on the performance cores, started directly:

```
shortcuts_help   Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 6640ms
command_routing  Totals: 7 passed, 0 failed, 0 skipped, 0 blacklisted, 12677ms
```

With `main` at `6bdc9807` and PR 94 merged in: `shortcuts_help` 11 passed, `command_routing` 7 passed and all 14 functions of `command_list_ui` passed, no failures. Batch 10 doesn't change the command registry, so the names stay the same.

## Can the tests fail?

With the sheet from the base, all five new functions fail, as the handoff says. Eight changes to the program, one at a time:

```
split at every "+"             fails  caps("zoom-in") size: 2, expected 1
long footer text always        fails  540x360 at 200%: customizeShortcuts leaves the sheet
name elided, not wrapped       fails  1180x780 at 100%: delete-current-folder is cut off
no search by key               fails  found("ctrl+shift+delete") size: 0, expected 1
a default for cleared keys     fails  caps("rotate") size: 1, expected 0
one label written by hand      fails  delete-selection is called "Delete selection"
two columns from 620 px        passes (finding 3)
no search by id                passes (finding 2)
```

## Unverified

- A real GPU window.
- Six keys I didn't press, because they delete or open something outside the app: the three delete keys, Ctrl+O, Ctrl+Alt+R and Ctrl+Alt+T. The last three resolve to the right command; the delete keys were not checked.
- This head on hosted CI. Its run was cancelled, so Linux has not run the corrected tests. The last finished run, on an earlier commit, failed on the two tests that the handoff explains.
- Ctrl+I and the thumbnail zoom keys after clearing them (finding 1): read in the code, not pressed.
