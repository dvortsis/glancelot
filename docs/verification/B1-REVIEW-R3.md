# B1-REVIEW-R3: round 3 of PR 16

**Verdict: CHANGES REQUIRED.** Two blocking findings, both reproduced by probe:
- **B-1:** a move that copies deletes a source that was edited while it ran. The edit is lost, and the move is reported as clean.
- **B-2:** a folder that can't be listed is copied as an empty folder and reported as a clean success. On a move, a link to such a folder is also removed.

Both also exist on `main`. They block because they are a path to data loss and a wrong claim of success. The findings of B1-REVIEW-R2 are fixed.

- **Reviewer:** a fresh-context local Opus subagent on the lead's Windows PC. I implemented none of B1.
- **Reviewed:** `git diff b316ced0e4fcb66bb7b124c20b012cdb40f28c4e 7fd7739f3ce6483a60714190d07a187e2ef8e6f6` on `claude/b1-asset-ui`, and the code it touches.
- **Compared with:** `main` at `c326602`, built separately and run through the same probe.
- **Environment:** detached worktree, Windows 11, MSVC 2022, Qt 6.8.3, offscreen.
- **How the probe forces a file-by-file move:** the destination is reached through a `subst` drive letter, so the service sees another volume. It uses only the public API, so the same probe runs on both versions. Every link points inside the probe's own temporary folder.

## Blocking

### B-1. A move deletes a source that changed while it was being copied

- *Where:* `src/app/copy_move_service.cpp:1449` (the check) and `:1477` (`QFile::remove(src)`).
- *What:* the source's size is read once, before the copy. Afterwards only the bytes copied and the destination's size are compared with that number. Nothing looks at the source again before it is deleted.

| Probe | When the other program wrote | This head | `main` |
| --- | --- | --- | --- |
| S1 | Same-size edit of bytes already read, during the copy | Source gone, edit in neither file, clean success | The same |
| S2 | Append while the copy is being synced | Source gone, edit in neither file, clean success | Not run: `main` has no sync step here |
| S3 | Same-size edit after the sync, just before the delete | Source gone, edit in neither file, clean success | Not run, same reason |

- *Why it blocks:* the user's newest version exists nowhere afterwards, and nothing says so. A program that writes a rating or metadata into the file in place, without changing its size, would hit S1.
- *Is it worse than on `main`?* S1 is the same. From reading, S2 is wider here: the new sync adds a wait between the last read and the delete, which can be long for a large file on a slow drive. The sync itself is right.
- *Fix:* record the open source's identity, size and modified time before the first read. Compare them immediately before the delete. If they differ, keep the source, discard the copy and report it as changed. `assets::detail::snapshotTarget` and `compareToSnapshot` already do this comparison before a planned item starts. On Windows, opening the source so that others can't write to it until it is deleted would close the remaining gap too.
- *Test:* S1 with `AfterChunk`, S2 with `Sync`, S3 with `SyncFolder`. Expect the source with its edit, no copy left behind, and one failure.

### B-2. A folder that can't be listed counts as copied

- *Where:* `src/app/copy_move_service.cpp:1240`. `QDir::entryInfoList` returns an empty list on error, and the code reads that as an empty folder.

| Probe (list permission denied with `icacls`) | This head | `main` |
| --- | --- | --- |
| Copy `Album`, unlistable | Empty `Album` at the destination, **clean success** | The same |
| Copy `Album` with an unlistable `Sub` | Empty `Sub`, **all clean successes** | The same |
| Move `Album`, unlistable | Empty `Album`; source kept; success with a `SourceKept` warning | Source kept, clean success |
| Move `Album` with a junction to an unlistable folder | Empty folder in place of the junction, **junction removed, clean success** | The same |
| Copy or move a folder holding a dangling junction, or move the junction by itself | Empty folder at the destination, **clean success**; a move also removes the junction | The same |

- *What the user sees after a copy:* nothing. `TransferFlow.qml` opens the summary only when something was reported, so a clean batch is silent. Someone who then clears the memory card or deletes the original loses those photos.
- *What the user sees after a move of a real folder:* "1 of 1 items were moved", with a note that the original folder couldn't be removed and should be checked. Nothing in it was moved. The photos are safe, because Windows won't remove a folder that isn't empty, but the count is wrong.
- *Can a move delete the photos?* Not in any case I ran. Only a link was removed; the folder it pointed to was intact.
- *Linux:* the same. An unlistable `Sub` copies as an empty folder with clean successes, and a move to another volume keeps it with a warning.
- *Fix:* list with a call that reports errors, both when opening and at each step, so a share that drops halfway is caught too. `std::filesystem::directory_iterator` with an `error_code` does, with the long-path prefix. List before creating the destination folder. On an error, report the folder as a failure ("It couldn't be read"), and don't call `rmdir`. That also fixes both junction rows.
- *Test:* the five rows above. A fault point at the listing makes them run without `icacls`.

## Non-blocking

**N-1 (a regression from this round; please fix it in the next one). A Windows shortcut can no longer be copied.**
- *Where:* `copy_move_service.cpp:1449`, the new `bytesCopied != srcInfo.size()`.
- *What:* for a `.lnk` file, `QFileInfo::size()` is the size of the file it points to, while the bytes copied are the shortcut's own. They differ, so the copy is deleted.
- *Evidence:* probe K2, a folder holding a shortcut to a photo. `main` copies the shortcut. This head reports "Copy verification failed" for it, and the folder as incomplete.
- *Effect:* nothing is lost, but the user is told "The copy didn't match the original", which is untrue. A folder with one shortcut in it can never be fully copied, or moved to another drive.
- *Shortcuts to a folder (K1):* these are treated as folders, on both versions. An empty folder named `s.lnk` arrives, and the shortcut stays. This head reports the album as incomplete, where `main` called it a success. The size fix won't cure this; copy any `.lnk` as an ordinary file.
- *Fix:* compare with the size from the open source file (`srcFile.size()`), and check the destination's size through its own handle as well.

**N-2. Links inside a moved folder (for B1-FOLLOWUP, as the lead decided).** Not worse than on `main`, and not easier to trigger on Windows. On Linux, links to folders are never entered. See question 4 below, and N-5.

**N-3. Three safeguards have no test that fails without them.** From the mutations below:
- `entered.pop_back()` (`:1248`). Without it, every folder already finished counts towards the 100-level limit, so an album with more than 100 subfolders would fail. Add a test with about 101 sibling folders.
- The source is kept when its identity is unknown (`:1474`), and a folder merge is refused when it is unknown (`:1190`). Both predate this round. The injected-identity seam planned for B2-SLIM-A makes them testable.

**N-4. A read-only source.** The queue row asks for a read-only source to stay read-only, if that is small, or else for the item to move to B2-SLIM-B. A move to another drive copies the file without the attribute, and then can't delete the original, so it ends up in both folders with a warning (probe R1; `main` also keeps the source). The handoff doesn't mention it. Record it for B2-SLIM-B.

**N-5 (a regression from this round, Linux only). Moving a folder loses its links where the filesystem has no no-replace rename.**
- *Where:* `copy_safety::renameNoReplace`, and the folder branch that falls back to copying.
- *Evidence:* the probe on `/mnt/c` in WSL, where `renameat2` with `RENAME_NOREPLACE` returns `EINVAL`. `main` renames the folder there and keeps its links. This head copies file by file: a link to a file becomes a copy of that file, and a link to a folder fails and stays behind, so the folder is reported as incomplete. On ext4 both versions rename.
- *Effect:* nothing is lost, and nothing is taken out of the linked folder. The handoff mentions the slower move, but not the links.
- *Fix:* for a folder, create the target with `mkdir`, then call plain `rename(2)`. It replaces an empty folder and fails on one that isn't empty, so it can't overwrite anything. Please fix it in the next round.
- *Why it isn't blocking:* the lead's rule blocks link behaviour that is worse than on `main`. I read that as being about files taken out of a linked folder, which doesn't happen here. The lead may read it more strictly.

## The review questions

**1. Moves.** Apart from B-1, I found no path that deletes a source before its copy is complete and synced. A failed read, write or sync, a cancel, and a failed file in a folder all keep the source. A failed or cancelled copy is removed.

**2. No-replace rename.** Nothing can be overwritten without Overwrite. The system call decides, and the fallback creates its file or folder new or not at all. A planned item whose name was taken fails; it isn't renamed (mutation M7).

**3. Folder into itself.** Compared by file identity, both as written and resolved. The tests cover path case, junctions and `subst`. The loop check compares only with the folders above, so a link to a sibling folder isn't called a loop. The 100-level limit reports what it leaves.

**4. Links inside a folder being moved.** On Windows, this head and `main` gave the same results:

| Case | Result on both |
| --- | --- |
| Junction to an outside folder, moved to another drive letter | The outside folder is emptied, its files arrive in the destination, the junction is gone, clean success |
| The same, on one volume, with the folder's own rename blocked by an open file | The junction moves as a link; the outside folder is untouched |
| A junction moved by itself to another drive letter | The outside folder is emptied, clean success |
| Junction to a sibling folder in the same album | The photos arrive under the link's name, and the real folder arrives empty |
| Dangling junction, in a folder or by itself | Arrives as an empty folder and the original is removed. Confirmed; B-2's fix covers it |

On Linux, a link to a folder is never entered, so nothing can be taken out of it. On filesystems without a no-replace rename, though, a moved folder now loses its links: N-5.

**5. Unlistable folder.** Confirmed. See B-2.

**6. Messages and counts.** The round-2 findings are fixed. What is still untrue: B-1 and B-2's clean successes, B-2's "1 of 1 items were moved", and N-1's "didn't match".

**7. UI thread and stale results.** From reading: the plan, the folder checks and the transfer all run on workers. A superseded plan is dropped in the service, and again in the flow. No other UI code starts a transfer, and an older batch's last signals are queued before a new plan can come back and be confirmed, so they can't be counted in the newer one.

**8. Whether the tests can fail.** Nine mutations, none from the implementer's list. Four were caught.

| Mutation | Result |
| --- | --- |
| M1 delete the source when its identity is unknown | **Survived** (N-3) |
| M2 ignore a cancel after the last chunk | Caught by `asset_group` |
| M3 drop the destination size check | **Survived**; the new byte count and the sync cover most of it |
| M4 leave a failed copy behind | Caught by `asset_group` |
| M5 never remove finished folders from the loop list | **Survived** (N-3) |
| M6 merge into a folder whose identity is unknown | **Survived** (N-3) |
| M7 rename a planned item whose name was taken | Caught by `asset_group` |
| M8 accept a stale plan in the flow | **Survived**; harmless, because the service never sends one |
| M9 don't mark a partly copied folder in the summary | Caught by `asset_group_ui` |

## Test output

Windows, at `7fd7739`:

```text
copy_move ........   Passed    1.40 sec    27 passed, 1 skipped
copy_safety ......   Passed    0.85 sec    11 passed, 1 skipped
asset_group ......   Passed   13.47 sec   137 passed, 1 skipped
asset_group_ui ...   Passed  133.62 sec    57 passed
```

The skips are the pipe test (Linux only), the cross-volume Overwrite (needs a second volume) and the file symbolic link (needs Developer Mode).

Linux (WSL Ubuntu, GCC, Qt 6.8.3), the same source, service tests only: 3 of 3 passed.

```text
asset_group   134 passed, 4 skipped
copy_move      23 passed, 5 skipped
copy_safety    10 passed, 2 skipped
```

**Hosted CI on this head:** `viewer` and both `core` jobs pass. In the `viewer` log, `folder_grid` (191 s) and `input_ui` (73 s) passed. `guard` is red from a run made before the lead retargeted the PR to `main` and added the `Large PR:` line. The branch merges with `main` at `c326602` without conflicts.

## Unverified

- A move between two real Windows volumes, and on a network share. `subst` stands in for the second volume.
- A share that drops partway through a listing (B-2) is from reading.
- Power loss during a move.
- The full suite and `docker build`, which are left to CI and the gate.
- S2 and S3 use the test hooks to place the edit; the rate in real use isn't known.
