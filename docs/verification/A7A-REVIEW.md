# A7A review: PR 144

**Verdict: APPROVED** at `559dd11a1f9afe18cd4e9bd7e7856bdbc9c1553a` (second round). Nothing found in the code blocks. The test runs are still owed before the pull request is marked ready.

## Second round

- **Reviewed:** `git diff 19841751f46374abf888a4c0a5098804af586b4d 559dd11a1f9afe18cd4e9bd7e7856bdbc9c1553a`, and the merge of `main` in `19841751`: only `CMakeLists.txt` was joined by hand, and it has both `include` lines.
- **Reviewer:** the same as in the first round, no part in the packet.
- **How:** by reading. I built and ran nothing except `pr_guard.py` (0 errors) and trial merges.
- **Taken as decided:** own files that can be the only copy are listed when the switch is on; the address bar follows the switch.

### Acting on an own file while its operation runs

I followed delete, move, rename, copy and rating for each kind of file, from this window and from another one. I found no way to lose a photo that the person didn't delete. One item can fail: it says so, its original stays, and the rest go on.

- **Delete in the app** only ever moves to the Recycle Bin or Trash. Right before, it checks that the file is the confirmed one with the same size and time. So a copy that has grown since is refused as changed, and one that has its final name by then is reported as missing. What gets through is a copy that stands still: paused, or finished and about to get its name.
- **`.~gl`, a copy being written, Windows.** The copy holds the file open and lets others rename or delete it.
  - Renamed, moved on the same drive or put in the Recycle Bin: the finished copy gets its name through the open file, so it comes back to where it belongs. The other action is then undone in effect.
  - Deleted for good, which only another program can do: the copy can't get its name, and the item ends with "cannot write". A move removes the original only after it has seen the whole copy under its final name.
  - Moved to another drive: the original of that second move can't be removed while the first copy has it open for writing, so it stays.
- **`.~gl`, Linux.** The finished copy gets its name by path. If the file was renamed, moved or deleted, that fails, and the original stays. A renamed file keeps the name that the person gave it.
- **`.~gl`, kept as the only copy.** The read-only mark goes along with a rename or a move, and a copy to another drive gets it too. So the sweep of old temporary files leaves it alone there as well.
- **`.~gb` and `.tmp_rename_`.** Both exist for a moment between two renames, unless something went wrong. Nothing sweeps them. If one is put in the trash in that moment, the operation can't put it back and its message names a file that is in the trash by then.
- **Rating:** no file with one of these names counts as a photo, so it can't be rated or stepped to. `.tmp_rename_` can also be a folder. It opens like any other, and what is in it are the person's own photos. Only a rename that was interrupted leaves it under that name.

### The notes of the first round

- **N1, N3, N5:** done.
- **N2:** done. The step asks the switch, so it is right before the new listing is there, in both directions of the switch. The open photo is never passed, and the search still ends.
- **N4:** done. Rows that came from a listing of the other kind are replaced, also by one that was cut off. Rows of the same kind stay, as before.
- **N6:** done. In the grid the text can't show while a listing runs: the mark goes off when one begins, when one is given up and when another folder is set, and it is set again before "loading" ends. During the second look the grid still says "Loading folder…". If the folder changes, the watcher asks for a new listing, which takes the mark off first. If a visible file appears between the two looks, the grid says "This folder is empty" until that listing. The viewer's messages come from the same listing that found no photo. Like every status message, they stay until the next one.
- **N7:** left as it is, accepted.
- **L1 to L4:** settled. **L5:** `main` joins without a conflict. PR 134 still conflicts in `settings_file.cpp` and `settings_policy.cpp`, and the new texts in `ui/PhotoGrid.qml` add none.

### New notes that don't block

**N8. A comment in a public header is out of date.** `include/glancelot/navigation.hpp:50` still says "Glancelot's own working files are never listed." Only the file of a running export isn't.

**N9. The order loses `leftOut` in `amend()`.** `src/core/navigation.cpp:776` builds a new order and doesn't copy it, unlike the other fields. Nothing is wrong today: only `noPhotos()` reads it, right after a fresh listing. Copy it, or a later reader gets a wrong answer.

### Unverified

- Compiling, on both systems, and every test run. I looked for compile errors in the changed code and the tests and found none.
- What Windows does when a file that is being written is put in the Recycle Bin: from the flags it is opened with and the documented behaviour, not tried.

## First round

**Verdict: APPROVED** at `11e54f95d2f70732757faf688d0bb840e3f66f8b`. Nothing found in the code blocks. The notes below are for the implementer and the lead. Two things were still owed then: the handoff and the test runs.

- **Reviewed:** `git diff d3abeefe07cc42a3851c252973946f5dd9123d32 11e54f95d2f70732757faf688d0bb840e3f66f8b`. The code is that of `76216c54`; after it only the queue row changed.
- **Reviewer:** fresh context, no part in the packet.
- **How:** by reading. I built and ran nothing except `pr_guard.py` (0 errors) and trial merges.
- **Taken as decided:** `docs/decisions/2026-12-31-hidden-files.md`.

### Notes that don't block

**N1. A sentence in the journal contract is wrong.** `docs/contracts/OPERATION-JOURNAL.md`, "Backups the journal can't know", now says of `.~gb` files without a record that "their place is the window for kept files". That window (PR 129) lists what the journal's records lead to, and the same paragraph says that no disk is scanned for the others. So after this packet no part of the app shows such a file, only the system's file manager. Say that instead. This is about the sentence, not about the decision to leave these files out.

**N2. A photo that becomes hidden while its folder is open can still be stepped to (Windows).** `lookAt()` in `src/core/navigation.cpp` reads the attribute, but `stepKnown()` (line 631) looks only at `seen`. Scenario: switch off, someone marks the next photo as hidden in Explorer, the user presses Next before the folder is listed again. The photo shows. A change of the attribute doesn't change the folder's own time, so the step itself doesn't notice. The folder watcher compares each file's change time and should have the folder listed again within seconds. In a folder with more than 20,000 entries, or on a drive that keeps no such time, the photo stays until another reason comes. Passing over a file with `look.hidden` when the order was listed without hidden items would do.

**N3. A hidden photo that was edited while it is open loses its mark as the guest.** `amend()` (line 780) clears `guest` when the photo leaves its old place, and then adds the same photo back as an ordinary one. Scenario: switch off, order by date or size, a hidden photo is open and is saved by another program; `openKnown()` moves it. After Next it stays in the filmstrip and in the count. It heals with the next listing, which is due because the order is `amended`. Keep `guest` when the added file is the same one.

**N4. The switch can seem to do nothing in the grid near 100,000 entries.** `setIncludeHidden()` empties the grid only if the old listing was cut off. If the folder fits without its hidden items and not with them, `apply()` sets `truncated` before `publishRows()` (line 547), which then keeps the old rows. Hidden items are missing in the grid although the switch is on, while the filmstrip has them.

**N5. `hiddenPhotos()` runs as a test of its own.** It is a static function without arguments below `private slots:` in `tests/hidden_items_ui_tests.cpp` (line 204), so QtTest should call it and report it as passed. It checks nothing. Move it above `private slots:`, as the helper in `own_plugins_tests.cpp` is.

**N6. Two messages say more than is true.** In a folder that has only hidden items the grid says "It has no files or folders." (`ui/PhotoGrid.qml:1345`; also on `main`). New with this packet: opening a folder whose photos are all hidden says "No supported images in that folder or its subfolders." A hint at the switch would help. It can be a later packet: `ui/PhotoGrid.qml` isn't in this grant.

**N7. The tree keeps a hidden folder that was visited.** The row that shows the way to a hidden current folder stays after the user has gone elsewhere, until its parent is closed or the switch is used. Harmless.

### For the lead

- **L1, a question:** the address bar's completion uses `childFolders()`, so with the switch off it no longer offers hidden folders, for example `ProgramData` after `C:\Prog`, or a dot folder after typing the dot. That follows from "everywhere", but neither the decision nor the pull request names it, and no test covers it. Typing the whole path still works.
- **L2, a question:** an export's temporary file, `.glancelot_export_*.tmp` (`src/core/selection_export.cpp:324`), is also a working file of the app. It isn't one of the three forms in the decision, so it shows while an export runs, and afterwards if one was left behind, when the switch is on.
- **L3, grant:** `src/core/link_policy.hpp` (one more optional result) and the new `src/core/hidden_items.hpp` are not in `granted_files`. Both are needed and small. Add them to the row.
- **L4, handoff:** there is no `docs/handoff/A7A-HANDOFF.md` yet. It has to bring the fail-before evidence and the `ctest` output.
- **L5, joining:**
  - With `main` (`f4e12ffd`): one conflict, in `CMakeLists.txt`, where both `include` lines stay. The parts of batch 18 in `viewer_controller` don't touch this packet's, and none of its tests lists or steps to a hidden photo.
  - With C2A (PR 134): conflicts in `settings_policy.cpp` and `settings_file.cpp`. Keep both keys, `hiddenItems` and `cullingAdvance`, and this packet's `known-fields-v6` text. C2A counts the navigator's photos, so its progress follows the switch.
  - With PR 129: `CMakeLists.txt` only. The test that compares the two name rules still reads `ownName()` in its form there. When the rule is shared, that test goes.
  - With PRs 141, 147, 150 and 151: `CMakeLists.txt` only.

### What I checked and found right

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

### Unverified

- Compiling, on both systems, and every test run. The rows for the hidden attribute compile and run only on Windows.
- Network drives and the speed in a large folder were judged by reading, not measured.
- The switch on a real screen, and with a screen reader.
