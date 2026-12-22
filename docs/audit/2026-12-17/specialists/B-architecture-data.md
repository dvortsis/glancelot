# Specialist B: architecture, data and maintainability

Audit GLANCELOT-AUDIT-2026-12-17. Specialist B (Claude Opus 5.5 subagent). Read-only.

## Baseline and scope

- **Baseline.** `main` at `15a8fe8`. Read-only clone: `.../scratchpad/audit-clone`. Every open-PR branch was read with `git show`, `git diff` and `git merge-tree`. Nothing was checked out, built or run.
- **Execution mode.** In development, Phase 3 cycle 1 of `docs/handoff/LEAD-PLAN-2026-10-22.md`.
- **Assigned IDs.** 04, 05, 06, 08, 09, 21, 27, 28, 30, 42, 45, 46, 47, 49, 52, 53, 54, 57.
- **Inspected.**
  - Topology: `app/main.cpp`, `src/app/*`, `src/core/*`, `src/render/*`, `src/worker/main.cpp`, `include/glancelot/*`, `ui/Main.qml`, `CMakeLists.txt`, `cmake/*.cmake`.
  - The seven contracts in `docs/contracts/`. LEAD-PLAN §§2–9. PHASE3-CYCLE1. `docs/WORK-QUEUE.yaml`. `docs/DEP-DECISIONS.md`. The eight `*-FEASIBILITY.md` files.
  - Settings, recovery and slot persistence: `settings_file.cpp`, `settings_recovery.cpp`, `settings_restore.cpp`, `recovery_checkpoint.cpp`, `recovery_session.cpp`, `window_slot.cpp`, `file_lock.hpp`.
  - The mutation services:
    - on main: `copy_move_service.cpp`, `file_operation_service.cpp`, `mutation_service.cpp`, `src/core/file_operations.cpp`;
    - on the B1 stack: `asset_group.cpp`, the B1 version of `copy_move_service.cpp`, `TransferFlow.qml`, and the tests at `0324e94`.
  - `B1-REVIEW.md` on `claude/review-b1` @ `e1a4859`. Every open PR's file list, merged against `main` and against each other.
- **Excluded.**
  - Runtime behaviour: no build or ctest was possible.
  - GPU and render internals beyond the IPC boundary.
  - Security depth: D owns it. Two security observations are passed to D.
  - UX: A owns it. Performance measurement: C owns it.
  - PR 7 and PR 12 correctness: A and C own them, and their review is on record.
- **Commands.** All read-only: `git -C <clone> log/show/diff/merge-base/merge-tree --write-tree --name-only`, `grep`, `awk`, and one `python -I` pass that reads the queue. `merge-tree` writes unreferenced tree objects into the clone's object store. No ref or worktree file was changed.

## Summary

1. **The foundation holds; nothing needs a redesign.**
   - The decoder runs in its own process. Pixels come back through a lock-free transfer segment, and control messages are capped at 64 KiB.
   - The interfaces have seven frozen contracts, and new features go into library classes.
   - EN-05 (`cmake/ViewerSources.cmake`, 28 consumers) and EN-07 (per-component command handlers; `handleViewCommand` is down to 74 lines) both landed and work.
   - The persistence layer is mature: lock, read, edit, `.bak`, `QSaveFile`, revision and namespace checks, bounded sizes.
   - Deletion revalidates each item's identity and its folder chain.
   - The architecture does not need replacing for the remaining packets.
2. **The main rework hazard is `ViewerController`.** It has grown from 2065 to 2254 lines since the plan, despite EN-05. It still holds two inline decode-IPC clients (decode and prefetch), tab state, recovery, settings saves and about 100 methods. D1, which must restart from nothing, is contracted to build inside it. B9 already had to put its tab-merge logic there (B-04).
3. **Data safety.**
   - **B-01:** the ordinary copy and paste path, on `main` today, can truncate a file that appears after its existence check, and can follow a dangling link. That path runs in every non-Overwrite copy.
   - **The B1 stack is safe but incomplete** against the contract as merged in PR 22. The redo list is below, and is exact.
4. **Sequencing.**
   - The longest chain to v1 is gate → B1 redo → B2 (XL) → C1 (XL) → C2.
   - C1 also waits on undecided dependency questions.
   - Two foundation roots, D1 and D2, have no code anywhere.
   - The queue cannot be used for sequencing as it stands: B1 and A1 have no rows, and four `implementing` rows have no branch.
   - The file collisions between open PRs are cheap append-anchor conflicts, apart from B1's `Main.qml`.

## Per-area coverage

| ID | Applicability | Implementation maturity | Disposition | Evidence | Findings |
| --- | --- | --- | --- | --- | --- |
| 04 Architecture, topology | Applicable | Built, M2.x level; Phase 3 in flight | Reviewed, findings recorded | E2: topology map below | B-04, B-05 |
| 05 Stack and reuse | Applicable | Qt 6.8.3 is the only third-party library | Reviewed, no material findings | E2/E3: `CMakeLists.txt:8,36` (Qt6 and Threads only); DEP-DECISIONS §1 prefers Qt-native options (DEP-01, 03, 13, 14) and defers heavy codecs | — (see B-07 for the undecided supply route) |
| 06 Data integrity | Applicable | Settings and recovery mature; mutation services partly at the pre-journal level | Reviewed, findings recorded | E2 | B-01, B-02 |
| 08 Protocols and standards | Applicable (worker IPC, JSON settings, XMP later) | IPC built | Reviewed, no material findings | E2: worker control messages are newline JSON with a 64 KiB cap (`viewer_controller.cpp:990-991`, `:717-718`); thumbnail response cap (`thumbnail_service.cpp:189`); settings files are schema 1, under 1 MiB, with an `Unsupported` path (`settings_file.cpp:26,45`) | — |
| 09 Algorithms | Applicable | Built | Partially reviewed | E2: asset grouping is O(n log n) (B1-REVIEW); model lookups use hash indexes (`directory_entry_model.cpp:297-361`); the 100k listing cap (`directory_listing.hpp:23`) is A1's to lift. Not measured (C owns benchmarks) | B-02 (transfer plan stats each name) |
| 21 Query and data access | Applicable (listing, sort, filter, metadata) | In flight (A1, A2) | Partially reviewed | E2: `IoScheduler`-bounded metadata, cancellable listing. The incremental listing is in PR 7/12 under review by others | — |
| 27 Code quality | Applicable | — | Reviewed, findings recorded | E2: no TODO, FIXME or HACK markers in `src app include ui cmake`; dense one-line style in `monitor_customization.cpp` and `viewer_controller.cpp` (25–26 lines over 200 characters each) | B-01, B-09 |
| 28 Maintainability | Applicable | — | Reviewed, findings recorded | E2 | B-04, B-05 |
| 30 Configuration and state | Applicable | Mature | Reviewed, no material findings (one optional) | E2: `settings_file.cpp:100-218` (transaction), `window_slot.cpp:90-114`, `file_lock.hpp:20-67` (OS lock, no stale-file protocol), `settings_recovery.cpp:172,189` (`NewOnly`) | B-10 (P4) |
| 42 Complexity and debt | Applicable | — | Reviewed, findings recorded | E2 | B-04, B-05, B-09 |
| 45 Drift | Applicable | — | Reviewed, findings recorded | E2 | B-03, B-04, B-06 |
| 46 Dead code | Applicable | — | Reviewed, no material findings | E2: every `.cpp`, `.hpp` and `.qml` file under `src app include ui tests` is referenced by CMake or code. The four "unreferenced" tests are built through the `foreach` at `cmake/MonitorCustomization.cmake:28`. Superseded docs are marked (`AGENT-LANES-PLAN.md`) | — |
| 47 Legacy modernization | Applicable | Qt pinned at 6.8.3 | Reviewed, finding recorded | E2: the pin is consistent across `Dockerfile:5-7`, `build.yml:60` and `AGENTS.md`. E3/E4: open-source 6.8 LTS patch releases ended at 6.8.3, so later 6.8 security fixes are commercial-only (check against Qt's current policy). DEP-DECISIONS §4 Q4 is open | B-07 |
| 49 Refactoring opportunities | Applicable | — | Reviewed, findings recorded | E2 | B-05, B-09 |
| 52 Sequencing | Applicable | — | Reviewed, findings recorded | E2/E3 | B-06, B-08, critical path |
| 53 Feasibility | Applicable | 8 feasibility docs approved (EN-09 R3) | Reviewed, findings recorded | E3: queue `EN-09.go_no_go` (`WORK-QUEUE.yaml:1229`) | B-07 |
| 54 Rework prevention | Applicable | — | Reviewed, findings recorded | E2/E3: BASELINE "Work lost" | B-03, B-05, B-08 |
| 57 Premature optimization | Applicable | — | Reviewed, no material findings | E2: no speculative plugin ABI; DEP-08 and DEP-16 defer codecs. The viewer is a source list rather than a library, which is justified by per-target test macros (`GLANCELOT_FS_WATCH_TESTING`, `GLANCELOT_RECOVERY_TESTING`; `CMakeLists.txt:270`, `cmake/RecoveryTests.cmake:10`). The cost is 28 compiles of `viewer_controller.cpp` (C's build-time area) | — |

## Topology (04)

```
app/main.cpp ── wires QML context (src/app/viewer_context.hpp, EN-04) ──> ui/Main.qml (2248 lines: invoke, scope routing, canvas/window commands)
   │                                                                           └─ feature components own their commands (EN-07): DeleteFlow, RenameFlow, TransferHud, PhotoGrid, FolderTree, exportFlow Loader
   └─ ViewerController (src/app/viewer_controller.cpp 2254 lines; hpp 51 Q_PROPERTY, 48 Q_INVOKABLE)
        ├─ sub-objects exposed to QML: copyMoveService, mutationService, metadataModel, animationController, displayManager
        ├─ inline: decode client (decode() :952-1087), prefetch client (:703-796), lookahead, tabs (tabList), bindings, filter, recovery session, settings saves
        ├─ DecodeCache (src/app/decode_cache.*, EN-05)
        └─ QProcess ──JSON lines (≤64 KiB) + TransferSegment (named mapping / SysV)──> glancelot-decoder (src/worker/main.cpp)
glancelot_core (src/core: navigation, directory_listing, file_operations = DELETE-01 plan/revalidate, perf_trace) — Qt-free
glancelot_platform (static: io_scheduler, metadata_*, mutation_service, copy_move_service, raw_preview, display_manager, platform_integration)
Persistence: settings.json via settings_detail::transact (FileLock + .bak/.damaged + QSaveFile + revision); recovery checkpoints share that file (Policy::Checkpoint, worker thread); window slots in their own state file under the same lock primitive.
Contracts: include/glancelot/{asset_group, operation_journal, resource_ledger, capability_model, compare_panes, contracts(DecodeRequest)} + docs/contracts/*.md (frozen).
```

The sources of truth are clear and single: settings.json, the slot state file, and the listing generation. The trust boundary for untrusted image bytes is the worker process. It has no OS sandbox, which LEAD-PLAN §8 records as a known limit.

## B1: what must still change on top of `0324e94`

This is **planned work** from B1-REVIEW and the contract text merged in PR 22, not new defects. L-1, L-2 and L-4 are settled: the cycle doc ratifies the `cmake/<Slice>Tests.cmake` plus one include, and the contract's "Ratified with B1" paragraph covers L-2 and L-4. Each item names the contract clause, the code at `0324e94`, and what proves it done.

| # | Item | Contract or review source | State at `0324e94` (verified) | Required change and proof |
| --- | --- | --- | --- | --- |
| R1 | Merge `main` (EN-07) | AGENTS.md "Hot files" (EN-07 rule); PHASE3-CYCLE1 Main.qml grant | `git merge-tree origin/main 0324e94` conflicts in `ui/Main.qml`. B1 edits the cut, copy and paste branches of `handleViewCommand` (`Main.qml` diff `8650d78..0324e94`, lines ~897–919), which no longer exist on main. On main, those handlers live in `ui/TransferHud.qml:16-43` and call `viewer.copyMoveService.markCut/markCopy/pasteTo` directly. `DeleteFlow.qml` and `RenameFlow.qml` auto-merge, and their `request(...)` and `renameFile` signatures are unchanged, so EN-07's handlers still call them correctly | Move the three handlers into `TransferFlow`'s own `Connections { target: viewer }` and delete them from TransferHud. In Main.qml keep only the `modalOpen` term and the one `TransferFlow` instance. **Proof:** each command has exactly one handler, and `pasteTo` is never reached from the UI. If both fired, the paste would run once with no confirmation and the flow would then refuse. Update `tests/command_handlers_ui_tests.cpp:352-398` (the TransferHud tests) and the `TransferHud` row at `:411`. Regenerate `translations/glancelot_en_XA.ts` |
| R2 | I-2 and "Plan cost and cancel" | ASSET-GROUP.md, Lead decisions Nov 12, third bullet | `buildTransferPlan` (`copy_move_service.cpp` @ `0324e94`, ~586–679) checks cancel only in the first loop (`:606`). `occupied()` stats every name (`QFileInfo` at `:632`), as does every `(n)` probe (`:649-651`, up to 10,000). `planPool` has one thread (`:707`). `transferKey` folds case by compile-time `#ifdef Q_OS_WIN` (`:571-577`) | Read the destination once into a set of full names, with hidden, system and dangling-link entries included. Check cancel in the second loop and in the `(n)` search. Compare names by the **volume's** case rule, reusing the probe behind `LookupBackend::caseSensitive`, not by OS. **Proof:** a cancel during the second loop frees `planPool` (a test with a gated lookup); a mixed-case collision is found on a case-insensitive fixture and kept distinct on a case-sensitive one |
| R3 | I-3 and "What counts as one asset" (both scopes) | Lead decisions Nov 12, second bullet; `d398d63` | Asset keying happens only `if (scope == Asset && kind == File)`, by `parent/stem` (`:619-622`). So under asset scope `notes.txt` and `notes.pdf` become one set, and a left-out `IMG.tif` joins the `IMG.CR2` set. Under file scope every request has its own key, and a single item is renamed through `completeBaseName` (`:640-641`), so selecting `IMG.CR2` and `IMG.CR2.xmp` gives `IMG (2).CR2` and **`IMG.CR2 (2).xmp`**. The sidecar no longer names its photo. At execution, `processItem` calls `resolveCollision` per member (`:999`), so a target that appears after the plan can give members different `(n)` or skip one member | Key by **group membership** in both scopes: `Other` items and folders are each their own key, and a left-out Derived file is keyed with its own FullName sidecar. `Planned` (frozen header) has no group id, so expose one through `asset_group_internal.hpp` (for example, a group key per `included` index), not through the public header. A stem cannot tell a left-out Derived file from its group. At execution, check every member's planned target before the asset's first member. If any is now taken, skip the whole asset and report "skipped because the destination changed" (new `failureText` string). **Proof:** tests for `notes.txt`+`notes.pdf`, `IMG.tif`(+`.tif.xmp`) beside `IMG.CR2`, the file-scope `IMG.CR2`+`IMG.CR2.xmp` keep both, and a late target under keep both and under skip |
| R4 | Copy into the source's own folder (replaces L-3) | Lead decisions Nov 12, first bullet; `docs/decisions/2026-11-12-copy-into-own-folder.md` | `nothingToDecide` requires `plan.collisions.length === 0` (`TransferFlow.qml` @ `0324e94`, `:69-72`). A copy into its own folder collides with itself, so the dialog opens | Mark each collision row `self: true` when its target equals its source under the same-folder key. On the **first plan only**, in file scope, when every collision is a self-collision and nothing else needs deciding, confirm with keep both. Group members share one `(n)`; this depends on R3. **Proof:** Ctrl+C, Ctrl+V in place gives `name (2)` with no dialog; `IMG.CR2`+`IMG.CR2.xmp` gives `IMG (2).CR2`+`IMG (2).CR2.xmp`; a companion, a foreign collision, an exclusion or `companionsIncomplete` still opens the dialog |
| R5 | I-1: test of a read cut off partway | B1-REVIEW I-1 | The code is right (`asset_group.cpp:458`), but the reviewer's mutation `reviewer-partial-read-grouped` survives (81/81) | Add the test: `a.CR2` and `a.jpg` are read, `a.NEF` falls past the budget, asset scope. Expect `included == {a.CR2}` and `companionsIncomplete`. **Proof:** the mutation fails the test |
| R6 | I-4: fixed sleep in a test | B1-REVIEW I-4; AGENTS.md sleep rule | `tests/asset_group_ui_tests.cpp:529` has `QTest::qWait(1000); // sleep-ok` | Plan a sentinel after `gate.release()` and wait with `QTRY_COMPARE_WITH_TIMEOUT(planned.count(), 1, 10000)`. Assert it carries the sentinel id and that `started` is empty |
| R7 | P-1: an older paste clears a newer cut | B1-REVIEW P-1 | `TransferFlow.qml:97`: `if (wasMove) { service.clearClipboard(); clipboardPaths = [] }` runs unconditionally | Clear only when `clipboardPaths` (or `service.clipboardTargets()`) still equals `request.paths`. **Proof:** a Ctrl+X during the 400 ms window survives a paste-through move |
| R8 | P-3: one unreadable folder stops all later lookups | B1-REVIEW P-3 | `asset_group.cpp:427`: `if (out.companionsIncomplete \|\| outOfBudget()) { ...; break; }` | Break on the budget only, and `continue` past an unreadable folder. Recommended, cheap |
| R9 | P-5: a failed paste-through leaves state behind | B1-REVIEW P-5 | `confirmPlan` failure branch (`:88-91`) closes the dialog but leaves `phase` and the service's ready plan | Call `discardPlan()` there |
| R10 | P-10: production build lines in a tests file | B1-REVIEW P-10; PHASE3-CYCLE1: "New sources go in the existing per-area source lists" | `cmake/AssetGroupTests.cmake` holds `target_sources(glancelot_platform ...)`, `target_link_libraries(glancelot_platform PUBLIC glancelot_core)` and `qt_target_qml_sources(glancelot ...)` | Move them into the `glancelot_platform` list in root `CMakeLists.txt:41-49` and the app's QML list, marked `# B1`. This touches lead-owned CMake: **the lead must grant it**, or record an accepted exception |
| R11 | Optional polish | B1-REVIEW P-2, P-4, P-6, P-7 | Not done | A `withinPlan` collision wording; `UiRadioButton` order, Tab stop and double focus ring; a neutral planning title; no "Included" on a refused rename. All can be deferred to B2 without risk |

Checked and **not** needed: the summary keys `companionsNotListed`, `companionsIncomplete` and `name` on companion rows are present (`asset_group.cpp` @ `0324e94` `:547-567`). `name` is also on the `targets`, `collisions` and `rejected` rows (`copy_move_service.cpp` `:580`, `:658-661`). Overwrite is refused (`confirmTransfer`, `:917`). The three header diffs match the contract.

Order: R1 first, alone, because everything else rebases on it. R2 and R3 change the same function, so do them in one commit series. R4 depends on R3. R5–R9 are independent.

## Findings

### B-01: Non-Overwrite copy opens the target with `Truncate` after a separate existence check
- **Primary audit ID / related IDs:** 06; related 27, 30. Link safety goes to D (07/31).
- **Type / severity / confidence / evidence class:** Defect / P2 / medium-high / E2.
- **Affected requirements, components, platforms and implementation maturity:** COPY-MOVE-01 (F020) and COPY-SAFETY-01, the default copy and paste path (keep both and skip), on both platforms. Implemented on `main`, and unchanged in the B1 stack (`0324e94` `:1131`).
- **Observed condition:**
  - `resolveCollision` (`src/app/copy_move_service.cpp:66-97`) decides a name is free with `QFileInfo::exists` and `QDir::exists`.
  - Later, the non-Overwrite branch opens that path with `QIODevice::WriteOnly | QIODevice::Truncate` (`:927-928`).
  - Three consequences:
    - A file created at that name between the check and the open is truncated and overwritten. Another Glancelot window pasting the same file, or a sync client, can create one.
    - `QFileInfo::exists` is false for a dangling symlink, so on Linux the open follows the link and creates the file at the link's target, which may lie outside the destination folder.
    - If the `(n)` search reaches 10,000, `resolveCollision` returns the existing `targetPath` (`:97`), and keep both then truncates it.
  - The Overwrite path already uses `NewOnly` for its temporary file (`:306-307`), so the project knows the pattern.
- **Expected condition and source of expectation:** the COPY-MOVE and COPY-SAFETY rule that only an explicit Overwrite replaces an existing file, and never by truncating it in place. ASSET-GROUP's late-target rule: "A destination name that appears after the plan never splits an asset… reported as skipped." DELETE-PLAN's link rules ("never follow links").
- **Evidence references and reproduction steps:** static, as above. Reproduction for a later test: create a dangling symlink `dest/p1.png -> /tmp/elsewhere/p1.png` and copy `p1.png` into `dest` with keep both. Expected: `p1 (2).png`, or a refusal. Observed by reasoning: `/tmp/elsewhere/p1.png` is created.
- **Impact, likelihood/exposure and preconditions:** silent loss of a destination file's contents, or a write outside the chosen folder. Needs a race, or a planted dangling link in the destination. Likelihood is low, impact is data loss, and the path is the most-used mutation.
- **Root cause:** check-then-act on names, with the existence check following links.
- **Simplest recommended remedy:** open the direct target with `WriteOnly | NewOnly`. That is `O_CREAT|O_EXCL`, which also refuses any symlink. On `EEXIST`, re-resolve: the next `(n)` under keep both, skip under skip, or for an asset under B1 R3, skip the whole asset as "destination changed". Make `resolveCollision` return empty, never the colliding path, when the search runs out. Treat `isSymLink()` as occupied, as the B1 plan's `occupied()` already does.
- **Alternatives and tradeoffs:** write to a temporary and rename without replace (`renameat2(RENAME_NOREPLACE)` or `MoveFileEx` without `REPLACE_EXISTING`). That is stronger, but larger than needed.
- **Dependencies, migration/compatibility risks, relative effort:** XS–S. Lands naturally as part of B1 R3's execution-time hook. B2 will replace this path with journaled execution, so fix it minimally now.
- **Acceptance criteria and verification procedure:** tests for a dangling-link target (POSIX), a target created between plan and execution (through a test hook), and an exhausted search. None may overwrite or write outside the destination.
- **Recommended disposition:** fix before B2 (as part of the B1 redo).
- **Limitations / open questions:** not reproduced, because no build was possible. Windows symlink creation needs a privilege, so the link case is mainly Linux and Docker.

### B-02: B1 transfer plan does not yet meet the November 12 contract (the redo list R1–R4)
- **Primary audit ID / related IDs:** 06; related 09, 52, 54.
- **Type / severity / confidence / evidence class:** Planned work (from the review) with a data-integrity edge / P1 for B1 completion, because B2 builds on it / high / E2.
- **Affected requirements, components, platforms and implementation maturity:** F022 and ASSET-GROUP. PRs 13→14→16 at `0324e94`. Approved, not merged, and its round-2 fixes are lost.
- **Observed condition:** see the redo table, R1–R4. No path mutates a file the confirmation didn't list; B1-REVIEW's safety conclusions hold. But under keep both and skip, assets are split or wrongly joined, the sidecar's link to its photo breaks in file scope, the plan can't be cancelled after its first loop, and the stack conflicts with `main`.
- **Expected condition and source of expectation:** `docs/contracts/ASSET-GROUP.md`, "Lead decisions, November 12, 2026", as amended by `d398d63`.
- **Evidence references:** `git merge-tree --write-tree --name-only origin/main origin/claude/b1-asset-ui` reports a conflict in `ui/Main.qml`. Code lines are cited in R1–R4.
- **Impact:** B2's journal records "the expanded exact list" and the per-plan collision decision. Building B2 before R2 and R3 would mean journaling the wrong asset boundaries, and then rework.
- **Root cause:** the contract changed after review (PR 22), and the round-2 commits were never pushed.
- **Simplest recommended remedy:** do R1–R10 in that order on `0324e94`, with a fresh B1 re-review limited to `0324e94..tip`.
- **Dependencies, effort:** M. R1 is S, R2 and R3 together are M, R4 is S, R5–R10 are XS each.
- **Acceptance criteria:** as in the table, plus `asset_group`, `asset_group_ui`, `copy_move`, `command_handlers_ui` and `command_routing` passing at the restored gate.
- **Recommended disposition:** fix before B2 (dependency).
- **Limitations:** the Linux case-sensitive branch and real shares are unverified, as in B1-REVIEW.

### B-03: In-flight work lives only in unpushed local or cloud state
- **Primary audit ID / related IDs:** 54; related 52, 45. Process enforcement goes to D (44).
- **Type / severity / confidence / evidence class:** Design risk (process) / P1 / high / E3, from BASELINE "Work lost" and `git branch -r`.
- **Observed condition:**
  - B1 round 2 (25 commits) was lost with the local folder.
  - D1, D2, B8 and E5 never pushed a branch: no `claude/d1-*`, `d2-*`, `b8-*` or `e5-*` exists in the clone's remotes.
  - The queue still marks all four `implementing` (`WORK-QUEUE.yaml`, state field).
  - PHASE3-CYCLE1 says each slice "opens a draft PR with its first push", but nothing enforces a first push.
- **Expected condition:** repository documents are the only shared memory (LEAD-PLAN §3, "Memory and communication"), so unpushed work does not exist for the plan.
- **Impact:** two foundation roots (D1 → D2/D5/D6/D8/F4/C3; D2 → D4/E4/F2) and a reviewed fix round must be redone.
- **Simplest recommended remedy:** make an AGENTS.md rule, which is the lead's call: push to `claude/<slice>` after every commit, and open the draft PR on the first commit. The lead checks for a remote branch within the first hour of each slice. Queue rows go to `implementing` only when a remote branch exists.
- **Effort:** XS. **Disposition:** fix now (before restarting any slice).
- **Limitations:** the cloud environments may still hold the D1, D2, B8 and E5 output (BASELINE). Checking them is cheaper than redoing the work.

### B-04: `ViewerController` keeps absorbing feature logic, and the cycle's "thin call site" grant is already exceeded
- **Primary audit ID / related IDs:** 28; related 04, 42, 45, 54.
- **Type / severity / confidence / evidence class:** Design risk / P2 / high / E2.
- **Affected requirements, components, platforms and implementation maturity:** `src/app/viewer_controller.cpp` and `include/glancelot/viewer_controller.hpp`; D1, B9, E1 and every future tab or decode feature.
- **Observed condition:**
  - **Size.** 2254 lines, up from 2065 when LEAD-PLAN §2 was written. 24 commits since `c4e0829`. 50 includes, 51 `Q_PROPERTY`, 48 `Q_INVOKABLE`.
  - **What it holds inline:**
    - the decode client: `decode()` `:952-1087`, with JSON-line parsing and `TransferSegment` handling;
    - a second, parallel prefetch client: `startPrefetch()` `:703-796`, with the same parsing loop;
    - lookahead;
    - tab state (`tabList`);
    - recovery checkpointing;
    - binding, filter and preference saves.
  - **The grant is already exceeded.** PR 27 (B9) adds about 25 lines of tab-merge logic (`adoptTabs`, `restoreContext`) inside `ViewerController::Private`. The grant is "one member, one construction line and one `Q_PROPERTY` or `Q_INVOKABLE` forwarder" (PHASE3-CYCLE1, "Hot-file grants"). The cause is that tab state is private to the controller, so the library class `RestoreOffer` cannot own the merge.
  - **D1 will build here too.** `docs/contracts/DECODE-TIER.md` anchors D1 on controller line numbers (`:545`, `:1001`, `:1702`, `:428`; the migration table at `:168-175`). D1 is the next large packet in this file, and it must restart.
- **Expected condition:** LEAD-PLAN §3 hot-file rule ("New behaviour goes into library classes under `src/app/` with a thin call site"). LEAD-PLAN §7 lists hot-file collisions as a top concern.
- **Impact:**
  - Every D1, D5, D6, F4 and C3 change serializes on one file.
  - The duplicated decode and prefetch IPC logic must be changed twice for tiers, labels and the byte caps.
  - Review cost grows.
  - Grant breaches become normal.
- **Root cause:** EN-05 extracted only the decode cache. Tabs were deliberately excluded "until Phase 1", and never revisited.
- **Simplest recommended remedy:** two mechanical extractions, no behaviour change, in the EN-05 style:
  - (a) `src/app/decode_client.{hpp,cpp}`: one worker-session class used by both the decode and prefetch paths. Make it D1a's first commit, or a short EN packet before D1 restarts.
  - (b) A value-owned tab list (`src/app/tab_list.*`) that `RestoreOffer` and the recovery code can call. B9 then shrinks to a forwarder.
  - No new public header; the controller header stays unchanged.
- **Alternatives and tradeoffs:** leave it, and accept serial D-track work plus a second copy of the tier logic. That is cheaper now and costlier through M5.
- **Dependencies, effort:** (a) M, before D1; (b) S–M, before B9 merges or right after it.
- **Acceptance criteria:** `viewer_acceptance`, `cache`, `fs_watch`, `recovery_controller`, `tabs_recovery` and `reference_pin` pass unchanged. The decode IPC parsing exists once (`grep readAllStandardOutput src/app/viewer_controller.cpp` returns 0 hits).
- **Recommended disposition:** before the dependency: (a) before D1 restarts; (b) a lead decision on B9 (accept with a follow-up, or extract first).
- **Limitations:** no build was possible to check that the extraction is purely mechanical.

### B-05: Three "(n)" collision namers and two existence-check styles across the mutation services
- **Primary audit ID / related IDs:** 49; related 27, 42.
- **Type / severity / confidence / evidence class:** Optimization (consolidation) / P3 / high / E2.
- **Observed condition:** each of these generates numbered names with its own existence semantics:
  - `resolveCollision` (`copy_move_service.cpp:66-97`): follows links, uses `completeBaseName`;
  - B1's plan-time `renamed()` and `occupied()` (`0324e94` `:630-651`): counts links as occupied, uses the asset split;
  - folder creation (`mutation_service.cpp:133-141`).
  - Planned packets B4 (batch rename), B5 and B6 (basket, drag and drop) will need the same thing.
- **Expected condition:** one implementation per rule (ASSET-GROUP: "Keep both gives every member the same numbered name").
- **Impact:** divergent naming and link handling, as B-01 and R3 show. B4, B5 and B6 would add a fourth and fifth.
- **Simplest recommended remedy:** one internal helper beside `asset_group_internal.hpp`: `numberedName(split, n)` and `NameSet`, with a per-volume case rule and link-aware membership. B1 R2 and R3 and B-01 use it, and B2 and B4 reuse it.
- **Effort:** S, folded into the B1 redo. **Disposition:** before B2.

### B-06: The queue and docs no longer describe the work in flight
- **Primary audit ID / related IDs:** 45; related 52. Governance goes to D (37/44).
- **Type / severity / confidence / evidence class:** Unexpected gap (documentation drift) / P3 / high / E2.
- **Observed condition:**
  - `docs/WORK-QUEUE.yaml` has no `B1` or `A1` row, yet `B2.depends: [B1, PHASE2-CONTRACTS]` and `A2.depends: [A1, ...]`.
  - D1, D2, B8 and E5 are `implementing` with no branch (B-03).
  - AGENTS.md still says "at most four child sessions", while the queue's `slice_cap` says 12 "until AGENTS.md is updated".
  - F3 and E6 branched from `bdef861`, which is before the cycle document (`141db31`) the cycle says every slice starts from. Their merges are clean.
  - F3 edits `src/app/metadata_parser.cpp` (+3 lines adding two GPS reference items to the HUD record), a file not granted in PHASE3-CYCLE1.
- **Impact:** a fresh lead or a cloud session cannot derive the critical path or the blockers from the queue.
- **Remedy:**
  - Add B1 and A1 rows with their PRs and review state.
  - Set D1, D2, B8 and E5 to `ready` until a branch exists.
  - Sync AGENTS.md with the slice cap.
  - Record F3's parser edit as an open question for the lead.
- **Effort:** XS. **Disposition:** fix now (lead bookkeeping).

### B-07: The first third-party dependency and the Qt line are undecided, and C1, D7, M5 codecs and F6 depend on them
- **Primary audit ID / related IDs:** 53; related 05, 47, 52.
- **Type / severity / confidence / evidence class:** Blocker (decision) / P2 / high / E3.
- **Observed condition:**
  - Every DEP entry is still "a proposal" (`DEP-DECISIONS.md:3`).
  - §4 lists open questions: supply route (DEP-16, vcpkg versus FetchContent), the XMP preservation level (DEP-01, the C1 acceptance basis), HEIC posture, and Qt ≥ 6.10 (DEP-08).
  - The project has never added a third-party library (`CMakeLists.txt` finds only Qt6 and Threads), so the packaging, notices and Docker paths for one are unproven.
  - The open-source Qt 6.8 LTS line gets no public patch releases after 6.8.3. That is E4 and needs checking against Qt's current policy.
- **Impact:**
  - C1 (XL, on the longest chain) can't freeze its acceptance without DEP-01 Q2.
  - D7 and M5 AVIF/JXL can't start without DEP-16.
  - F6 notices depend on both.
  - A late Qt move would re-qualify every UI test and the 6.8.3 pitfalls already worked around.
- **Simplest recommended remedy:** the lead records decisions now, not at each packet's freeze:
  - DEP-16: FetchContent with SHA256 until the first native codec, then reassess;
  - DEP-01: infoset-level preservation accepted, or not;
  - Qt: stay on 6.8.3 for v1 with a recorded security-patch posture, or plan one Qt move before M5.
  - Then run one minimal experiment: libjpeg-turbo through the chosen route, built in the Windows zip and the Docker image, with notices generated. That proves the route before D7.
- **Effort:** XS (decisions) plus S (experiment). **Disposition:** decision required, before C1 and D7.

### B-08: Critical path and unproven packets (sequencing)
- **Primary audit ID / related IDs:** 52; related 53, 54.
- **Type / severity / confidence / evidence class:** Planned work / sequencing risk / P2 / medium / E2/E3.
- **Observed condition and recommendation:** see the next section.

### B-09: Dense one-line style in core state code
- **Primary audit ID / related IDs:** 27; related 28.
- **Type / severity / confidence / evidence class:** Optimization (readability) / P4 / medium / E2.
- **Observed condition:** validation and state code is packed into very long lines, for example `monitor_customization_state.hpp:72`, `recovery_checkpoint.cpp:48`, the `SettingsRetries` class in `settings_file.cpp`, and `adoptTabs` in PR 27. 25–26 lines over 200 characters each in `monitor_customization.cpp` and `viewer_controller.cpp`.
- **Remedy:** apply clang-format to files as they are touched (a lead-owned `.clang-format`). No sweep.
- **Disposition:** defer. Optional.

### B-10: Recovery checkpoints rewrite the whole preferences file and its `.bak` every 500 ms of movement
- **Primary audit ID / related IDs:** 30; related 06.
- **Type / severity / confidence / evidence class:** Optional enhancement / P4 / medium / E2.
- **Observed condition:**
  - `recovery_checkpoint.cpp:114-158` goes through `settings_detail::transact` with `Policy::Checkpoint`.
  - For a non-Restore policy the transaction rewrites `settings.json.bak` from the previous primary, then the primary (`settings_file.cpp:200-206`). Each is an fsync'd `QSaveFile` of up to 1 MiB.
  - The position timer is 500 ms (`viewer_controller.cpp:338`). The writes run on a worker thread (`recovery_session.cpp:65`).
  - So the "last good" backup of user preferences is replaced about every 500 ms while the user navigates. A preferences edit written by a bug is backed up within a second, and checkpoints contend with import and restore under the same lock (`Conflict`, `Busy`).
- **Remedy (optional):** keep checkpoint state in its own file beside the slot state, or skip `.bak` rotation for the Checkpoint policy.
- **Disposition:** defer. Measure first (C).

## Critical path, collisions and unproven packets (52, 53, 54)

**Critical path to v1 (M3–M6).** It follows LEAD-PLAN §6 "Critical dependency edges" and the current state:

1. **Restore the authoritative gate.** D owns this; it is in BASELINE: the runner is offline and `windows-gate.yml:81` points at the deleted checkout. Nothing can reach `done` without it.
2. **Data-safety chain, the longest:** B1 redo (M) → **B2** (XL: journal, operation center, all mutations journaled) → **C1** (XL; also needs the DEP-01 decision, B-07) → **C2** (L; also needs A2) → F7. B2 also gates B4, B5, B6 and D7.
3. **Browse chain:** PR 7 (A1, R3-B1 blocking, conflicts with main in `CMakeLists.txt` and `ui/PhotoGrid.qml`) → PR 12 re-review → **A2** → A3, A4, A6, A7, C2 and C5.
4. **Decode chain:** restarts from zero. D1 (XL, with B-04a first) → D2 → D4 → F5. D1 also gates D5 (with E1), D6, D8, F4 and C3.
5. **Resource chain:** E1 (PR 26 is part a, draft, unreviewed) → A5, C3, D3, D5, E2, E3, F1 → F2.

Tracks A, B and D can run in parallel. The serial resources are the gate (one runner) and the lead's integration. B2 and D1 are the two XL items the most packets wait on, so start them as soon as B1 merges and B-04a lands.

**PR collision map.** Measured with `git merge-tree` for each open PR against `main` and against each other, at their head SHAs:

| Pair | Real conflicts | Nature |
| --- | --- | --- |
| B1 (PR 16) × main, and × every other PR | `ui/Main.qml` | One cause: B1 is based before EN-07 (R1). After R1, only B9's one `WorkspaceRestore` line touches Main.qml |
| PR 7 × main | `CMakeLists.txt`, `ui/PhotoGrid.qml` | Already known (A1-REVIEW-R3); PR 12 has main merged in and merges clean |
| E6 × F3; E1 × REL-01; B9 × E1; B9 × REL-01 | `CMakeLists.txt` | Same-anchor `include(cmake/<Slice>Tests.cmake)` appends; E1 also edits the `glancelot_platform` list |
| B9 × F3 | `src/app/command_registry.cpp` | Adjacent per-slice blocks |
| All UI PRs | `translations/glancelot_en_XA.ts` | Merges clean pairwise; regenerate on conflict, as the cycle rule says |
| B9 × F3 | `cmake/ViewerSources.cmake` | Overlap only, merges clean |
| E6 × REL-01 | `app/main.cpp` | Overlap only, merges clean. B8 owns `main.cpp` but has no branch |
| F3 × REL-01 | `ui/SettingsDialog.qml` | Overlap only, one registration line each, merges clean |

So file ownership is working. Apart from B1, every conflict is a cheap append at a shared anchor (P3). A suggestion for the lead: give each slice its own anchor comment line, or keep includes sorted, so appends stop colliding.

**Unproven packets and items (53).**

| Item | Status | Smallest experiment, with pass/fail |
| --- | --- | --- |
| First third-party dependency route (DEP-16), libjpeg-turbo (DEP-02) | Undecided, never done | Build libjpeg-turbo through the chosen route into the Windows zip and the Docker image, with notices. Pass: both artefacts run a `tj3Transform` smoke test, and THIRD_PARTY_NOTICES is generated |
| C1 XMP "write our own" (DEP-01) | Feasible on paper; preservation level undecided | Round-trip the Lightroom, Capture One and darktable fixtures. Pass: unknown elements are preserved at infoset level and the round trip is idempotent |
| D1 persistent-worker experiment (PERF-DECODE) | Not started (lost) | Behind a switch: p50 and p95 launch-to-first-pixel against today's per-decode process on the M3 fixture set |
| D5 region decode | Codec-dependent, unproven | Qt `QImageReader::setClipRect` support per format, measured on JPEG, TIFF and PNG at 100+ MP under the ledger ceiling |
| E1 cgroup/OS headroom | In PR 26 (part a), unreviewed | Docker with `--memory`: the effective limit reads the cgroup and the pressure response triggers |
| F039 A/B, F048 A/B, F071, F074a, F076a, F078a | GO in the EN-09 record (`WORK-QUEUE.yaml:1229`), no packets | None needed before v1 scope is decided. F077 is NO-GO; F024 is deferred until F023 and F028 |
| Physical qualification (CANVAS-UI, DECODE-01, MONITOR-VERIFY-01) | `integration` or `ready` since October | User-run runbooks; A and C own them |

## Positive assurances (retain)

- **Settings transaction** (`settings_file.cpp:100-218`): cross-process lock, a parsed and validated primary, recovery from `.bak` with `.damaged` evidence, `QSaveFile` commit with jittered retry, revision and namespace conflict checks, a preimage seal for Restore, cancellation at every stage, and a 1 MiB cap. **`FileLock`** (`file_lock.hpp`) uses OS locks and deliberately avoids QLockFile's stale-file protocol.
- **Deletion** (`src/core/file_operations.cpp:227-305`): duplicate and ancestor collapse, then per-item revalidation of the folder chain, identity, kind, link status and metadata before each trash.
- **Worker boundary:** the 64 KiB control-message cap, the transfer segment designed so no process waits on another (`transfer_segment.hpp:1-14`), and generation fencing on every message.
- **EN-05 and EN-07 work:** one viewer source list with 28 consumers, and `handleViewCommand` at 74 lines. The cycle's slices add 1–3 lines to Main.qml, the controller and SettingsDialog, apart from B9 (B-04).
- **No dead source files**, and no TODO, FIXME or HACK markers.
- **B1's safety core** (from B1-REVIEW, confirmed in code): file-only by default, confirm executes the snapshot, revalidation before each item, Overwrite refused.

## Cross-domain dependencies and hand-offs

- **To D (security):** B-01's dangling-link write. Also `platform_integration.cpp:57-65` ("Open terminal here"):
  - The PowerShell fallback doubles only ASCII `'`. PowerShell also treats U+2018–U+201B as single-quote delimiters, so a folder name containing `’` may break out of `-LiteralPath '...'`.
  - The `wt.exe -d <dir>` path passes the folder name to Windows Terminal, whose command line treats `;` as a subcommand separator.
  - Both are E4. Please verify, and consider `-EncodedCommand`, or `QProcess::setWorkingDirectory` with no path in the command line.
- **To D (governance):** B-03 and B-06; the gate restoration on the critical path.
- **To C:** B-10 (measure checkpoint write cost); the 28 compiles of `viewer_controller.cpp` (PERF-BUILD); B1 R2's plan cost on a real share.
- **To A:** F3's two extra HUD items ("Latitude Reference", "Longitude Reference") are user-visible. PR 7's blocking review stays on the browse chain.

## Blockers and missing evidence

- No build and no ctest. Every finding is E2, E3 or E4. B-01 and R2–R4 need tests at a restored gate.
- Not verified: Linux and Docker case-sensitive behaviour, real network shares, Windows symlink cases, physical displays.
- The output of D1, D2, B8 and E5 in their cloud environments is unknown (BASELINE).
- PR 28's red viewer job and PR 26 and PR 27 code quality were not reviewed in depth (D and C own them).

## Evidence index

- E-01: `git merge-tree --write-tree --name-only origin/main origin/claude/b1-asset-ui` reports `CONFLICT (content): Merge conflict in ui/Main.qml`.
- E-02: `ui/TransferHud.qml:16-43` on `15a8fe8` (the cut, copy and paste handlers).
- E-03: `0324e94:src/app/copy_move_service.cpp` `:571-679`, `:917`, `:999`.
- E-04: `0324e94:ui/TransferFlow.qml` `:69-72`, `:84-99`.
- E-05: `0324e94:src/app/asset_group.cpp` `:427`, `:458`, `:547-567`.
- E-06: `0324e94:tests/asset_group_ui_tests.cpp:529`.
- E-07: `15a8fe8:src/app/copy_move_service.cpp` `:66-97`, `:306-307`, `:927-928`.
- E-08: `15a8fe8:src/app/viewer_controller.cpp` `:338`, `:703-796`, `:952-1087`, `:990-991`.
- E-09: `git diff 15a8fe8 origin/claude/b9-restore-ui -- src/app/viewer_controller.cpp` (adds about 31 lines).
- E-10: the pairwise `merge-tree` results in the collision table.
- E-11: `docs/WORK-QUEUE.yaml`: no `id: B1` or `id: A1`; `B2.depends`; states; `slice_cap`.
- E-12: `docs/DEP-DECISIONS.md:3`, `:198-206`.
- E-13: `docs/contracts/ASSET-GROUP.md` "Lead decisions, November 12" (`d398d63`).
