# B1-REVIEW-R4: round 4 of PR 16

**Verdict: CHANGES REQUIRED.** Two blocking findings, both reproduced, both in the new `removeIfUnchanged` and the lines around it. They have one cause: "the source's state can't be read" is treated as an answer.
- **B-1:** when the source can't be read but its name is still there, the move deletes its own verified copy. If the source was on its way out, the photo is gone from both places.
- **B-2:** when the source's drive or share can't be reached, the move is reported as a clean success, although the original is still there.

Everything else asked of this round holds: known edits, unlistable folders, linked folders, shortcuts and cancellation.

- **Reviewer:** a fresh-context local Opus subagent on the lead's Windows PC. I implemented none of B1.
- **Reviewed:** `git diff d44bec8 48c66fa` (`48c66fa5ab5d95a06406f60d919bdf9e964a3b36`) on `claude/b1-asset-ui`, and the code it depends on.
- **Environment:** detached worktree, Windows 11, MSVC 2022, Qt 6.8.3. The probes use the service's public API and its fault points, only to force a file-by-file move and to time the other program's action.

## Blocking

### B-1. A move can delete the only copy left

- *Where:* `src/app/copy_move_service.cpp:553`, `if (!now.known || now != copied) return Removal::Changed;`, and `:1638`, which then removes the copy.
- *What:* `Changed` means "another version is still there, so our copy is outdated". It is also returned when nothing could be read. `occupiedOnDisk` answers true for a name it can't check, so this branch covers a file that is being deleted, an access error and some network errors.

| Probe | Result |
| --- | --- |
| Windows: another program deletes the source in the older way (`FileDispositionInfo`) while a reader has it open, just before the delete (`RemoveSource`) | Copy deleted. When the reader closes, the source goes too. **The photo is in neither folder** |
| The same, after the sync (`SyncFolder`) | The same: **in neither folder** |
| Windows: access to the source and its folder is denied at either point | Copy deleted, source kept, "it changed". Nothing lost, but it hadn't changed |
| Linux, by the same system calls in a small program, not through the service: the source is a symbolic link whose file is deleted in that window | `stat` fails and the link's name is still there, so this branch is taken and the copy is deleted; the link then points to nothing |

```text
## P3 delete pending | ok 0 failed 1
    FAIL  x.jpg | Changed: it changed while it was being moved, so it was left in place.
       copy absent <none>
       original after the reader closes absent <none>
   >>> PHOTO LOST
```

- *Why it blocks:* it loses a photo, and the report says it "was left in place". The lead accepted "source already gone: keep the copy" for this very reason; a source that is still going gets the opposite. It is new in this round. From reading (I didn't run these probes on it), `d44bec8` kept the copy and warned.
- *How likely:* the window is short, and Windows' own `DeleteFileW` on NTFS frees the name at once. Deletes on volumes without that, and programs that use the older form, leave a pending name while an indexer has the file open.
- *Fix:* return `Changed` only for a state that was read and differs. When the state is unknown, remove nothing and warn. That needs its own result and its own sentence in `TransferFlow.qml`, such as "It was copied, but the original couldn't be checked." The existing `SourceKept` texts say that it's now in both folders, or that the original was kept, and neither is certain here. `:1575` has the same flaw under Overwrite: an unreadable source counts as changed, and the finished temporary is thrown away. The UI doesn't offer Overwrite, but please fix it too.
- *Test:* the first row above. It needs no privilege.

### B-2. An unreachable drive or share is reported as a clean move

- *Where:* `copy_move_service.cpp:552` and `:1632`; for folders `:1413`. `occupiedOnDisk` (`numbered_name.cpp:43`) trusts `file_type::not_found`, and on Windows that includes "the path isn't found" (3) and "the network path isn't found" (53).

```text
//no-such-host-r4.invalid/share/a.jpg   win32 error 53   occupied false
//127.0.0.1/nosuchshare/a.jpg           win32 error 67   occupied true
Q:/a.jpg (no such drive)                win32 error 3    occupied false
```

| Probe: the source's `subst` drive is removed | Report | Original |
| --- | --- | --- |
| During the sync, after the sync, or just before the delete; a file | Clean success | Still there |
| The same three points; a folder | Clean success for the file and the folder | Still there |
| Access denied during the sync (`:1632`) | Clean success | Still there |

- *Why it blocks:* pull a memory card or lose a share while the last photo is being synced, and Glancelot says nothing, because a clean batch shows no summary. The user believes the card was emptied; it still holds the photos. No photo is lost, but the report is untrue. The lead asked that "already gone" can't be confused with this.
- *New or old:* `:1632` is older. The two later points are new: from reading, `d44bec8` warned there.
- *Fix:* call the source gone only when the system says this file isn't found **and** its folder can still be opened. Otherwise keep the copy and warn that the original couldn't be checked, with B-1's new sentence. Use the same test at `:1632`, where `QFileInfo::exists` also follows a shortcut: a dangling `.lnk` with an unknown identity is kept but reported clean (probe P7). The folder check at `:1413` needs it too.
- *Test:* the `subst` rows above.

## Non-blocking

- **N-1. An edit that keeps the size and restores the time is still lost** (the handoff's second gap). Confirmed at all four points. It is rare, since tools that restore the time usually write a new file, which the file ID catches. Comparing the change time as well (`FILE_BASIC_INFO::ChangeTime`, `st_ctime`) would nearly close it. That can go to B2.
- **N-2. An outdated copy can stay without a word.** `:1638` ignores a failed `QFile::remove(destPath)`. With the copy held open by another program, the move reports only "it changed", and the old copy stays in the destination under the photo's name (probe P6). Say so in the message.
- **N-3. A folder that can be listed but not entered** (Linux, mode `r--`) should report each file as "It no longer exists", which is untrue. From reading; it is still counted as a failure and nothing is removed.
- **N-4. A new UI test is flaky.** `aLinkLeftBehindByAMoveIsSaid` failed once in ten runs here (`asset_group_ui_tests.cpp:507`). It reads the dialog's text once, as soon as the first row shows; I think the second row wasn't there yet. Wait for each text with `QTRY_VERIFY_WITH_TIMEOUT`. Please fix it with the blocking findings, or it can turn a gate red.

## The three gaps the handoff names

| Gap | Judgement |
| --- | --- |
| Linux: a write between `stat` and `unlink` | Acceptable. There is no lock to use, and only a few instructions lie between them |
| Same size, time put back | Acceptable for now; see N-1 |
| Overwrite | Acceptable: the UI never sends that policy (`confirmPlan` passes only skip and keep both). It must be settled before B2 offers it |

## The review questions

**1. The delete.** Every edit I could read back was kept: same size, longer, through a hard link, by rename-over and by `ReplaceFileW`, on a path over 260 characters, and on a WSL network path.

- The handle shares read and delete but not write, so a writer blocks the delete, and both files stay with a warning.
- A file mapped for writing with its handle already closed is refused by Windows as well: both stay.
- A read-only source, and one held by a reader that refuses deletes, stay with a warning.
- In an asset, an edited sidecar stays and is reported, while the photo and the raw file move. The contract allows that.
- While the copy runs, the open source can't be replaced or renamed at all on Windows.

**2. Names left behind.** The POSIX delete acts on the checked handle, so it can't hit another file. The older form counts as success only once Windows has accepted it.

**3. Source already gone.** Confused with an unreachable source: B-2.

**4. Unlistable folders.** Checked with real denied permissions as well as the fault point. Nothing is created for the folder, nothing is removed, and it counts as a failure, alone, nested and behind a junction.

**5. Linked folders.** A junction and a volume mount-point link (by volume GUID, to my own folder), nested and as the item itself: a move leaves the link and the linked photos alone, and a copy follows them. Directory symbolic links weren't run on Windows.

**6. Shortcuts, the Linux rename, cancel.** Shortcuts pass. From reading, the `mkdir` plus `rename` fallback can only replace an empty folder and cleans up its own. A cancel at six points, the listing and the delete included, never left a photo in neither place, or a partial file.

**8. The new text and the dialog.** "It's a link to a folder, so it was left where it was." is true wherever `LinkKept` is raised. I looked at the handoff's captures at 560 and 1180 px: nothing is cut off, and Close has the focus. "It changed after you confirmed" is untrue in B-1's cases.

**7. Speed.** 1,000 files of 20,000 bytes in one folder, copied one by one, both builds run back to back in one slot. The machine was busy and slow, and it grew slower during the second pair.

| Median of six runs | `d44bec8` | `48c66fa` |
| --- | --- | --- |
| Copy, first pair | 7.9 s | 7.5 s |
| Move, first pair | 9.2 s | 8.7 s |
| Copy, second pair | 9.7 s | 11.5 s |
| Move, second pair | 12.0 s | 13.7 s |

The new version was faster in the first pair and slower in the second, so no difference shows above the noise. The call from the GUI thread returned within 0.15 ms every time. Large single files weren't timed; the added work is per file, not per byte.

**9. Mutations.** Fourteen of my own, each built and run against `asset_group`, `copy_move` and `copy_safety`, with an unchanged control that passed. Ten were caught.

| Mutation | Result |
| --- | --- |
| R1 the delete handle lets others write | Caught |
| R2 modified time not compared | Caught |
| R3 file ID not compared | Caught |
| R4 any unreadable source counts as gone | **Survived**: no test covers the branch of B-1 |
| R5 the replaced file is deleted after a late edit (Overwrite) | Caught |
| R6 the second link rule removed | **Survived on Windows**, where it needs a directory symbolic link. The handoff's `n2-link-has-no-rule` catches it on Linux |
| R7 the folder is created although it can't be listed | Caught |
| R8 `rmdir` even after a failed child | **Survived**; harmless, because a folder that isn't empty can't be removed |
| R9 bytes copied not compared | Caught |
| R10 the delete handle follows links | **Survived**; needs a file symbolic link, which this account can't make |
| R11 the source's state read after the copy | Caught |
| R12 a junction isn't a folder link | Caught |
| R13 a link kept without a word | Caught |
| R14 a failed removal called a success | Caught |

My first run of these was invalid: the runner read an empty output stream, so everything seemed to survive. The table is from the corrected run.

## Test output

Windows, at `48c66fa`:

```text
copy_move ........   Passed    1.68 sec    27 passed, 1 skipped
copy_safety ......   Passed    1.01 sec    11 passed, 1 skipped
asset_group ......   Passed   18.98 sec   171 passed, 2 skipped
asset_group_ui ...   Failed  162.19 sec    59 passed, 1 failed
  FAIL!  : AssetGroupUiTests::aLinkLeftBehindByAMoveIsSaid() 'shown.contains("Not moved") && shown.contains("Done, check it")' returned FALSE. ()
```

The failed test then passed eight times by itself, and the whole suite passed on a rerun: 60 passed, 146.40 sec.

**Hosted CI on this head** (run 51024371346): everything passed, `ci-ok` included. `linux-viewer` passed 59 of 59 and `viewer` 60 of 60; both include the four suites above.

## Unverified

- **The Linux tests, locally.** Ubuntu-24.04 in WSL has no Qt or CMake, I was told not to start the default distribution, and I didn't download a toolchain. Hosted `linux-viewer` ran them. My Linux probes and mutations are therefore missing, and B-1's Linux row comes from a small program that makes the same system calls.
- FAT and exFAT, a real memory card, and an SMB share. A WSL network path stood in for a share: a move from it, a move to it and an edited source there all behaved.
- Links made with a symbolic link on Windows.
- The pending delete in B-1 and the removed drive in B-2 were placed with the test hooks; how often they happen isn't known.
- The keyboard in the results dialog, beyond the focus on Close.
- The full suite and `docker build`, which are left to CI and the gate.
