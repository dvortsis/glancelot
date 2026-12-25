# Build decisions of December 24 and 25, 2026

Decided by the lead, under the user's standing instruction to choose what gives the best speed and user experience.

## Sorting and photo details (A2)

- Sorting by date taken or by dimensions reads for at most 4 seconds before the folder shows. If it needs longer, the rest is read in the background and the final order appears once. A step to the next photo never waits for it.
- Photos are read in name order, so the first, partial order is the same every time and on every system.
- The words are "Date taken" and "Date modified" everywhere.
- Sorting never reads a file that exists only online. Such files sort last.
- One reader serves all lists. A second one can be tried later.

## File changes that survive a crash (B2-SLIM)

- The command is "Show files kept after an interruption". Its window also opens by itself when there is something to decide. It lists kept files only and promises no history and no undo.
- When a move can't be recorded, the app asks once per session before it goes on. Writing companion files is refused in that case.
- A copy keeps the read-only mark. A move to another drive removes a read-only original after the copy is verified, and says so if that fails.
- Speed: copying many small files may take at most about 20 percent longer than before without the record, and about 30 percent with it. Safety comes first if both can't be had.
- The report window comes as two parts, after DIALOG-FRAME: first the check at start, then the window.

## Dialogs (DIALOG-FRAME)

- Every button that can't be undone ignores a second click within the system's double-click time and a held key.
- Resetting the layout from the command list asks first, as the reset in the settings does.
- "Reset viewing" may keep the end-of-folder setting, because its question says so.

## Long and unusual folder names (LONG-PATHS)

- One helper builds system paths. The app doesn't rely on a Windows setting for long paths.
- Commands that change files refuse a path when any part of it ends in a dot or a space, and say why.
- Moving to the Recycle Bin is refused for paths of 260 characters or more.
- Two parts: names first, then very long paths.
