# A7A review: PR 144

**Verdict: APPROVED** at `11e54f95d2f70732757faf688d0bb840e3f66f8b`. Nothing found in the code blocks. The notes below are for the implementer and the lead. Two things are still owed before the pull request is marked ready: the handoff and the test runs.

- **Reviewed:** `git diff d3abeefe07cc42a3851c252973946f5dd9123d32 11e54f95d2f70732757faf688d0bb840e3f66f8b`. The code is that of `76216c54`; after it only the queue row changed.
- **Reviewer:** fresh context, no part in the packet.
- **How:** by reading. I built and ran nothing except `pr_guard.py` (0 errors) and trial merges.
- **Taken as decided:** `docs/decisions/2026-12-31-hidden-files.md`.

## Notes that don't block

**N1. A sentence in the journal contract is wrong.** `docs/contracts/OPERATION-JOURNAL.md`, "Backups the journal can't know", now says of `.~gb` files without a record that "their place is the window for kept files". That window (PR 129) lists what the journal's records lead to, and the same paragraph says that no disk is scanned for the others. So after this packet no part of the app shows such a file, only the system's file manager. Say that instead. This is about the sentence, not about the decision to leave these files out.

**N2. A photo that becomes hidden while its folder is open can still be stepped to (Windows).** `lookAt()` in `src/core/navigation.cpp` reads the attribute, but `stepKnown()` (line 631) looks only at `seen`. Scenario: switch off, someone marks the next photo as hidden in Explorer, the user presses Next before the folder is listed again. The photo shows. A change of the attribute doesn't change the folder's own time, so the step itself doesn't notice. The folder watcher compares each file's change time and should have the folder listed again within seconds. In a folder with more than 20,000 entries, or on a drive that keeps no such time, the photo stays until another reason comes. Passing over a file with `look.hidden` when the order was listed without hidden items would do.

**N3. A hidden photo that was edited while it is open loses its mark as the guest.** `amend()` (line 780) clears `guest` when the photo leaves its old place, and then adds the same photo back as an ordinary one. Scenario: switch off, order by date or size, a hidden photo is open and is saved by another program; `openKnown()` moves it. After Next it stays in the filmstrip and in the count. It heals with the next listing, which is due because the order is `amended`. Keep `guest` when the added file is the same one.

**N4. The switch can seem to do nothing in the grid near 100,000 entries.** `setIncludeHidden()` empties the grid only if the old listing was cut off. If the folder fits without its hidden items and not with them, `apply()` sets `truncated` before `publishRows()` (line 547), which then keeps the old rows. Hidden items are missing in the grid although the switch is on, while the filmstrip has them.

**N5. `hiddenPhotos()` runs as a test of its own.** It is a static function without arguments below `private slots:` in `tests/hidden_items_ui_tests.cpp` (line 204), so QtTest should call it and report it as passed. It checks nothing. Move it above `private slots:`, as the helper in `own_plugins_tests.cpp` is.

**N6. Two messages say more than is true.** In a folder that has only hidden items the grid says "It has no files or folders." (`ui/PhotoGrid.qml:1345`; also on `main`). New with this packet: opening a folder whose photos are all hidden says "No supported images in that folder or its subfolders." A hint at the switch would help. It can be a later packet: `ui/PhotoGrid.qml` isn't in this grant.

**N7. The tree keeps a hidden folder that was visited.** The row that shows the way to a hidden current folder stays after the user has gone elsewhere, until its parent is closed or the switch is used. Harmless.

## For the lead

- **L1, a question:** the address bar's completion uses `childFolders()`, so with the switch off it no longer offers hidden folders, for example `ProgramData` after `C:\Prog`, or a dot folder after typing the dot. That follows from "everywhere", but neither the decision nor the pull request names it, and no test covers it. Typing the whole path still works.
- **L2, a question:** an export's temporary file, `.glancelot_export_*.tmp` (`src/core/selection_export.cpp:324`), is also a working file of the app. It isn't one of the three forms in the decision, so it shows while an export runs, and afterwards if one was left behind, when the switch is on.
- **L3, grant:** `src/core/link_policy.hpp` (one more optional result) and the new `src/core/hidden_items.hpp` are not in `granted_files`. Both are needed and small. Add them to the row.
- **L4, handoff:** there is no `docs/handoff/A7A-HANDOFF.md` yet. It has to bring the fail-before evidence and the `ctest` output.
- **L5, joining:**
  - With `main` (`f4e12ffd`): one conflict, in `CMakeLists.txt`, where both `include` lines stay. The parts of batch 18 in `viewer_controller` don't touch this packet's, and none of its tests lists or steps to a hidden photo.
  - With C2A (PR 134): conflicts in `settings_policy.cpp` and `settings_file.cpp`. Keep both keys, `hiddenItems` and `cullingAdvance`, and this packet's `known-fields-v6` text. C2A counts the navigator's photos, so its progress follows the switch.
  - With PR 129: `CMakeLists.txt` only. The test that compares the two name rules still reads `ownName()` in its form there. When the rule is shared, that test goes.
  - With PRs 141, 147, 150 and 151: `CMakeLists.txt` only.

## What I checked and found right

- **What counts as hidden:** a leading dot, and on Windows the hidden attribute, in the grid, the tree and the navigator alike. The system attribute alone hides nothing; `desktop.ini` and `Thumbs.db` have both. Linux `.hidden` files are not claimed.
- **Hidden folders above:** only the entries of a listed folder are judged, never the folder itself or what is above it. `C:\ProgramData` and folders below a hidden one list their photos, and Next and Previous leave them in the right direction.
- **No extra file access:** a name with a dot is left out before anything is asked. The attribute comes from a call that was made already. Only hidden items are compared with the open photo.
- **Every listing:** opening, stepping, the first photo of a subfolder, the neighbouring folder, the restored folder, the count, the filmstrip and the tree use the same rule.
- **The open hidden photo:** it keeps its place through a new listing, a new order and the switch, and goes when it is left. The folder watcher lists hidden files too, so it doesn't take the photo for deleted.
- **Switching during work:** a listing that began before the switch isn't taken, and another follows. The grid starts its listing again. The navigator looks at the switch again after each job. The look at the disk for the open photo stays on the worker.
- **Selection:** hidden rows leave the selection, the cursor and the anchor at once, also in a listing that was cut off. `selectedPaths()` returns only rows that are there. Delete, rename and cut take nothing when nothing shows.
- **Deleting a folder:** the question counts hidden files and folders in it. It doesn't say that they are hidden.
- **The tree:** open folders stay open, loads that were replaced are ignored, the row limit holds, and a tree that isn't visible reads nothing. I read the existing tree tests against the new search for a folder that isn't listed and found none that it breaks.
- **Settings:** saved under its own key, kept after a restart, reset with its section and with everything, taken up after an import, and part of the recovery rules. Another window takes it up at its next start, like the other settings.
- **The app's own names:** the rule and the pattern of `ownName()` accept the same names. Names that only look alike are listed.
- **The tests:** each other test can fail for the reason it names. No fixed sleeps, and every wait has 15 s.

## Unverified

- Compiling, on both systems, and every test run. The rows for the hidden attribute compile and run only on Windows.
- Network drives and the speed in a large folder were judged by reading, not measured.
- The switch on a real screen, and with a screen reader.
