# B1-HANDOFF: ASSET-GROUP + F022

Implementer: local Claude subagent on the lead's Windows PC (round 1); a cloud session (round 2). Contract: [docs/contracts/ASSET-GROUP.md](../contracts/ASSET-GROUP.md), frozen. Written for the lead and the fresh reviewer.

## Branches, PRs and tips

Three stacked PRs, because the packet came to about 3,400 changed lines and the target is about 1,500 per PR.

| Part | Branch | PR | Base | Tip | Changed lines (excluding docs and catalog) |
| --- | --- | --- | --- | --- | --- |
| 1, grouping | `claude/b1-asset-group` | [#13](https://github.com/dvortsis/glancelot/pull/13) | `main` | `e0e76ca` | 1133 |
| 2, scoped plans | `claude/b1-asset-services` | [#14](https://github.com/dvortsis/glancelot/pull/14) | part 1 | `8650d78` | 1067 |
| 3, confirmations | `claude/b1-asset-ui` | [#16](https://github.com/dvortsis/glancelot/pull/16) | part 2 | round 2: see below | 1185 in round 1 |

Part 1 needs no other part. Part 2 sits on part 1's exact tip, and part 3 on part 2's exact tip.

## Round 5 review fixes (December 22, 2026)

The findings of `docs/verification/B1-REVIEW-R5.md` (`55a4304` on `claude/review-b1-r5`). `main` was not merged again.

**Base:** `c7be950`. **The fix range is `c7be950..2f3da62`**, one commit. Anything later is this handoff and its evidence.

| Item | Result |
| --- | --- |
| B-1 | Fixed. The 17 labels in `AssetCompanions`, `RenameFlow`, `TransferFlow` and `UiRadioButton` are plain text. `DeleteFlow`'s labels already were. B1's components have no tooltips, and their accessible names are plain strings |
| B-2 | Fixed. If the unfinished copy stays and the original is gone, the dialog says "It wasn't fully copied, and the original wasn't found. The unfinished copy couldn't be removed. Check “D:\Photos” for it." If the original can't be read, it says "couldn't be checked". Neither adds "Files that weren't transferred are still where they were." |
| B-2, the UI test | `CopyLeft` now means that the original was read and is there, so its row still expects the line and is renamed to say so. The two uncertain cases have their own rows, which expect no line |
| N-1 | Not fixed, because it isn't a few lines. **To settle before B2 offers Overwrite:** if the replace fails, the original can't be found and the copy can't be renamed to a free name, the copy keeps its temporary name, and the next Overwrite into that folder removes it. A name that the sweep doesn't match would do. Nothing sends Overwrite in 1.0 |
| N-2 | Still untested: whether reading an online-only file changes its change time, so that the first move to another drive is refused |

**The other results.** The line is hidden when a result starts with `Missing`, `Unreadable`, `Interrupted`, `PartialLeft` or `CopyUnconfirmed`. Checking the rest found two more cases, both fixed: a file that can't be opened and a folder that can't be listed were reported as if the original were there. The original is now checked again, and one that isn't proven there is `Unreadable`. A removed unfinished copy now also tells "wasn't found" from "couldn't be checked". An original that changed and then disappeared is no longer called "left in place".

**Fail-before.** [fail-before-round5-fixes.txt](../verification/B1/fail-before-round5-fixes.txt): 7 mutations, each caught. The new tests are `aPartialCopyThatStaysNeverVouchesForItsSource`, `aSourceLostWhileItIsOpenedIsUnreadable`, `anOriginalThatIsGoneIsNotSaidToBeWhereItWas` and `namesWithTagsShowAsTyped`. The branch for a single file that can't be opened has no test of its own; the folder's has. Neither has the case of an original that changed and then disappeared.

**Grant check.** `copy_move_service.cpp`, the four QML files above, the two `asset_group` test files, the catalog (776 messages, 3 new), this handoff and `docs/verification/B1/`.

**ctest** on the code of `2f3da62`. Windows 11, MSVC 2022, Qt 6.8.3, offscreen, in a build slot, on the performance cores:

```text
1/6 Test #36: copy_move ........................   Passed    2.08 sec    27 passed, 1 skipped
2/6 Test #37: copy_safety ......................   Passed    1.06 sec    11 passed, 1 skipped
3/6 Test #48: translation_coverage_ui ..........   Passed   35.31 sec
4/6 Test #54: asset_group ......................   Passed   23.30 sec    228 passed, 2 skipped
5/6 Test #55: asset_group_ui ...................   Passed  139.32 sec    70 passed
6/6 Test #66: literal_text_ui ..................   Passed   12.06 sec    79 passed
```

```text
Windows, gate lock   input_ui 35 passed, 1 skipped (88.79 sec)
Linux (WSL)          copy_move 23 passed, 5 skipped; copy_safety 10/2; asset_group 211/13
```

Not run: the full suite, `docker build`, `folder_grid` and the UI tests on Linux.

## Round 5 (December 22, 2026)

A local Opus subagent fixed the findings of `B1-REVIEW-R4` (`c131c59`) and swept the whole service for the same mistake. Part 3 only.

**Exact base:** `48c66fa`. **The fix range is `48c66fa..7d7da88`**, with its last code or test change in `47c3199`. After it, `main` at `c434979` was merged as `c07aa5b`, because GitHub reported a conflict; see "The merge". Anything later is this handoff.

| Item | Result |
| --- | --- |
| B-1 | Fixed. A source counts as changed only when it was read and differs. A source that can't be read keeps itself and its copy, with a warning |
| B-2 | Fixed, for files and folders. A source counts as gone only when nothing has its name **and** its folder still opens and is the same folder as before the copy |
| Sweep | Done: the table below |
| N-1, change time | Compared too. It was a small addition, because the same open file answers it |
| N-2, outdated copy | Said in the report, with the folder to look in. The same goes for an unfinished copy that can't be removed |
| N-3 | Fixed by the sweep: "It couldn't be read" |
| N-4, flaky test | Fixed: see "The flaky test" |

**Two rules** come out of it, and everything in the table follows them:
- The source is deleted only if both the source and our copy were just read and neither has changed.
- A complete copy is taken back only if the source was just read and is there.

**What the user reads** when the original can't be checked: "The original couldn't be checked after copying. The copy is in “D:\Photos”. Check the original before you delete anything." The item counts as moved and is listed as "Done, check it".

### The state table

`conditionOf` answers unchanged, changed, gone or unknown for a source; `presenceOf` answers present, gone or unknown for a name. "Unknown" covers an access error, a file still being deleted, a drive or share that can't be reached, and another card or an empty mount folder where the source's folder was.

**Sources**

| Where | Unchanged or present | Changed | Proven gone | Unknown | Test for unknown |
| --- | --- | --- | --- | --- | --- |
| Item starts (`processItem`) | Goes on | Not known yet | "It no longer exists" | "It couldn't be read"; nothing made | `aSourceThatCannotBeReadIsNotCalledMissing` |
| A link's target, for "broken link" | Followed on a copy | - | Broken link | "It couldn't be read" | The same |
| Confirmed item against its plan (`compareToSnapshot`) | Runs | Left, "changed" | "No longer exists" | "It couldn't be read"; left | `aPlanSaysUnreadableNotGone` |
| Planning (`buildTransferPlan`) | In the plan | - | Rejected, "missing" | Rejected, "can't be read" | The same |
| State before the first read | Recorded | - | Not copied | Not copied, nothing made | `aSourceThatCannotBeReadIsNotCalledMissing` |
| Folder listing, and opening a file | Listed, opened, or "couldn't be read" while the original is there | - | "It couldn't be read", and nothing says that it is still there | The same; nothing made or removed | The same, `aFolderThatCannotBeListedIsAFailure` and `aSourceLostWhileItIsOpenedIsUnreadable` |
| After the copy, before the delete (`removeIfUnchanged`) | Deleted, or "couldn't be removed" | Left; our copy taken back | Copy stays, clean | Both stay, warning | `aSourceThatCannotBeCheckedIsKept` |
| The same, when source and copy can't be told apart | Both stay, warning | Both stay, warning | Copy stays, clean | Both stay, warning | The same, "sync" rows |
| Folder after its files moved | `rmdir`, or "couldn't be removed" | Another folder there: left, warning | Clean | Left, warning | `aFolderThatCannotBeCheckedIsLeft`, `anotherFolderInItsPlaceIsNotRemoved` |
| Overwrite, before the replace | Replaces | Stops, target untouched | Replaces: the copy may be the last | Replaces, then warns | `anOverwriteWithAnUnknownSourceKeepsTheNewCopy` |
| Overwrite, the replace fails | Temporary removed | Temporary removed | Complete copy kept as "name (2)" | The same | The same |
| Failed or cancelled copy (`takeBack`) | Our copy removed | Our copy removed | Complete: both stay. Partial: removed, and "the original wasn't found" | Complete: both stay. Partial: removed, and "the original couldn't be checked" | `aFailedCopyIsTakenBackOnlyWhileTheSourceIsThere` |
| The same, when a partial copy can't be removed | Copy named, "check the folder" | Copy named, with "it changed" if that stopped the copy | Copy named, and "the original wasn't found" | Copy named, and "the original couldn't be checked" | `aPartialCopyThatStaysNeverVouchesForItsSource` |
| Shortcut test (`isShortcut`) | Copied as a file | - | See item starts | Read fails, so nothing is entered or made | `anUnreadableShortcutTakesNothingFromItsTarget` |

**Targets, copies and folders on the way**

| Where | Present | Changed | Proven gone | Unknown | Test for unknown |
| --- | --- | --- | --- | --- | --- |
| Name check, unplanned (`resolveCollision`) | By policy | - | Name used | "Couldn't be written"; nothing made. Skip used to say nothing | `aTargetThatCannotBeCheckedIsNeitherFreeNorTaken` |
| Name check, confirmed item | "Destination changed" | - | Name used | "Couldn't be written" | `aPlanSaysUnreadableNotGone` |
| Name check, whole asset | Whole asset left | - | Runs | Whole asset left, "couldn't be written" | The same |
| Destination folder, confirmed | Used | - | "Couldn't be written"; not made again, since its drive may be gone | The same | The same |
| Name taken again while creating a file or folder | Next name, or "destination changed" | - | "Couldn't be written" | "Couldn't be written" | `aTargetThatCannotBeCheckedIsNeitherFreeNorTaken` |
| Numbered names (`occupiedOnDisk`), and names in a folder the plan couldn't list | Next number | - | Used | May be offered; creating it never replaces anything, so it fails and says so | From reading |
| Our copy, when verified | Goes on | Wrong size: taken back | Both stay, "couldn't be confirmed" | The same | `aCopyThatCannotBeConfirmedKeepsTheSource` |
| Our copy, right before the source is deleted | Source deleted | Source stays, "couldn't be confirmed" | The same | The same | The same |
| Our copy, when taken back | Removed, or said that it stays | Stays, said | Nothing to do | Stays, said | `aCopyThatStaysBehindIsSaid` |
| Overwrite's temporary, when verified | Replaces | Discarded; source and target untouched | The same | The same | `anOverwriteThatCannotCheckItsCopyChangesNothing` |
| Overwrite's target | Checked, then replaced | - | Plain rename, which never replaces | Refused | `aTargetThatCannotBeCheckedIsNeitherFreeNorTaken`, `aReplaceThatCannotCheckItsFilesRemovesNothing` (Linux) |
| Windows' backup of the target | Put back, or named | - | Error reported | Named as "may be kept as"; never "original kept" | `aReplaceThatCannotCheckItsFilesRemovesNothing` |
| Source and existing destination folder the same? | Refused | - | - | Refused | `aFolderOfUnknownIdentityIsNotMergedInto` |
| Folder inside itself, or a loop | Refused | - | - | Compared by path, then stopped by the guard on the made folder or the depth limit | `aFolderCopiedIntoItselfPastTheCheckStillEnds` |

Reads that decide nothing about a file: `isSameVolume` only chooses whether to try a rename, and the rename refuses another volume; `collectStats` only feeds the progress total; `removeStaleTemporaries` goes by name and reads no state.

### The flaky test

The test took one snapshot as soon as the first row's text appeared. The list makes its rows over several frames and grows as it does. With a counter in the old test, 1 run in 30 failed, and it had made 1 of 2 rows, with a list height of 0. `waitForResults` now waits until every result has its row. Every test that reads the results dialog's text uses it, because some had the same pattern.

After the fix: 30 clean repeats in a row, on the performance cores.

### The merge

`c07aa5b` merges `main` at `c434979` (batch 3). For the fresh reviewer, with `git show c07aa5b`:

- **One conflict, `CMakeLists.txt`**, in the source list of `glancelot_platform`. B1 had added `asset_group.cpp` and `numbered_name.cpp` at the end of the list, and E1 had added `resource_ledger.cpp` at the same place. Both are kept, and only the closing parenthesis moved. Root CMake is lead-owned; nothing else in it was edited by hand.
- **Merged by git without a conflict**, but changed on both sides: `ui/Main.qml`, `ui/DeleteFlow.qml`, `ui/RenameFlow.qml`, `ui/TransferHud.qml` and the catalog. Every line that either side added is still there. `lupdate` finds 773 messages, none new.
- `ui/PhotoGrid.qml` (the right-click fix) and `tests/input_ui_tests.cpp` are `main`'s, unchanged. `main` touched none of the files that hold this round's fixes.

Targeted tests on the merged tree:

```text
Windows   copy_move 27 passed, 1 skipped; copy_safety 11/1; asset_group 225/2; asset_group_ui 66/0; translation_coverage_ui passed
Linux     copy_move 23 passed, 5 skipped; copy_safety 10/2; asset_group 208/13
```

`glancelot.exe` also builds. `input_ui`, `folder_grid` and the full suite were not run here, as instructed, so the right-click fix together with B1 is checked only by hosted CI and the gate.

### Round 5 checklist

**1. Fail-before.** [fail-before-round5.txt](../verification/B1/fail-before-round5.txt): 36 Windows service, 7 UI and 6 Linux mutations. Each one fails at least one test. Among them are "any unreadable source counts as gone" and "counts as changed", which are the two findings. Three survived the first run (`unknown-planned-target-is-taken`, `gone-destination-made-again`, `r4-gone-is-unknown`); new assertions now catch them. The first run of the UI suite had two failures, because `failureText` had gained an argument that an older test didn't pass; the test now passes it.

**2. Grant check.** `git diff --name-only 48c66fa..<tip>`: `src/app/copy_move_service.cpp`, `copy_safety.hpp`, `asset_group.cpp`, `asset_group_internal.hpp`, `mutation_service.cpp`, `ui/TransferFlow.qml`, the two `asset_group` test files, `tests/copy_safety_test_support.hpp`, the catalog (752 messages, 5 new), this handoff and `docs/verification/B1/`. `mutation_service.cpp` has one new line: rename shares the plan's check, and would otherwise say "it changed" about a file nobody could read.

**3. ctest** at `47c3199`. Windows 11, MSVC 2022, Qt 6.8.3, offscreen, in a build slot, on the performance cores:

```text
1/5 Test #36: copy_move ........................   Passed    2.15 sec    27 passed, 1 skipped
2/5 Test #37: copy_safety ......................   Passed    1.32 sec    11 passed, 1 skipped
3/5 Test #48: translation_coverage_ui ..........   Passed   45.57 sec
4/5 Test #54: asset_group ......................   Passed   21.81 sec    225 passed, 2 skipped
5/5 Test #55: asset_group_ui ...................   Passed  200.33 sec    66 passed
```

Linux (WSL Ubuntu, GCC, Qt 6.8.3), service tests only:

```text
1/3 Test #36: copy_move ........................   Passed    2.24 sec    23 passed, 5 skipped
2/3 Test #37: copy_safety ......................   Passed    0.82 sec    10 passed, 2 skipped
3/3 Test #53: asset_group ......................   Passed   10.71 sec    208 passed, 13 skipped
```

**4. Decisions and open questions.** Decisions 45 to 49, and 41 is replaced. No new questions.

## Round 4 (December 22, 2026)

*Round 5 replaced parts of this section: an original that can't be read no longer counts as changed or gone, the change time is compared, and a source that can't be read before the copy isn't copied.*

A local Opus subagent fixed the findings of `B1-REVIEW-R3` and the lead's rule for linked folders. Part 3 only.

**Bases:** round 3's tip `7fd7739`. `origin/main` at `c26891d` was merged first, as `d44bec8`, without conflicts. **Code tip:** `e32e795`. Review with `git diff d44bec8..<tip>`.

| Item | Result |
| --- | --- |
| B-1 | Fixed. The source's identity, size and modified time are recorded before the first read and compared right before the delete. If they differ, or can't be read, the source stays, our copy is removed and the item is reported. See "The delete" |
| B-2 | Fixed. The listing reports errors, also partway, and runs before the destination folder is created. Nothing is created or removed for a folder that can't be listed, and it counts as a failure. A dangling junction is reported as a broken link |
| N-1 | Fixed. A `.lnk` is copied and moved as the file it is, whether it points to a file, a folder or nothing. Its own size is compared |
| N-2, the lead's rule | Done. A move doesn't enter a junction or link to a folder. The link stays and is listed, and the folder around it is a success with the "couldn't be removed" warning. The same goes for a link moved by itself. A rename still carries the link along, and copies still follow live junctions |
| N-3 | Tests added for M1, M5 and M6. `FaultPoint::Identify` makes an identity unknown |
| N-4 | Recorded, not fixed: see open question 7 |
| N-5 | Fixed as asked: `mkdir`, then `rename(2)`, then `rmdir` if the rename fails. For folders only; a file still copies |

**The delete (B-1)**
- On Windows, the check and the delete go through one handle that lets no other program write, so nothing can change in between. If a program already has the file open for writing, the delete is refused: both files stay, with the usual warning. Links, and volumes that refuse a delete through a handle, are checked and then deleted by name, with a very short gap in between.
- The delete frees the name at once, as `DeleteFileW` does, even while an indexer or a virus scanner has the file open. Without that, its folder stayed with a false warning (`aSourceBeingReadIsStillRemovedAtOnce`). A volume that doesn't support it gets the older form, where that can still happen.
- If the final check can't tell whether source and copy are separate files, both stay with a warning, as before this round. If the source's size and time can't be read before the copy starts, the item fails verification: the source stays and our copy is removed, for plain copies too.
- On Linux there is no such lock. A write between the `stat` and the `unlink` would still be lost.
- An edit that keeps the size **and** puts the old modified time back, in the same file, isn't noticed. The plan's own check has the same limit.
- Under Overwrite the check also runs before the target is replaced. After that, an edited source stays, but the older copy stays too, because the old target is already gone. The UI doesn't offer Overwrite yet.

**One change from the brief.** If the source is gone by the time of the delete, the copy is kept and the move succeeds. Removing it could remove the only copy left.

**A test changed its setup.** Listing before creating means a folder copied into itself past the check no longer sees the folder it is making. `aFolderCopiedIntoItselfPastTheCheckStillEnds` now copies into a subfolder, which still reaches that guard.

### Round 4 checklist

**1. Fail-before.** [fail-before-round4.txt](../verification/B1/fail-before-round4.txt): 21 Windows service, 4 UI and 7 Linux mutations. Each one fails at least one test. One of them, `n2-link-counted-through`, survived the first run; a new assertion now catches it. Round 3's record still describes `0a9375a`; it wasn't rerun.

N-5 was also run without a fault point, on `/mnt/c` in WSL, which refuses the no-replace rename. The folder is renamed with its link, and the test fails with the fix removed.

**2. Grant check.** `git diff --name-only d44bec8..<tip>`: `src/app/copy_move_service.cpp`, `src/app/copy_safety.hpp`, `ui/TransferFlow.qml`, the two `asset_group` test files, `translations/glancelot_en_XA.ts` (747 messages, 1 new), this handoff and `docs/verification/B1/`.

**3. ctest** at `e32e795`. Windows 11, MSVC 2022, Qt 6.8.3, offscreen, in a build slot:

```text
ctest -R '^(asset_group|copy_move|copy_safety|asset_group_ui)$'
1/4 Test #36: copy_move ........................   Passed    1.35 sec    27 passed, 1 skipped
2/4 Test #37: copy_safety ......................   Passed    0.81 sec    11 passed, 1 skipped
3/4 Test #54: asset_group ......................   Passed   19.77 sec   171 passed, 2 skipped
4/4 Test #55: asset_group_ui ...................   Passed  136.66 sec    60 passed
```

Linux (WSL Ubuntu, GCC, Qt 6.8.3), service tests only:

```text
1/3 Test #36: copy_move ........................   Passed    0.83 sec
2/3 Test #37: copy_safety ......................   Passed    0.41 sec
3/3 Test #53: asset_group ......................   Passed    7.83 sec   160 passed, 12 skipped
```

New skips: the shortcut rows, `aSourceOpenForWritingIsKept` and `aSourceBeingReadIsStillRemovedAtOnce` run only on Windows, `aFolderRenameWithoutNoReplaceNeverReplaces` only on Linux. Both sides were run this round.

**4. Decisions and open questions.** Decisions 41 to 44 and question 7, below. Open question 6 is closed by the lead's rule, and question 5 by B-2.

**For the queue.** FILE-SAFETY-02 part (a) overlaps this round: links in moves and `.lnk` files are done here. What it still has is copies, which follow live junctions, and Overwrite's checks, which still look through a shortcut to its target.

## Round 3 (December 21, 2026)

A local Opus subagent fixed the findings of `B1-REVIEW-R2` (`68aac09`) and two file-safety items the lead added during the round. Part 3 only.

**Exact base:** `b316ced`. **Code tip:** `0a9375a`; the commit after it is this handoff and its evidence. `main` was not merged. Re-review with `git diff b316ced..<tip>`.

| Item | Result |
| --- | --- |
| N-1 | Fixed. `copy_safety::renameNoReplace` is `MoveFileExW` with no flags, or `renameat2` with `RENAME_NOREPLACE`. If it fails for any reason, the `NewOnly` copy decides. Folders use the same rename, then a single `mkdir` that fails if the name is taken, so a folder that just appeared is never merged into. Only Overwrite merges |
| N-7 | Fixed. A moved folder that is still there afterwards is a success with a `SourceKept` warning. A folder with a failed file, or stopped by Cancel, is reported as `Incomplete`, for copies too, and so is every folder around it |
| N-2 | Fixed, in the plan (`insideItself`) and again in the worker for `enqueueTransfer`. See "How N-2 works" |
| N-3 | Fixed. Cancel has its own message, and the footer is left out when an item is missing |
| N-4 | Fixed. The summary counts the items pasted, not the files inside folders. After Cancel, the title also counts the items that never started |
| N-5 | Fixed. A dangling link is reported, alone or inside a folder. Listing links that way also lists pipes and devices on Linux, so anything that isn't a regular file is refused before it is opened: opening a pipe would hang the worker |
| N-6 | Fixed. Both tests now run on Windows; see "Skipped tests" |
| Lead 1: sync before delete | Fixed. See "Sync before delete" |
| Lead 2: modified time | Done. Set on the open copy after the last write, for new and replaced files. If the volume refuses it, the item is still a success |

**Found on the way**
- **An ordinary deep folder crashed the copy.** Each folder level kept a 64 KB buffer on the worker's 1 MB stack, which is why N-2 overflowed at 15 levels. Any real tree about that deep would have crashed too. The buffer is now off the stack, and a transfer goes at most 100 folders deep. A deeper folder is reported.
- **Taken names over 260 characters looked free on Windows** (`occupiedOnDisk`). `NewOnly` still prevented an overwrite, but "keep both" failed instead of numbering. Fixed, because N-1's folder handling depends on it.
- **A link inside the source that leads back up it was followed round and round.** A junction to a parent folder was copied again at every level, up to the depth limit. A folder that is already being copied is now reported as a loop and not entered. The check runs only when files are copied one by one, so a move by rename still takes the link along as it is.
- **The results title left out items that never started after Cancel.** It now counts everything in the paste that wasn't transferred.

**How N-2 works.** The folder is compared by file identity with every folder the destination stands in, both as written and after `GetFinalPathNameByHandleW` (or `canonicalFilePath` on Linux) resolves it. That covers path case, links, junctions, `subst` drives and mounted folders. If a volume gives no file identity, resolved path text is compared, and an unknown is never a refusal by itself. If an alias still gets past the check, the worker refuses to enter the folder it is creating, so the copy ends after one level.

**Sync before delete.** This applies to every move that has to copy: another volume, or a failed rename, including N-1's fallback.
- The new file is synced, and the bytes copied must match as well as the size, before the source is removed.
- On Linux the folder holding the copy is synced too, and so is the parent of each folder the move creates. This is best effort, as in `replaceFileAtomically`.
- A failed sync keeps the source, removes our copy and says so.
- A plain copy is not synced, because its source stays.

**Does the kept modified time confuse change detection?** From reading the code, no.
- The decode cache and the grid compare a revision that also holds the file's ID, creation time and change time, not only size and modified time.
- The transfer, delete and export snapshots compare identity as well.
- The viewer clears its cache after every transfer.

### Round 3 checklist

**1. Fail-before.** [fail-before-round3.txt](../verification/B1/fail-before-round3.txt) has 40 Windows and 6 Linux mutations, all rerun on `0a9375a`. Each one fails at least one new or changed assertion. Two need explaining:
- `n1-qfile-rename-back` fails because the hook that takes the name sits inside the new helper and is never reached. `n1-replace-flag` is the one that shows data loss: the other program's file is replaced.
- `n2-buffer-on-the-stack` fails by crashing with `0xC00000FD`, as the review's probe did.

**2. Grant check.** `git diff --name-only b316ced..0a9375a`, plus this commit's files:

| Files | Grant |
| --- | --- |
| `src/app/copy_move_service.cpp`, `copy_safety.hpp`, `numbered_name.cpp` | Implementation under `src/app/` |
| `ui/TransferFlow.qml` | B1 component |
| `tests/asset_group_tests.cpp`, `tests/asset_group_ui_tests.cpp` | B1 tests |
| `translations/glancelot_en_XA.ts` | Regenerated with lupdate 6.8.3: 746 messages, 14 new |
| `docs/handoff/B1-HANDOFF.md`, `docs/verification/B1/*` | Handoff and evidence |

Nothing in `include/`, CMake, `.github/`, `scripts/` or the queue changed.

**3. Exact base.** `b316ced`, on part 2's tip `8650d78` as before.

**4. ctest** at `0a9375a`. Windows 11, MSVC 2022, Qt 6.8.3, offscreen, in a build slot:

```text
ctest -R 'asset_group|copy_move|copy_safety|command_handlers_ui|command_routing|translation_coverage_ui'
1/7 Test #36: copy_move ........................   Passed    1.97 sec
2/7 Test #37: copy_safety ......................   Passed    1.02 sec
3/7 Test #48: translation_coverage_ui ..........   Passed   34.75 sec
4/7 Test #50: command_routing ..................   Passed   18.29 sec
5/7 Test #51: command_handlers_ui ..............   Passed  112.90 sec
6/7 Test #54: asset_group ......................   Passed   17.05 sec
7/7 Test #55: asset_group_ui ...................   Passed  125.22 sec
100% tests passed out of 7
Total Test time (real) = 311.61 sec
```

QTest totals: `asset_group` 137 passed, 1 skipped; `asset_group_ui` 57 passed; `command_handlers_ui` 35 passed; `command_routing` 7 passed; `copy_move` 27 passed, 1 skipped; `copy_safety` 11 passed, 1 skipped; `translation_coverage_ui` 10 passed.

Linux, the same source in WSL Ubuntu on this PC (GCC, Qt 6.8.3), service tests only:

```text
1/3 Test #36: copy_move ........................   Passed    1.23 sec
2/3 Test #37: copy_safety ......................   Passed    0.58 sec
3/3 Test #53: asset_group ......................   Passed    7.40 sec
100% tests passed, 0 tests failed out of 3
```

`asset_group` there: 134 passed, 4 skipped. No baseline failures on either platform.

**Skipped tests (N-6).** The two tests the review named now run on Windows and Linux. The dangling-link test uses a junction on Windows, which needs no privilege. The kept-source test uses `GLANCELOT_CROSS_VOLUME_DIR` or `/dev/shm` when there is one, and otherwise forces the rename to fail. What still skips:

| Test | Skips on | Run by |
| --- | --- | --- |
| `asset_group` `aPipeInAFolderIsReportedNotWaitedOn` | Windows | This round, WSL |
| `asset_group` `aFolderIsNeverPutIntoItself`, "other case" and "drive" rows | Linux | This round, Windows |
| `copy_move` `testOverwriteMoveCrossVolume` | Windows without `GLANCELOT_CROSS_VOLUME_DIR` | This round, WSL (`/dev/shm`) |
| `copy_safety` `fileSymlinkToTargetIsRefused` | Windows without Developer Mode | This round, WSL |

**5. Round 3 decisions and open questions.** Decisions 34 to 40 and questions 3 to 6, below.

## Round 2 (December 17, 2026)

A cloud session redid round 2 on part 3 only, from `0324e94`, against the findings in B1-REVIEW. One commit per step, each pushed:

| Commit | Step | What |
| --- | --- | --- |
| `4fe8693` | R1 | Merged `origin/main` (`15a8fe8`). Cut, copy and paste are handled in `TransferFlow`'s own `Connections` (EN-07), not `TransferHud`. `command_handlers_ui` follows: section renamed, `cutAndCopyMarkTheSelection` checks the flow's copy, new `pasteWithACollisionAsksFirst`, `TransferFlow` row in `loupeEndsBeforeAMovedHandlerActs`. Catalog regenerated |
| `6ac95da` | R2, R3 | `buildTransferPlan` reads the destination once (`NameSet::read`, every entry, links included, cancellable) and follows the volume's case rule. Assets are keyed by the expansion's group, not by stem or path, and the number search runs across the whole asset. The shared numbered-name helper is `src/app/numbered_name.{hpp,cpp}` |
| `ddd1609` | F-007 | The worker never truncates or writes through a taken name. The direct open is `WriteOnly | NewOnly`. A planned name that is now taken fails as `DestinationChanged`; an unplanned one is resolved again, up to 3 times. An exhausted search gives no target and fails, never the original name. A link, dangling included, counts as taken (`occupiedOnDisk`, `symlink_status`). Before an asset's first member, every member's target is checked; if any is taken, the whole asset is skipped and reported |
| `89464b7` | R4 | A copy into its own folder: when the only collisions are with the items themselves and nothing else needs deciding, it runs straight through as keep-both, with no dialog. Anything else to decide still asks |
| `c80bbf1` | F-008 | Copy and move results: per-item failures, and successes that carry a warning (a move that copied but kept its source), stay in a summary until closed. A clean batch shows none. The service reports a kept source as one success with a warning, not a failure and a success. Messages are mapped to plain sentences |
| `88ac8e9` | R5 to R9 | R5: test for a budget-stopped read. R6: `aSlowPlanCanBeCancelled` waits for the withdrawn plan's watcher to go (10 s deadline) instead of `qWait(1000)`. R7: a move clears the clipboard only while it still holds the pasted paths. R8: only the budget ends the lookups; an unreadable folder is passed. R9: `confirmPlan`'s failure branch calls `discardPlan()` |
| `fcefd1d` | R10 | Production lines moved from `cmake/AssetGroupTests.cmake` into root `CMakeLists.txt`, marked `# B1` (lead grant). Also adds `fail-before-round2.txt` |
| this commit | | Handoff |

### Round 2 checklist

**1. Fail-before.** [docs/verification/B1/fail-before-round2.txt](../verification/B1/fail-before-round2.txt) records 32 mutation runs, each applied alone, built and run with the targeted test functions, then reverted. Every new or changed assertion failed under at least one. Two runs passed, and the file notes both:
- The first `f007-exhausted-gives-target` survived because `NewOnly` still refused the write. The assertion now requires the "No numbered name is free" failure, and both its re-run and `f007-pre-fix-pair` (truncating open plus the old target fallback) fail.
- The first R6 draft waited on a sentinel plan, and `r6-withdraw-skipped` showed that the sentinel itself supersedes a plan left un-withdrawn. R6 now waits on the plan's watcher, and the re-run fails.

| Item | Mutations caught |
| --- | --- |
| R1 | `r1-paste-bypasses-flow`, `r1-mark-twice`, `r1-mark-skips-flow` |
| R2 | `r2-stat-per-name`, `r2-platform-case-rule`, `r2-links-not-listed`, `r2-search-ignores-cancel`, `r2-read-ignores-cancel` |
| R3 | `r3-keyed-by-path`, `r3-asset-keyed-by-stem`, `r3-no-asset-check` |
| F-007 | `f007-truncate`, `f007-links-follow`, `f007-exhausted-gives-target`, `f007-pre-fix-pair` |
| R4 | `r4-no-self-rule`, `r4-self-ignores-the-rest`, `r4-some-self`, `r4-self-always`, `r4-self-always-ui` |
| F-008 | `f008-warnings-dropped`, `f008-summary-on-failures-only`, `f008-second-clean-report`, `f008-warning-not-said` |
| R5 to R9 | `r5-partial-read-grouped`, `r6-withdraw-skipped`, `r7-clear-always`, `r8-break-on-unreadable`, `r9-no-discard` |

**2. Grant check.** `git diff --name-only 0324e94..HEAD` lists 75 files. Most come from `main` through the R1 merge. The files this round changed itself (from `git diff-tree --cc` on the merge plus the later commits) are:

| Files | Grant |
| --- | --- |
| `src/app/asset_group.cpp`, `asset_group_internal.hpp`, `copy_move_service.cpp`, `numbered_name.{cpp,hpp}` (new), `copy_safety.hpp` (two test fault points, `BeforeOpen` and `RemoveSource`) | Implementation under `src/app/` |
| `ui/TransferFlow.qml` | B1 component |
| `ui/DeleteFlow.qml`, `ui/RenameFlow.qml` | Merge resolution only: main's EN-07 handlers kept beside B1's changes |
| `ui/TransferHud.qml` | R1: main's cut, copy and paste handlers moved out to `TransferFlow`, with the properties only they used |
| `ui/Main.qml` | `modalOpen` and the `TransferFlow` instance, as before. **Outside that:** the `host`, `gridPane` and `treePane` lines were taken off the `TransferHud` instance, since R1 moved what used them, and the EN-07 comment names `TransferFlow` |
| `CMakeLists.txt` | R10, lead-granted: the `glancelot_platform` sources, its `glancelot_core` link and three QML files, each marked `# B1` |
| `cmake/AssetGroupTests.cmake` | Test targets only now |
| `tests/asset_group_tests.cpp`, `tests/asset_group_ui_tests.cpp`, `tests/command_handlers_ui_tests.cpp` | B1 tests; `command_handlers_ui` as R1 asks |
| `translations/glancelot_en_XA.ts` | Regenerated: 732 messages, 0 new on the last run |
| `docs/verification/B1/move-results-{partial,warning}-{560,1180}.png`, `fail-before-round2.txt`, this file | Evidence and handoff |

Nothing in `include/glancelot/`, `docs/WORK-QUEUE.yaml`, `.github/*`, `scripts/ci/*` or `scripts/lead-*` was changed by this round.

**3. Exact base.** Round 2 starts at `0324e94`, part 3's round-1 tip. `4fe8693` merges `origin/main` at `15a8fe8`. Since then `main` has gained `aba84eb` (PRs 29 and 30, docs and process only), which is not merged here.

**4. ctest.** Linux, GCC, Qt 6.8.3, offscreen and software Quick, in this cloud container.

Targeted, at `fcefd1d`: `ctest -R 'asset_group|copy_move|command_handlers_ui|command_routing|translation'`

```text
Test project /home/user/glancelot/build
    Start 36: copy_move
1/6 Test #36: copy_move ........................   Passed    0.78 sec
    Start 48: translation_coverage_ui
2/6 Test #48: translation_coverage_ui ..........   Passed   17.21 sec
    Start 50: command_routing
3/6 Test #50: command_routing ..................   Passed    4.25 sec
    Start 51: command_handlers_ui
4/6 Test #51: command_handlers_ui ..............   Passed   24.01 sec
    Start 53: asset_group
5/6 Test #53: asset_group ......................   Passed    4.77 sec
    Start 54: asset_group_ui
6/6 Test #54: asset_group_ui ...................   Passed   31.73 sec
100% tests passed, 0 tests failed out of 6
Label Time Summary:
clipboard    =  24.01 sec*proc (1 test)
fast         =   5.56 sec*proc (2 tests)
process      =  77.98 sec*proc (5 tests)
ui           =  77.20 sec*proc (4 tests)
Total Test time (real) =  82.76 sec
```

QTest totals: `asset_group` 96 passed, 0 skipped (`aMoveThatKeptItsSourceIsOneWarnedSuccess` ran, across `/dev/shm`); `asset_group_ui` 52 passed; `command_handlers_ui` 35 passed; `copy_move` 23 passed, 5 skipped. The 5 `copy_move` skips are existing Windows-only tests (the `ReplaceFileW` fallback and Windows case rules). No baseline failures.

Full offscreen suite, once, at `fcefd1d`: `ctest -j2 --timeout 900` with `QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software`:

```text
100% tests passed, 0 tests failed out of 56

Label Time Summary:
budget       = 327.86 sec*proc (7 tests)
clipboard    = 236.01 sec*proc (4 tests)
fast         = 100.09 sec*proc (31 tests)
native       = 269.68 sec*proc (10 tests)
process      = 678.05 sec*proc (34 tests)
ui           = 458.86 sec*proc (13 tests)

Total Test time (real) = 373.45 sec
```

Every budget-labelled test (`fs_watch_budget`, `fs_watch`, `folder_grid`, `cache`, `window_slots`, `recovery_controller`, `input_ui`) passed on the first run, so none was rerun. Running two at a time is harder on them than the gate, not easier.

**5. Round 2 decisions and open questions.** Decisions 23 to 33 and the open questions are below.

## What changed

- **Part 1, grouping.** `groupListing`, `expand` and `renameAsset` in `src/app/asset_group.cpp`, added to `glancelot_platform`. Nothing calls them yet. `src/app/asset_group_internal.hpp` is the private seam for the tests and shared name helpers.
- **Part 2, scoped plans.** `FileOperationService::planScoped`, `CopyMoveService::planTransfer`/`confirmTransfer` and `MutationService::planRename`/`confirmRename`, as the contract's three diffs. `plan()`, `enqueueTransfer` and `renamePath` behave as before.
- **Part 3, confirmations.** `ui/AssetCompanions.qml` is the one shared preview and choice, in `ui/DeleteFlow.qml`, `ui/RenameFlow.qml` and the new `ui/TransferFlow.qml`. `ui/UiRadioButton.qml` is a new primitive with full keyboard behaviour. Paste asks only when there is something to decide or show; plain files run straight through, as they do today. `translations/glancelot_en_XA.ts` is regenerated, and captures are in `docs/verification/B1/`.

## Lead grant, quoted

The brief said not to change `include/glancelot/*`, while the frozen contract says B1 applies three diffs there. I asked. The lead's answer, November 5, 2026:

> Lead: confirmed. My brief was too narrow, and the frozen contract wins. The grant covers exactly the three diffs in docs/contracts/ASSET-GROUP.md under "Applied by B1", to `file_operation_service.hpp`, `copy_move_service.hpp` and `mutation_service.hpp`, and nothing else in `include/glancelot/`. Quote this grant and the exact diff in the handoff. Same rule for any other "Applied by B1" item the contract lists. If you find one that goes beyond these, tell me.

The diff as applied (`git diff <part 1 tip> <part 2 tip> -- include/`). Beyond the contract's text it adds only the includes those signatures need (`<QVariantMap>`, `<QVariantList>`):

```diff
diff --git a/include/glancelot/copy_move_service.hpp b/include/glancelot/copy_move_service.hpp
--- a/include/glancelot/copy_move_service.hpp
+++ b/include/glancelot/copy_move_service.hpp
@@ -2,6 +2,7 @@
 #include <QObject>
 #include <QString>
 #include <QStringList>
+#include <QVariantMap>
 #include <memory>
 
 namespace glancelot {
@@ -65,6 +66,13 @@ public:
                                        glancelot::CopyMoveService::TransferMode mode,
                                        glancelot::CopyMoveService::CollisionPolicy collision = glancelot::CopyMoveService::CollisionPolicy::RenameBoth);
 
+    // scope: "file" | "asset". Summary as planScoped, plus collisions [{path, target, requestedBy}] and, from B2, replaceFate
+    // "trash" | "permanent" per the trash probe. confirmTransfer executes exactly the snapshotted list; one collision policy per plan.
+    Q_INVOKABLE quint64 planTransfer(const QStringList& sourcePaths, const QString& destinationDirectory,
+                                     glancelot::CopyMoveService::TransferMode mode, const QString& scope);
+    Q_INVOKABLE bool confirmTransfer(quint64 id, glancelot::CopyMoveService::CollisionPolicy collision,
+                                     bool permanentReplaceConsent = false);
+
     Q_INVOKABLE void pause();
     Q_INVOKABLE void resume();
     Q_INVOKABLE void cancel();
@@ -84,6 +92,7 @@ signals:
     void itemFinished(const QString& sourcePath, const QString& destPath, bool success, const QString& error);
     void batchFinished(quint64 batchId, int successfulCount, int failedCount);
     void pathsMutated(const QStringList& sourcePaths, const QStringList& destPaths, bool isMove);
+    void transferPlanReady(quint64 id, const QVariantMap& summary);
 
 private:
     struct Private;
diff --git a/include/glancelot/file_operation_service.hpp b/include/glancelot/file_operation_service.hpp
--- a/include/glancelot/file_operation_service.hpp
+++ b/include/glancelot/file_operation_service.hpp
@@ -29,7 +29,10 @@ public:
     ~FileOperationService() override;
     bool busy() const;
     // origin: "grid" | "tree" | "canvas" | "command" (diagnostics and wording only). Returns the plan id, 0 if busy.
-    Q_INVOKABLE quint64 plan(const QStringList& paths, const QString& origin);
+    Q_INVOKABLE quint64 plan(const QStringList& paths, const QString& origin);   // == scope "file"
+    // scope: "file" | "asset". The summary gains companions [{path, role, requestedBy, included,
+    // exclusion}] and scope; confirm() executes exactly the snapshotted included list.
+    Q_INVOKABLE quint64 planScoped(const QStringList& paths, const QString& origin, const QString& scope);
     Q_INVOKABLE bool confirm(quint64 id);   // false when id is stale, superseded, cancelled or empty
     Q_INVOKABLE void cancel(quint64 id);    // planning: discard; executing: stop before the next item
 signals:
diff --git a/include/glancelot/mutation_service.hpp b/include/glancelot/mutation_service.hpp
--- a/include/glancelot/mutation_service.hpp
+++ b/include/glancelot/mutation_service.hpp
@@ -1,6 +1,7 @@
 #pragma once
 #include <QObject>
 #include <QString>
+#include <QVariantList>
 #include <QVariantMap>
 #include <memory>
 
@@ -59,6 +60,10 @@ public:
     // Emits pathRenamed(oldPath, newPath) on success.
     Q_INVOKABLE QVariantMap renamePath(const QString& sourcePath, const QString& newName);
 
+    // scope: "file" | "asset". Summary: renames [{from, to}], collisions, excluded. Asset scope returns a refusal until B2 lands.
+    Q_INVOKABLE quint64 planRename(const QString& sourcePath, const QString& newName, const QString& scope);
+    Q_INVOKABLE bool confirmRename(quint64 id);
+
     // Creates a new folder named `folderName` inside `parentDirectory`.
     // Returns QVariantMap:
     //   "success": bool
@@ -70,6 +75,8 @@ public:
 signals:
     void pathRenamed(const QString& oldPath, const QString& newPath);
     void folderCreated(const QString& folderPath);
+    void renamePlanReady(quint64 id, const QVariantMap& summary);
+    void renameFinished(quint64 id, const QVariantList& results);
 
 private:
     struct Private;
```

The contract lists no other "Applied by B1" item.

## Pre-handoff checklist

### 1. Fail-before evidence

The test files are new, so against the base they only fail to compile. So each piece of evidence below is one mutation of the production code.

The full record, with each edit and each run's QTest totals, is [docs/verification/B1/fail-before.txt](../verification/B1/fail-before.txt): 115 mutations of the production code, each built and run alone with the targeted test. Every test function, leaving out the `_data` tables and the fixtures, failed under at least one. A selection:

| Mutation | Tests that caught it |
| --- | --- |
| `no-companions`: asset scope adds nothing | `assetAddsExactlyTheTablesMembers`, `requestedCompanionExpandsTheSameWay`, `withAHintOnlyItsMembersAreProbed` and others |
| `fileonly-takes-companions` | `fileOnlyReturnsExactlyTheRequest` (all 5 rows), `losslessIgnoresAsset` |
| `no-folding`: exact keys everywhere | `caseVariants`, `caseVariantsOnThisVolume`, `unicodeStemsMatchAfterCaseFolding` |
| `no-budget`, `no-cancel` | `aSlowVolumeEndsAtTheBudget`, `aReadThatEndsInTime`; `cancellationDuringLookupsLeavesNothing` |
| `hint-ignored`, `hint-trusted` | `withAHintOnlyItsMembersAreProbed`; `aStaleHintGivesMissingNotIncluded` |
| `overwrite-allowed`, `asset-rename-runs` | `overwriteIsRefusedUntilB2`; `planRenamePreviewsEveryMemberAndAssetIsRefused` |
| `no-revalidate`, `rename-no-revalidate` | `aReplacedCompanionIsReportedAndTheOthersProceed`; `aChangedSourceIsNotRenamed` |
| `rename-per-member`, `skip-member-only` | `keepBothKeepsAnAssetTogether`; `skipLeavesACollidingAssetWhole` |
| `ui-scope-remembered`, `ui-confirm-during-replan` | `choosingAssetTrashesWhatItShowsAndIsNotRemembered`; `confirmWaitsForTheNewPlan` |
| `ui-paste-runs-at-once`, `ui-rename-executes-asset` | `pasteAsksFirstAndRunsNothingUntilConfirmed`; `renameShowsWhatKeepsItsNameAndRefusesTheSetWithAReason` |
| `ui-paste-opens-at-once`, `ui-always-asks` | `aPlainPasteRunsWithNoDialog` (copy and move), `thePasteCommandRunsPlainFilesStraightThrough` |
| `ui-run-with-companions`, `-past-the-list`, `-with-collisions`, `-with-exclusions`, `-unchecked`, `-refused`, `-nothing` (one condition dropped from `nothingToDecide` each) | the matching row of `everythingToDecideIsSeen`, and of `aRealPlanWithSomethingToDecideShowsTheDialog` where a real plan can produce it |
| `ui-same-folder-asks`, `ui-partly-here-is-a-notice`, `ui-cancel-keeps-the-plan` | `movingWithinOneFolderIsANoticeNotADialog`; `aMoveWithOnlySomeItemsAlreadyHereStillAsks`; `aSlowPlanCanBeCancelled` |
| `ui-radio-no-arrows`, `-every-option-a-stop`, `-held-arrow-churns`, `-no-ring`, `-no-wrap`, `-group-order`, `-not-mirrored`, `-out-of-view`, `ui-list-not-a-stop` | `theKeyboardWalksTheChoices` (delete, copy, move, rename), `theKeyboardMakesTheCollisionChoice`, `leftAndRightFollowTheLayoutDirection`, `aFocusedChoiceStaysInViewInAShortWindow`, `arrowsScrollALongCompanionList` |

Five mutations changed no result, and the file says why for each: `plan-implicit-companions` and `video-alone-groups` are equivalent, `stale-transfer-plan` and `stale-rename-plan` are not observable alone (their paired `*-and-cancelled` mutations fail), and `ui-radio-binding-lost` is equivalent, which is why the radios now use plain bindings.

The first round's runs predate the two merges of `main`; the second round's (paste and keyboard) ran on `88b14dc`, and the last edits after them (plain radio bindings and the polish step before a test click) changed no assertion. One run, `ui-rename-scope-remembered`, also reported `pasteOfAWholeAsset`, which that mutation can't reach. The cause was probably a click on a control before a relayout, so `click` now forces the polish first. It has passed in every local run since, including one under the gate lock, but I never reproduced it, so treat it as watched rather than proven.

### 2. Grant check

Base to tip: `git diff --name-only 88b14dc..<part 3 tip>`. Every file the three parts change, against the brief and the lead's grant:

| Files | Grant |
| --- | --- |
| `src/app/asset_group.cpp`, `src/app/asset_group_internal.hpp`, `src/app/file_operation_service.cpp`, `src/app/copy_move_service.cpp`, `src/app/mutation_service.cpp` | Implementation under `src/app/` |
| `include/glancelot/file_operation_service.hpp`, `copy_move_service.hpp`, `mutation_service.hpp` | The lead's grant, quoted above. Nothing else in `include/glancelot/` |
| `ui/DeleteFlow.qml`, `ui/RenameFlow.qml`, `ui/TransferFlow.qml` (new), `ui/AssetCompanions.qml` (new), `ui/UiRadioButton.qml` (new) | Confirmation UI in its existing component files or new components |
| `ui/Main.qml` | Thin call sites: the `modalOpen` line, the cut, copy and paste commands, and one `TransferFlow` instance. None is in a slideshow or tab region |
| `tests/asset_group_tests.cpp`, `tests/asset_group_ui_tests.cpp` | New tests |
| `cmake/AssetGroupTests.cmake`, one include line in `CMakeLists.txt` | New cmake file plus one include line. **Worth a look:** that file also adds production items, so that the include stays one line: `asset_group.cpp` to `glancelot_platform`, `glancelot_platform` linking `glancelot_core`, the three QML files to the module, and `glancelot_platform` to `file_operation_service_tests` |
| `translations/glancelot_en_XA.ts` | Regenerated per translations/README.md. After the merges, lupdate reports 715 messages, 0 new, and no diff |
| `docs/handoff/B1-HANDOFF.md`, `docs/verification/B1/*` | Handoff and captures |

Nothing is outside the grants.

### 3. Exact base

`origin/main` at `88b14dc` (Merge pull request #9), merged into part 1 as `e0e76ca`, as the lead asked after PR 3 and again after PR 9. The earlier merge is `3e903af`. Part 2 sits on part 1's exact tip through `8650d78`, and part 3 on part 2's exact tip.

Merge conflicts, all resolved as the lead directed or by keeping both sides:
- `CMakeLists.txt`: every include line kept (`AssetGroupTests`, `ExportUiTests`, `StackConfirmTests`).
- `ui/Main.qml` in part 3: the `modalOpen` line keeps B3's `exportFlow` clause and adds `transferFlow.modal`.

`main` has since gained `20f1210` (#17), which is docs and evidence only, so it is not merged here.

The hosted `viewer` job now retries once and treats budget tests as advisory (`docs/decisions/2026-11-05-hosted-ci-retries.md`), so a green `viewer` is weaker evidence on those tests than it was. The gate still decides.

### 4. Targeted ctest

Windows, MSVC, Qt 6.8.3, part 3's code on `88b14dc` (before the commit that outlines the focused option), all under the gate lock so the budget-labelled `folder_grid` and `input_ui` count: `ctest --test-dir build-claude-b1 -R "^(asset_group|asset_group_ui|file_operation_service|copy_move|mutation|command_routing|translation_coverage_ui|contract_headers|input_ui|folder_grid)$"`:

```text
Test project C:/src/Github/Glancelot/.worktrees/claude-b1-asset-group/build-claude-b1
      Start 12: folder_grid
 1/10 Test #12: folder_grid ......................   Passed  260.19 sec
      Start 13: input_ui
 2/10 Test #13: input_ui .........................   Passed   87.98 sec
      Start 15: file_operation_service
 3/10 Test #15: file_operation_service ...........   Passed    1.35 sec
      Start 35: mutation
 4/10 Test #35: mutation .........................   Passed    0.24 sec
      Start 36: copy_move
 5/10 Test #36: copy_move ........................   Passed    1.66 sec
      Start 45: contract_headers
 6/10 Test #45: contract_headers .................   Passed    0.08 sec
      Start 48: translation_coverage_ui
 7/10 Test #48: translation_coverage_ui ..........   Passed   25.95 sec
      Start 50: command_routing
 8/10 Test #50: command_routing ..................   Passed   10.46 sec
      Start 53: asset_group
 9/10 Test #53: asset_group ......................   Passed    5.28 sec
      Start 54: asset_group_ui
10/10 Test #54: asset_group_ui ...................   Passed   73.94 sec
100% tests passed out of 10
budget       = 348.17 sec*proc (2 tests)
clipboard    = 348.17 sec*proc (2 tests)
fast         =   7.25 sec*proc (4 tests)
native       = 261.53 sec*proc (2 tests)
process      = 461.53 sec*proc (7 tests)
ui           = 458.52 sec*proc (5 tests)
Total Test time (real) = 467.52 sec
```

QTest totals: `asset_group_ui` 44 passed; `folder_grid` 74 passed, 4 skipped; `input_ui` 33 passed, 1 skipped. No baseline failures. The final commit only changes `UiRadioButton`'s focus outline and padding; `asset_group_ui` and `translation_coverage_ui` were run again on it and pass (44 passed).

No existing test file changed, so the `file_operation_service`, `copy_move` and `mutation` results are unchanged assertions on the new code.

Hosted `viewer`, full suite: green on all three PRs at the first-round tips (`e0e76ca`, `8650d78`, `f838a6d`). Results for the final tips are on the PRs.

### 5. Decisions taken and open questions

See below.

## Failure and cancellation cases covered

| Case | Test |
| --- | --- |
| Cancel during lookups: nothing confirmable | `cancellationDuringLookupsLeavesNothing`, `cancelDuringLookupsLeavesNoConfirmablePlan` |
| A newer plan supersedes an older one | `aScopeSwitchSupersedesThePlanBeingBuilt`, `aSupersededTransferPlanCannotBeConfirmed`, `anOlderRenamePreviewCannotReplaceANewerOne`, `confirmWaitsForTheNewPlan` |
| Companion deleted after grouping (stale hint): `Missing`, not included | `aStaleHintGivesMissingNotIncluded` |
| Budget exhausted: `companionsIncomplete`, unchecked companions stay out, the confirmation says so | `aSlowVolumeEndsAtTheBudget`, `aReadThatEndsInTime`, `theBudgetReachesTheSummary`, `companionsThatCouldNotBeCheckedAreSaid` |
| Unreadable parent, truncated listing | `anUnreadableParentIsReportedNotGuessed`, `aTruncatedHintStillFindsCompanionsInTheParent` |
| `kMaxExpandedItems`, `kMaxMembers`, `kMaxExcludedListed` | `requestsStopAtTheCapWithTheRestLimitReached`, `companionsStopAtTheCapAndExcludedAreCounted`, `seventeenthIsLimitReachedNeverDropped`, `fileOnlyCompanionsAreCountedPastTheListedLimit`, `companionSummaryIsBounded` |
| Replaced or vanished between confirmation and execution | `aCompanionReplacedBeforeConfirmIsChangedAtExecution`, `aReplacedCompanionIsReportedAndTheOthersProceed`, `aChangedSourceIsNotRenamed`, `aMemberChangedAfterConfirmationIsReported` |
| Partial failure per member | `partialFailureIsReportedPerMember`, `aReplacedCompanionIsReportedAndTheOthersProceed` |
| Overwrite and asset rename refused | `overwriteIsRefusedUntilB2`, `planRenamePreviewsEveryMemberAndAssetIsRefused`, `renameShowsWhatKeepsItsNameAndRefusesTheSetWithAReason` |
| Invalid stem, target collision | `renameAssetRefusesAnInvalidStem`, `planRenameFindsTargetCollisionsInAssetScope` |
| Missing destination, moving into the same folder | `transferToAMissingDestinationCannotRun`, `movingIntoTheSameFolderIsRejected`, `movingWithinOneFolderIsANoticeNotADialog`, `aMoveWithOnlySomeItemsAlreadyHereStillAsks` |
| A slow plan: progress after a delay, then run, or Cancel | `aSlowPlanShowsProgressThenRunsIfThereIsNothingToAsk`, `aSlowPlanCanBeCancelled` |
| Paste with something to decide never runs unasked | `everythingToDecideIsSeen`, `aRealPlanWithSomethingToDecideShowsTheDialog` |

## Decisions taken

| # | Decision | Alternatives rejected | Visible |
| --- | --- | --- | --- |
| 1 | Three stacked PRs: grouping, scoped plans, confirmations | Two, as the brief suggested: part 1 would have been about 2,200 lines | No |
| 2 | **Confirmed by the lead, November 5.** **Under asset scope, a member's collision moves its whole asset.** Keep both gives every member the same `stem (n)`, including `stem (n).CR2.xmp`. Skip leaves the whole asset behind. Otherwise a sidecar lands beside a different photo of the same name and describes the wrong picture, and `IMG.CR2.xmp` would become `IMG.CR2 (2).xmp`, which no tool reads | Per-member naming, which is what `resolveCollision` does. It stays for file scope, as today | Yes |
| 3 | The plan shows the name each item would take under keep both. A target that appears after the plan still can't be overwritten: the worker resolves the collision again | Name only at execution: the confirmation couldn't show it | Yes |
| 4 | The services pass no hint in B1. One directory read per parent costs less than stats on a share and finds mixed case, and the contract defers the listing's grouping proxy to "later through the lead". `hintIfCurrent` holds the fencing rule for that proxy, and `expand` honours a hint today (tested) | Wire the listing now: PR 7 and PR 12 are editing it, and nothing shows a badge yet | No |
| 5 | A partial directory read is thrown away (`companionsIncomplete`): an unseen same-stem file would hide a `Collision` | Group what was read: could add a wrong companion | Only on a slow share |
| 6 | A hint with no groups, a hint with any `Incomplete` group, and a hint with any group at `kMaxMembers` all read the directory. `GroupingSnapshot` has no truncated field, and a truncated listing with no groups looks like an empty one. Cost: one read, only for a folder with no groups at all | A marker group: breaks "only groups with >= 2 members" | No |
| 7 | Case sensitivity is a stat of the same name with one ASCII letter flipped, compared by identity. No letter, or a missing sample, falls back to the platform's usual answer | Volume flags: NTFS reports case-sensitive search and still matches insensitively | No |
| 8 | `EmbeddedMotion` is set from the name (`*.MP.jpg`, `MVIMG_*`), because `groupListing` does no I/O. It is only a flag and changes no behaviour. ADV-09 replaces it | Read the payload: forbidden here by the contract | No |
| 9 | A Derived file left out beside a RAW keeps its own FullName sidecar as a separate two-member asset. The RAW's asset lists both as `NotApplicable` | Treat the sidecar as a companion of the RAW: it describes the export | Yes |
| 10 | In a Collision group under Trash, Copy or Move, a FullName sidecar stays with its exact file, in both directions. Under Rename, it doesn't, since that scope falls back to file-only | Exclude it as well: separates a sidecar from the only file it can belong to | Yes |
| 11 | Beyond `companions` and `scope`, summaries gain `companionsNotListed` and `companionsIncomplete`, which the contract's own count and notice need, and a `name` on each companion. Included companions are listed first within the 256 | Bury them in the list | No |
| 12 | The contract has no cancel for transfer or rename plans, and `CopyMoveService::cancel` would stop a running batch. An empty request withdraws the plan and stops its lookups (`planTransfer({}, ...)`, `planRename("", ...)`) | Add a method: outside the frozen diff | No |
| 13 | `confirmRename` runs on a worker, revalidates the source and reports through `renameFinished`. `RenameFlow` still executes a file-only rename with `renamePath` and uses the plan for its preview, so typing and Enter stay as they were and a rename never waits for a preview | Move the flow to `confirmRename` now: Enter would have to wait for the worker, for no safety gain, since file-only touches one file. B4 and B2 use the pair | No |
| 14 | `TransferFlow` keeps its own copy of what was cut or copied: `clipboardTargets()` isn't invokable and isn't in the diff. Since round 2 (R1), cut, copy and paste are handled in `TransferFlow`'s own `Connections` (EN-07). `pasteTo` stays for its tests | Ask for a grant: unnecessary | No |
| 15 | A Move into the source's own folder is rejected in the plan, because nothing would change. When that is the whole paste, it is a non-modal notice ("It's already in this folder.") through the existing `deleteFlow.showNotice`, and what was cut stays cut. Mixed with other items, it is listed as an exclusion in the confirmation. A Copy there still makes a keep-both copy. **Lead's answer, November 5** | Today's behaviour, which renames the file to `name (2)`. A blocking dialog for something that changes nothing | Yes |
| 16 | The plan's asset choice uses one shared component. `UiRadioButton` is a new canonical primitive, because a dialog with two mutually exclusive choices had none | A switch: the choice isn't on/off. Buttons: no state shape | Yes |
| 17 | Copy and Move focus the action once the plan is ready, because they aren't destructive; the action ignores auto-repeat. Delete keeps Cancel focused | | Yes |
| 18 | The rename preview is debounced 150 ms | One directory read per key press | No |
| 19 | *Superseded in round 2 by R10:* the production sources, the `glancelot_core` link and the QML files are now in root `CMakeLists.txt`, marked `# B1`. `cmake/AssetGroupTests.cmake` keeps only test targets | A second root edit, outside the grant | No |
| 20 | **Paste asks only when there is something to decide or show. Lead's answer, November 5:** it runs straight through when the plan has no companions (listed or `companionsNotListed`), no collisions, no exclusions, `companionsIncomplete` false, nothing refused and something to run. File-only stays the default, so nothing is included silently. This reads the contract's "copy and move get a confirmation" as applying when there is something to decide; the lead adds that line to the contract in bookkeeping | A confirmation on every paste (my first build): Ctrl+V on plain files would have changed | Yes |
| 21 | Nothing appears for the first 400 ms of a plan, so a plain paste has no flash. A slower plan opens the dialog with "Checking the selected items…" and Cancel, and closes it and runs if there is then nothing to ask. The planning state isn't modal until then, so a plan that needs a decision opens the dialog over whatever is on screen | Open at once: a flash on every paste. A non-modal progress line: no Cancel | Yes, on a slow share |
| 22 | `UiRadioButton` is one Tab stop per group, on the checked option, and the arrows move and select with wrap-around, in screen order (Left and Right follow layout direction). Keyboard focus outlines the whole option, and the options are inset to line up with the list text beside them. A held arrow moves once, so it can't churn through plans. A focused choice scrolls into view in a short window. Qt's `RadioButton` has no arrow handling, so this is in the primitive | Every option a Tab stop: more stops in a dialog with two groups, and against the platform convention | Yes |

| 23 | **Round 2.** Assets in a plan are keyed by the expansion's group (`expandWithAssetKeys`, in the internal header only), so two files that share a stem but aren't one asset are numbered separately, and a Collision group keeps each file with its own sidecar | Key by stem: the bug R3 found | Yes |
| 24 | The destination is read once per plan, every entry. The case rule comes from that folder, and an empty folder falls back to the platform's rule through the same probe. If the read fails, each name is checked on disk instead | A stat per candidate name: R2's cost on a share | No |
| 25 | A folder is numbered whole (`Photos (2)`); a single file through `splitAssetName`, so `IMG.CR2.xmp` stays readable; a multi-member asset shares one number across every member. The search stops at 10,000 or on cancel, and an exhausted asset is rejected in the plan as `noFreeName` ("No numbered name is free for it here.") | Unbounded search; a timestamp suffix | Yes, rarely |
| 26 | At execution, a planned name that has been taken since is reported as "Skipped because the destination changed after you confirmed", never renamed again: the user confirmed those names. An unplanned item (the old `enqueueTransfer` path) is still resolved again, as before | Re-resolve planned names silently: the result would differ from what was shown | Yes |
| 27 | The asset check before the first member reports and skips every member, so an asset is never split. A target taken between that check and an individual open is still never overwritten (`NewOnly`), but is reported for that member only | A lock on the folder: not portable | Rarely |
| 28 | A copy into its own folder with nothing but self-collisions runs straight through as keep-both. Any other collision, a companion, an exclusion or an incomplete check still asks | Ask every time: Ctrl+C, Ctrl+V to duplicate would need a dialog | Yes |
| 29 | Copy and move outcomes: a summary only when something failed or needs a look. Title says how many weren't moved or copied, or "Moved, with N things to check" when only warnings; one line per item, icon plus text so state isn't colour alone; it stays until closed. A clean batch says nothing new, as before | A toast: gone before a long list can be read. A summary on every batch: noise | Yes |
| 30 | A move that copied but kept the source is one success with a warning. The message says it is now in both folders | A failure plus a success for the same item (round 1) | Yes |
| 31 | Service messages are mapped to short sentences in QML (`failureText`), so the catalog carries them; an unknown message is shown as it comes | Translate in C++: the service has no translation context today | Yes |
| 32 | After Cancel, items that never started aren't listed: the user stopped them. Failures and warnings from items that did run still open the summary | List every item not started | Yes |
| 33 | R6 waits for the plan's `QFutureWatcher` to be gone rather than on a sentinel plan, because a new plan supersedes the old one and would hide the bug | Sentinel plan (tried, and shown not to fail) | No |
| 34 | **Round 3.** Where the filesystem has no no-replace rename (`renameat2` returns an error, or the system is neither Windows nor Linux), a move copies and then deletes | `link` plus `unlink` for files: keeps the rename's speed on some network filesystems, but adds a second mechanism to get right | Slower moves there |
| 35 | An incomplete folder is a failure, not a warning. The title then says "wasn't fully copied" or "wasn't fully moved" | A warning: the title would read as a success | Yes |
| 36 | In the summary, folders inside a pasted folder aren't repeated as incomplete or left behind. The failed file and the pasted folder are listed. The service still reports each one | List every level | Yes |
| 37 | A folder is refused for being pasted into itself in the confirmation dialog, which says "Nothing can be copied" and why | A notice: the reason would disappear | Yes |
| 38 | 100 folders deep at most, only when files are copied one by one. A rename moves any depth | An explicit work list instead of recursion: a larger rewrite of this function | Practically never |
| 39 | A move that copies syncs every file before deleting its source. A plain copy doesn't sync | One sync per batch, then the deletes: faster, but it changes when sources disappear and what Cancel leaves | Slower moves across volumes |
| 40 | A failed folder sync on Linux doesn't stop the move, as in `replaceFileAtomically`, because some filesystems refuse it | Keep the source: moves to those filesystems would never finish | No |
| 41 | *(Replaced by 45.)* **Round 4.** An edited source is compared by identity, size and modified time, not by change time as well | Change time catches an edit that puts the modified time back, but indexers and backup tools change it too, so moves would fail for no reason the user can see | Yes |
| 42 | A folder that can't be fully listed isn't transferred at all | Transfer what was listed and call it incomplete: more arrives, but nobody can say what is missing | Yes |
| 43 | A link left behind is listed as "Not moved", and its folder as "Done, check it". The title counts both | Call the folder incomplete: the lead asked for a warning | Yes |
| 44 | A dangling junction inside a moved folder gets the linked-folder message, not the broken-link one | Test the target first: one more read for a message that changes nothing | Yes |
| 45 | **Round 5.** The change time is compared as well, as the lead asked | Size and modified time only: an edit that puts the time back was lost. The cost: if another program changes the file's attributes during its own copy, that move is refused and the original stays | Rarely |
| 46 | A move whose original can't be checked counts as moved, with a warning | A failure: "Not moved" would be untrue, since the copy is there | Yes |
| 47 | A complete copy stays if its original can't be found, even when the copy couldn't be synced. A partial one is removed, and the report says that the original couldn't be checked | Keep partial copies too: a pulled card would leave cut-off photos under their real names | Yes |
| 48 | Right before the original is deleted, our copy is read again. If it is gone, edited or unreadable, the original stays | Trust the earlier verification: another program could take the copy in between | Practically never |
| 49 | A confirmed destination folder that has gone isn't made again | Make it, as before: with the drive gone, that can write to the wrong disk | Yes |

## Open questions for the lead

1. *(Closed in round 4: PR 16 now targets `main` with a `Large PR:` line, and `guard` passes.)* **PR 16's `guard` fails on its stacked base, not on B1.** PR 16's base, `claude/b1-asset-services` (PR 14, another session's branch), predates `main`. R1 merged `main` into part 3, so against that base the PR shows `main`'s `scripts/ci/commit_lint.py`, `pr_guard.py` and `test_pr_guard.py` as changed (lead-owned), and its size is over 3,000 lines. Run locally against a local merge of PR 14's branch with `main`, the guard passes but for size (4,784 lines for the whole stack). I didn't push to PR 13 or 14, or retarget PR 16. Options: merge `main` into parts 1 and 2 (landing lane), or land them first and retarget PR 16 to `main`, plus a `Large PR:` line if needed. `ci-ok` stays red until then.
2. A move whose source was kept is still listed in `pathsMutated` as moved, as before B1. The grid refreshes both folders anyway. Fix in B2 with the journal?
3. **Moves within some network shares on Linux now copy and delete** (decision 34). Safe, but slower. Is a `link` plus `unlink` path worth a follow-up?
4. **Folders don't keep their modified time** when copied file by file; only files do. Follow-up?
5. **A source folder that can't be listed copies as an empty folder and counts as a success.** From reading, and it predates B1. A move keeps such a folder and now warns, but a copy says nothing. I left it out to keep the diff to the findings; I suggest B2.
6. **A link inside a moved folder that points outside it is followed when files are moved one by one.** The files are then taken out of that outside folder. They arrive in the destination, so none is lost, but the user didn't choose that folder. A move by rename keeps the link as it is. From reading, and it predates this round. I suggest B2 decides whether links are recreated, copied through or refused.
7. **A read-only source moved to another drive ends up in both places** (B1-REVIEW-R3, N-4). The copy loses the read-only attribute, and the original can't be deleted, so the user gets the "now in both folders" warning. Goes to B2-SLIM-B.

## Unverified

- **Round 5:** the full suite, `docker build` and the UI tests on Linux were not run locally; hosted CI covers them.
- **Round 5:** no real memory card, network share, FAT or exFAT volume. A removed `subst` drive, a renamed folder and a fault point stood in for them. On a share or volume that reports changing file numbers or times, a move would keep its original with a warning or a refusal, never lose it. How often that happens isn't known.
- **Round 5:** two unknown states have no test of their own: numbered names in a folder that can't be read (the table says "from reading"), and the rename's new sentence in `mutation_service.cpp`.
- **Round 5:** on Linux, the gap between the last check and the `unlink` remains, as in round 4.
- **Round 5:** the texts were checked by eye at 560 px (`move-results-unchecked`). The capture isn't committed, because it shows a local user path. `application-interface-design` was read first.

- **Round 4:** the full suite, `docker build` and the UI tests on Linux were not run locally. The hosted `viewer` and `linux-viewer` jobs run the suite on both systems.
- **Round 4:** a folder refused by permissions, and a share that drops partway through a listing, were simulated with a fault point. The dangling junction is a real listing error.
- **Round 4:** no move between two real Windows volumes or on a network share. The delete through a handle was run on local NTFS only.
- **Round 4:** `application-interface-design` was read. `move-results-link` was checked by eye at 560 px.

- **Round 3:** the full suite, `docker build`, and the UI tests on Linux were not run. The hosted Ubuntu job builds no viewer targets, so the gate's `docker build` is the next Linux compile of this code.
- **Round 3:** no test cuts the power. The tests prove the order (sync, then delete) and that a failed sync keeps the source.
- **Round 3:** no move was run between two real Windows volumes, on a network share, or on a filesystem without `RENAME_NOREPLACE`. The tests force the rename to fail instead. A bind mount and a volume with no file IDs were not tested for N-2.
- **Round 3:** a dangling junction inside a copied folder may arrive on Windows as an empty folder with no report. From reading, not tested.
- **Round 3:** `application-interface-design` was read before the QML changes. The new captures were checked by eye at 560 px: `copy-results-cancelled`, `copy-into-itself` and `move-results-partial`. No screen reader or physical display.
- The two "Round 2" entries below about skipped Windows tests and Qt's rename are superseded by this round.

- **Round 2 ran on Linux only** (cloud container, GCC, offscreen). Windows and `docker build` were not run for round 2; the hosted `viewer` job and the gate cover them. `aDanglingLinkAtTheTargetIsNeverWrittenThrough` skips on Windows. `aMoveThatKeptItsSourceIsOneWarnedSuccess` needs a second device (here `/dev/shm`) and skips without one. Round 1's note on Docker stands: the GNU ld link order is now exercised here, but `docker build` itself was not run.
- **Round 2 races.** Between the asset check and one member's open, a newly taken name is reported for that member only (decision 27). The move's rename relies on Qt's rename, which doesn't replace on Linux; on Windows it is the gate's to confirm.
- **The real Recycle Bin with an asset.** The trash is a fake in every asset test. `ShellTrash` is unchanged and sees one target at a time.
- **Keyboard:** Tab, Shift+Tab and the arrow keys through the choices in Delete, Copy, Move and Rename are now tested (`theKeyboardWalksTheChoices` and the four tests after it), with the focus outline in the `*-keyboard-*.png` captures. Closed.
- **A real slow share.** The budget runs on a virtual clock, and the 400 ms progress path on a gated lookup. A read that hangs inside the OS call isn't interrupted, because the budget is checked between entries. The dialog then stays on "Checking…" with Cancel available. `planDeletion` has the same limit today.
- **Offscreen software rendering only**: the captures prove layout, not a physical display.
- **Widths.** Captured at 560 and 1180 px as the brief asks. Dialogs narrow with the window, and names elide, but 320 px wasn't captured.
- Round 2: application-interface-design was read before the results summary (F-008) was designed, and the new captures `move-results-*` were reviewed by eye at both widths. No separate design-review session.
- ui-design skills were read before the QML was written (application-interface-design, layout-spacing, responsive-layout, typography-ui, component-geometry, iconography-ui, motion-ui, design-review). Self-review of the captures found nothing blocking. The dialogs add no motion. No separate design-review session was run.
