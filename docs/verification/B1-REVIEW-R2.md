# B1-REVIEW-R2: the round-2 redo (PR 16)

**Verdict: CHANGES REQUIRED.** Two blocking findings:
- **N-1:** a move within one volume can overwrite a file that appears at the target name, and reports it as a clean move.
- **N-7:** a moved folder whose source is left behind is reported as a clean success.

The rest of the redo is done.

- **Reviewer:** a fresh-context local Opus subagent on the lead's Windows PC. I implemented none of B1.
- **Reviewed:** `git diff 0324e943ba37cca642ea4ac902d55af3914b0c6a b316ced0e4fcb66bb7b124c20b012cdb40f28c4e` on `claude/b1-asset-ui`, including the merge of `main` (`15a8fe8`) in `4fe8693`.
- **Read:** AGENTS.md, ASSET-GROUP, `2026-11-12-copy-into-own-folder.md`, B1-REVIEW, B1-HANDOFF, and the redo table R1-R11 in `docs/audit/2026-12-17/specialists/B-architecture-data.md`.
- **Environment:** detached worktree at the head, Windows 11, MSVC 2022, Qt 6.8.3, offscreen.
- **Round 1's verdict:** B1-REVIEW approved all three PRs with follow-ups. The lead then asked for this round, and audit F-006 to F-008 widened it.

## Status of each item

| Item | Round 1 | Status | Evidence |
| --- | --- | --- | --- |
| R1, merge `main`, clipboard commands in `TransferFlow` | L-1 | Done | `TransferHud` has no handler left. No QML calls `pasteTo`. Against `main`, `ui/Main.qml` differs only in `modalOpen`, one comment, the `TransferFlow` instance and three properties taken off `TransferHud`. The EN-07 handlers in `DeleteFlow` and `RenameFlow` are intact |
| R2, one destination read, cancel, volume case rule | I-2 | Done | `NameSet::read` lists every entry. Cancel is checked in the source loop, the read, the asset loop and the number search. The case rule is probed in the destination folder |
| R3, assets by group membership; late target | I-3 | Done | `expandWithAssetKeys`. A late target skips the whole asset, checked before its first member |
| F-007, `NewOnly`, empty on exhaustion, links occupied | audit | **Partly done** | Done for the copy path. The move path still overwrites: N-1 |
| R4, copy into the source's own folder | L-3 | Done | First plan only, copy only, every collision `self`, nothing else to decide |
| F-008, failures and kept sources visible | audit | **Partly done** | Done for files: a summary that stays until closed, and a kept source is one success with a warning. Not for folders: N-7. Wording and count: N-3, N-4 |
| R5, partial-read test | I-1 | Done | `aReadStoppedPartwayIsNotGrouped`; the round-1 mutation now fails it |
| R6, no fixed sleep | I-4 | Done | Waits for the plan's watcher to go. This is better than the sentinel that round 1 suggested, which could hide the bug |
| R7, a newer cut survives | P-1 | Done | `sameList(clipboardPaths, pasted)` |
| R8, unreadable folder doesn't stop the rest | P-3 | Done | Only the budget breaks the loop |
| R9, a refused paste-through lets its plan go | P-5 | Done | `discardPlan()` |
| R10, production build lines in root CMake | P-10 | Done | Marked `# B1`; the handoff records the lead's grant |
| R11, optional polish | P-2, P-4, P-6, P-7 | Not done | The redo table allows deferring these to B2 |
| P-8, P-9 | notes | Unchanged | Notes for later packets |

**Other checks**
- **Frozen headers:** `git diff 0324e94 b316ced -- include/` is empty, and so is the diff from part 2's tip. Group keys are exposed only in `src/app/asset_group_internal.hpp`.
- **Numbered-name helper:** the search is bounded and cancellable, and 0 always means "no name". `occupiedOnDisk` doesn't follow links and treats a failed stat as occupied.
- **Cancel:** a cancelled plan is emptied and never becomes confirmable.
- **Fail-before record:** I read all of it. The edits match the code and the recorded failures are plausible. I did not re-run those mutations.

## Findings

### Blocking

**N-1. A move within one volume overwrites a file that appears at the target name.**
- *Where:* `src/app/copy_move_service.cpp:1107`, `QFile::rename(src, destPath)`.
- *What:* `QFile::rename` checks for the target once, at the start. If the operating system's rename then fails because the name was taken, the observed result is the source's content in the other program's file, and the source removed. That fits Qt's documented fallback to a block copy; I did not step through Qt's source.
- *Result:* the other file's content is lost, the item is reported as a clean success, and there is no warning.
- *Why it blocks:* it breaks the rule that no path may overwrite an existing file, and it is the F-007 defect on the other branch of the same function. The commit subject says "never truncate or write through a taken target name", and the handoff left this case for Windows to confirm. The line predates B1, but closing F-007 depends on it.
- *Evidence:* a scratch probe on this PC. Another thread creates the target with exclusive-create and writes `theirs` while the move runs. The timing is deliberately hostile, so the rates show that the hole is real, not how often users would hit it.

| Move used | Other program created the target | Its file was overwritten | Reported as moved | Source gone |
| --- | --- | --- | --- | --- |
| Planned move through `CopyMoveService` | 341 | **153** | 153 | 153 |
| `QFile::rename` alone | 2,777 | **2,770** | 2,770 | 2,770 |
| Control: `MoveFileExW` with no flags | 4,714 | 0 | 0 | 0 |

- *Fix:* add one internal no-replace rename and use it when `replaceTarget` is false.
  - Windows: `MoveFileExW(from, to, 0)`, with no replace flag and no copy flag.
  - Linux: `renameat2(..., RENAME_NOREPLACE)`. Where the filesystem doesn't support it, treat it as failed.
  - On failure, fall through to the existing `NewOnly` copy, which already handles a taken name for planned and unplanned items.
- *Test:* add a fault point just before the rename, take the name there, and expect the other file untouched, the source kept and `DestinationChanged` reported. It must fail with `QFile::rename` put back, so the name has to be taken after Qt's own check: put the hook inside the helper.
- *Same round:* `QDir().rename` and `mkpath` for folders (`:1040`, `:1053`) also check first and act second. Children can't overwrite anything, because they are created with `NewOnly`, but a planned folder can merge into one that just appeared. Use the same helper, and a single `mkdir` that fails if the folder exists.

**N-7. A moved folder whose source stays behind is reported as a clean success.**
- *Where:* `copy_move_service.cpp:1070-1082`.
- *What:* when a folder is moved file by file (another volume, or a failed rename), the result of `srcDir.rmdir(src)` is ignored, and the call is skipped when a child failed. Either way the folder is reported as a success with no warning.
- *Why it blocks:* a move that keeps its source must be a warning, and F-008 asked for exactly that.
- *Evidence:* my probe moved `Album` with one file held open. `Album` came back as a success with no message, while `Album/desktop.ini` was still in the source. The child's own warning would open the summary in that run. From reading, nothing at all is shown when the leftover is something the listing omitted (N-5) or a file added during the move.
- *Fix:* when the source folder still exists after a move, report it with a `SourceKept` warning. When a child failed or the batch was cancelled, report the folder as incomplete, for copies too.
- *Test:* a folder move that leaves something behind expects one warning naming the folder.

### Non-blocking

**N-2 (important, predates B1). Pasting a folder into itself crashes the app.**
- *Where:* `buildTransferPlan` (`copy_move_service.cpp:613-628`) and the folder branch of `processItem` (`:1053-1068`).
- *What:* the plan finds nothing to decide, so the paste runs with no dialog. The worker creates `A/A`, then lists `A`, finds the new folder and recurses until the stack overflows.
- *Evidence:* my probe, both copy and move: exit `0xC00000FD`, 15 nested `A` folders left behind. In this probe both files stayed where they were, but they sort after `A`, so the recursion never reached them. From reading, a move would carry files that sort before the folder's name down a level each time, before the crash. I didn't test that. From reading, `main` has the same code, so this isn't a regression.
- *How a user gets there:* copy a folder, open it, paste.
- *Fix:* reject a folder whose destination is itself or inside it, with a reason such as `insideItself` ("A folder can't be copied or moved into itself."). Compare resolved paths, so a junction or link doesn't get past it. Guard the worker too, for `enqueueTransfer`. Include a file that sorts before the folder's name in the test. I recommend doing it in this round.

**N-3. Two lines in the summary can be untrue.**
- *Where:* `ui/TransferFlow.qml`, `failureText` and the footer.
- *After Cancel:* the service uses one message, "Copy verification failed or cancelled", for both cases. The UI turns it into "The copy didn't match the original, so it was removed." That's untrue after a cancel, and alarming.
- *Missing items:* the footer says "Files that weren't transferred are still where they were." The 560 px capture shows it under "gone.jpg: It no longer exists."
- *Fix:* show the footer only when no failure is `Missing`. Give cancel its own prefix in the service, and say "Stopped before it finished. The original is unchanged."

**N-4. The outcome count isn't the number of items pasted.**
- *Where:* `TransferFlow.qml` (`transferOutcome`) and `copy_move_service.cpp:1075-1082`.
- *What:* the count includes every file inside a folder, plus the folder. My cancel probe pasted one folder of five files. The service reported three successes, one of them the folder itself, and one failure. The summary would therefore read "3 of 4 items were copied", with nothing about the two files that never started.
- *Fix:* count top-level items, or say "files". The folder's own state is N-7.

**N-5 (from reading, Linux). A dangling link is skipped without a word.**
- *Where:* `copy_move_service.cpp:980-983` and `:1062`.
- *What:* at the top level it raises the failed count with no `itemFinished`, so the summary never opens. Inside a folder, the listing leaves it out entirely.
- *Fix:* emit a failure in the `!srcInfo.exists()` branch, and add `QDir::System` to the listing.

**N-6. Two safety tests don't run on Windows.**
- *Where:* `tests/asset_group_tests.cpp`, `aDanglingLinkAtTheTargetIsNeverWrittenThrough` and `aMoveThatKeptItsSourceIsOneWarnedSuccess`. Both skipped here.
- *What:* the skip text points to a hosted Linux run, but the hosted Ubuntu job builds no viewer targets (B1-REVIEW, "Unverified"). Only the implementer's cloud run has covered them.
- *Fix:* honour `GLANCELOT_CROSS_VOLUME_DIR`, as `copy_move` does, and correct the skip text. A directory junction needs no privilege on Windows (my probe made one), so it can cover part of the link case.

## UI review

I applied application-interface-design and design-review to the results summary, and opened two of its four captures (partial at 560 px, warning at 1180 px).
- **Holds up:** the outcome comes first; each state has an icon and a word; the list scrolls inside the dialog; there is one primary action, and it takes focus; values are theme tokens. It stays until closed, which suits something the user may need to act on.
- **To fix:** N-3 and N-4, because the copy must be true.
- **Not checked:** 320 px, a physical display, and a screen reader.

## `guard` on PR 16

The red `guard` comes from stacking, and `ci-ok` is red because of it.
- **Hosted, against PR 14's branch:** three `scripts/ci` files flagged as lead-owned, and 3,726 changed lines. The same command here gives the same four errors.
- **Against `main`** (`python scripts/ci/pr_guard.py --base origin/main --head-ref claude/b1-asset-ui`): one error, 4,784 changed lines, which is the whole three-PR stack. No lead-owned file is flagged.
- **Once PR 14's branch holds `main`:** the three files drop out and the difference is 2,749 lines without docs and translations, under the 3,000 limit. If PR 16 is retargeted to `main` before PRs 13 and 14 land, its body needs a `Large PR:` line.
- `core` (both systems) and `viewer` are green.

## Test output

Built with `scripts/build.ps1` in a build slot, then, before any probe was added:

```text
ctest -R 'asset_group|copy_move|command_handlers_ui|command_routing|translation'
1/6 Test #36: copy_move ........................   Passed    5.25 sec
2/6 Test #48: translation_coverage_ui ..........   Passed   53.23 sec
3/6 Test #50: command_routing ..................   Passed   25.68 sec
4/6 Test #51: command_handlers_ui ..............   Passed  145.68 sec
5/6 Test #54: asset_group ......................   Passed   11.79 sec
6/6 Test #55: asset_group_ui ...................   Passed  211.56 sec
100% tests passed out of 6
Total Test time (real) = 453.77 sec
```

QTest totals: `asset_group` 94 passed, 2 skipped (N-6); `asset_group_ui` 52 passed; `command_handlers_ui` 35 passed; `command_routing` 7 passed; `copy_move` 27 passed, 1 skipped (needs a second volume); `translation_coverage_ui` 10 passed.

Probe output:

```text
probeRace2(qfile)   rounds 6604 other program created the target 2777 its file was overwritten 2770 of those reported as moved 2770 source gone 2770
probeRace2(control) rounds 8861 other program created the target 4714 its file was overwritten 0 of those reported as moved 0 source gone 0
probeRace2(service) rounds 386 other program created the target 341 its file was overwritten 153 of those reported as moved 153 source gone 153
probeFolderIntoItself(copy), (move): Exception code 0xc00000fd
probeMovedFolderKeepsAHiddenSystemFile: desktop.ini ok "SourceKept: ...", p.txt ok, Album ok (no warning); batchFinished ok 3 failed 0; source still holds Album/desktop.ini
probeCancelInsideAFolder: p0.bin ok, p1.bin ok, p2.bin "Copy verification failed or cancelled. Source preserved.", Album ok; batchFinished ok 3 failed 1
```

The probes were scratch additions to `tests/asset_group_tests.cpp` in the review worktree. They were reverted and never committed.

## Unverified

- Linux and `docker build` at this head: not run here.
- The Linux side of N-1: not tested.
- `folder_grid` and `input_ui`: skipped, as the brief asked.
- A move across volumes on Windows, a real slow share, and the real Recycle Bin.

## Next round

Fix N-1 and N-7, and N-2 with them. N-3 to N-6 can go in the same round or be recorded for B2. The re-review covers only `b316ced..<fix>`.
