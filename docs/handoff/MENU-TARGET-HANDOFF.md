# MENU-TARGET handoff: the grid's context menu acts on what was pointed at

- **Branch:** `claude/menu-target`, stacked on PR 7 (`claude/a1-perf-enum`)
- **Exact base:** @BASE@, PR 7's tip
- **Code tip:** @TIP@. Commits after it change only this file and `docs/verification/MENU-TARGET/`.
- **PR:** @PR@

## The rule

- A right-click inside the selection keeps the selection. Outside it, that file is selected first.
- A command on one file takes the file under the pointer. A command on many takes the whole selection.
- The menu says which: `Open “p3.png”`, `Move 3 items to the Recycle Bin`.
- The Menu key and Shift+F10 use the focused file. If Ctrl had taken that file out of the selection, it is selected first, as with a right-click outside the selection.
- The menu keeps its files while it is open, whatever the rows, the cursor or the selection do. When it closes, keys go back to the focused file and the selection.
- A command whose file has gone does nothing and says so: `“p3.png” is no longer in this folder.`

## Every command and its target

The menu has four rows. There was no Rename row on `main` either: the review ran Rename while the menu was open.

| Row in the menu | Acts on | Text |
| --- | --- | --- |
| Open | The file under the pointer | Names it. Hidden on the empty area |
| Up one folder | The folder shown, no file | Unchanged |
| Select all items | Every item, no file | Unchanged |
| Move to the Recycle Bin or Trash | The whole selection | Names one file, or counts several |

These have no row, but their keys or a command route can run them while the menu is open, so they follow the same rule:

| Command | Acts on | If a file has gone |
| --- | --- | --- |
| Rename | The file under the pointer | Notice, no dialog |
| Reveal in File Manager | The file under the pointer | Notice, nothing started |
| Copy file path | The file under the pointer | Notice, clipboard untouched |
| Copy file | The whole selection | Copies the rest, and the notice counts the missing |
| Move to the Recycle Bin or Trash | The whole selection | The confirmation lists it as "It no longer exists." |
| Cut, Copy (for Paste), Export | The whole selection | Their own flows report it, as before |

With the menu closed, nothing changes: Copy file path still copies every selected path, and Rename and Reveal use the focused file.

## How

- `ui/Main.qml`, `openGridMenu`: takes `{file, kind, files}` when the menu opens and gives it to the grid as `menuTarget`. It is dropped just after the menu closes, because a menu closes before the chosen row runs.
- `ui/PhotoGrid.qml`: `activate()`, `deletionTargets()`, Reveal, Copy path and Copy file read `menuTarget` first. Delete, Cut, Copy and Export already ask `deletionTargets()`, so they needed no change.
- `ui/RenameFlow.qml`: one line.

@EVIDENCE@

## Decisions taken

- **No rows were added to the menu.** The brief lists Rename, Reveal, Copy path, Move and Export as examples. Adding them is a visible product change, and Move and Export have flows outside this grant. See the open question.
- **The cursor doesn't move on a right-click inside the selection.** The model can only move it by changing the selection, and that file is outside the grant. Only the open menu knows the pointed file.
- **While a listing is running, a missing row isn't reported as gone.** The rows may not have arrived yet, so the command runs on the path, and the viewer reports a file it can't open.
- **Delete keeps the missing files in its request.** Its confirmation already names them with a reason. Dropping them could leave an empty list, and Delete would then fall back to the photo in the preview.

## Open questions for the lead

1. Should the menu gain rows for Rename, Reveal, Copy path, Copy and Export? The targets are ready, so each is one `CommandMenuItem` and a label.

## Not verified

- Reveal on a file that exists: running it would start the real file manager. Its branch is shared with Copy path, which is tested.
- A real mouse, touch screen or screen reader. Linux beyond hosted CI.
- `translations/glancelot_en_XA.ts`: @TR@ new strings added with `pseudolocalize.py`'s function, because `lupdate` isn't available on Windows here.

## UI skills

Read before changing QML: application-interface-design, typography-ui and iconography-ui. No new component, colour, size or icon.
