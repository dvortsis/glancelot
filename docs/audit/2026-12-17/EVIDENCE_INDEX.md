# Evidence index

## Common context

| Item | Value |
| --- | --- |
| Audit | GLANCELOT-AUDIT-2026-12-17 |
| Baseline | `dvortsis/glancelot` `main` @ `15a8fe838ef0697fc3b33ceaf24c2a9b9508939c`, plus every remote branch fetched on 2026-12-17 |
| Clone | A read-only scratch clone (session scratchpad `audit-clone`). It was not modified, and nothing was pushed. |
| Environment | Windows 11 (MONDOSHAWAN). No Qt and no build directories exist, so nothing was built and no tests ran locally. `gh` read-only calls against GitHub. |
| Dates | 2026-12-17 (MST) |

Specialist evidence IDs (E-Cxx in report C, E-xx in report B, and similar) appear in each report under `specialists/`. The IDs below are the consolidated ones the findings cite.

## Evidence classes

- **E1** reproduced: a GitHub Actions log or an API result.
- **E2** verified static: source or config read at a stated SHA.
- **E3** documented: project docs or a review document.
- **E4** inferred.
- **E5** unavailable.

## Evidence

| ID | Class | Source | Command or path | Result | Verified by |
| --- | --- | --- | --- | --- | --- |
| E-001 | E1 | Repository state | `git clone` + `git fetch '+refs/heads/*:refs/remotes/origin/*'`; `gh repo view --json pushedAt` | `main` = `15a8fe8`. The last push was 2026-11-12 23:27 UTC. 144 remote branches. | Parent |
| E-002 | E1 | Open PRs | `gh pr list --state all`; `gh pr view <n> --json additions,deletions,changedFiles,statusCheckRollup` for PRs 7, 12, 13, 14, 16 and 24–28 | Sizes and checks as tabled in BASELINE.md. PR 12's `guard` is red (stacking artefact). PR 28's `viewer` is red. | Parent |
| E-003 | E1/E2 | Gate status | `gh api repos/dvortsis/glancelot/actions/runners`; `gh run list --workflow windows-gate.yml`; `.github/workflows/windows-gate.yml:81`; `scripts/gate-lock.ps1:9-10`; `scripts/build-slot.ps1:6-7`; AGENTS.md:54 | The runner `MONDOSHAWAN-glancelot-gate` is **offline**. The workflow has had 2 runs (both `workflow_dispatch`, 2026-10-22), both failed. `MAIN_CHECKOUT: C:\src\Github\Glancelot` points at the deleted checkout. | Parent, D |
| E-004 | E2 | Advisory suites | `.github/workflows/build.yml:67-70`; `cmake/TestLabels.cmake:120-130` | `-LE budget` blocks, and `-L budget` runs with `continue-on-error: true`. The `budget` label covers all of `folder_grid`, `input_ui`, `fs_watch_budget`, `fs_watch`, `cache`, `window_slots` and `recovery_controller`. | Parent, C |
| E-005 | E2 | Metadata parser | `src/app/metadata_parser.cpp:44-52` (`canRead` uses `int offset + len <= size`), `:120-152` (`valueOffset = static_cast<int>(tiff.u32(...))`), `:374-402`; `src/app/viewer_controller.cpp:325-328` (runs in the GUI process) | The check overflows for file offsets near `INT_MAX`. | Parent, D |
| E-006 | E2 | Copy collision path | `src/app/copy_move_service.cpp:66-97` (`resolveCollision`: exists check, returns `targetPath` when exhausted); `:927-928` (`WriteOnly \| Truncate`); `:306-307` (Overwrite temp uses `NewOnly`) | Check-then-truncate | Parent, B |
| E-007 | E2/E4 | Terminal launch | `src/app/platform_integration.cpp:50-65` (`wt.exe -d <dir>`, PowerShell `-Command "Set-Location -LiteralPath '<dir>'"` with only ASCII `'` doubled); `ui/FolderTree.qml:1057-1059`; `command_registry.cpp:24` (Ctrl+Alt+T) | PowerShell also treats U+2018–U+201B as quotes (E4: language behaviour, not executed here). | Parent (raised by B) |
| E-008 | E2 | Canvas sampling | `src/render/image_canvas.cpp:135-137`: `newSampler(Linear, Linear, QRhiSampler::None, ...)`. No mipmap generation anywhere in `src/render`. | Single-tap bilinear minification | Parent, A |
| E-009 | E2 | Transfer result signals | `include/glancelot/copy_move_service.hpp:84-85` declares `itemFinished` and `batchFinished`. A grep of `ui`, `app`, `src` and `include` finds no consumer apart from the emits. `ui/TransferHud.qml:16-43` holds the cut, copy and paste handlers. | Failures are not surfaced on `main` | Parent, A |
| E-010 | E2 | B1 redo state | `git merge-tree --write-tree --name-only origin/main origin/claude/b1-asset-ui` (conflict in `ui/Main.qml`); at `0324e94`: `copy_move_service.cpp:571-679,917,999`, `TransferFlow.qml:69-99`, `asset_group.cpp:427,458,547-567`, `tests/asset_group_ui_tests.cpp:529` | Redo list R1–R10 (specialist B) | B |
| E-011 | E3 | B1 review and contract | `claude/review-b1` @ `e1a4859` `docs/verification/B1-REVIEW.md`; `docs/contracts/ASSET-GROUP.md` @ `d398d63` ("Lead decisions, November 12, 2026") | I-1..I-4, P-1..P-10, L-1..L-4 | B |
| E-012 | E3/E2 | A1 review | `claude/review-a1` @ `9b8ec0f` `A1-REVIEW-R3*.md`; `ui/PhotoGrid.qml` `onModelReset` with `Qt.callLater` on PR 7, PR 12 and `main` | R3-B1: 397 rows off. R3-I1: 1 failure in 4 runs. | A |
| E-013 | E2 | Controller structure | `src/app/viewer_controller.cpp` (2254 lines; decode client `:952-1087`, prefetch client `:703-796`); `git diff 15a8fe8 origin/claude/b9-restore-ui -- src/app/viewer_controller.cpp` (+~31 lines) | Grant exceeded | B |
| E-014 | E3 | Dependency decisions | `docs/DEP-DECISIONS.md:3,198-206`; `CMakeLists.txt:8,36` (Qt6 and Threads only); queue EN-09 go/no-go (`WORK-QUEUE.yaml:1229`) | All proposals, none decided | B |
| E-015 | E1 | CI history | 200 `Build and test` runs, 2026-10-23 to 2026-11-12 (`gh run list -R dvortsis/glancelot --limit 200 --json ...`; `gh run view <id> --log-failed`). Flakes: `folder_grid` advisory red in 42055560329 (main), 42025057869 and 43327532509; `fs_watch` red in 39909560078 (main `d0c4718`); rcc lock failure on main `7711988`. | See specialist C §2 and "Flake and failure list" | C |
| E-016 | E1 | PR 28 red | Run 43328851635: `provenance_configure` failed identically on both attempts. The substring "not the root of its own" was split by line wrapping. | Test defect, not a product regression | C |
| E-017 | E1 | PR 26 retry | Run 43328658766: `resource_ledger` failed at 37.56 s and passed on retry in 0.26 s | Hidden flake or race | C |
| E-018 | E1 | Process metrics | PR open-to-merge times; review documents on `claude/review-*` refs (27 subjects, 59 rounds); `fresh-review` to `local-gate` status times (70–118 min); hosted run durations (median 43.6 min, p90 70.9); cancelled runs 18 of 68 | See specialist D, D-03 | D |
| E-019 | E1/E2 | Protection and runner exposure | `gh api repos/dvortsis/glancelot/branches/main/protection` (requires `ci-ok` only); `gh api .../actions/permissions` (`allowed_actions: all`); `windows-gate.yml:5-13` (push `gate/**` and dispatch only); `scripts/lead-merge.ps1` | Status checks enforced only by the script | D |
| E-020 | E2 | Requirements traceability | 96 rows of `docs/REQUIREMENTS.md`, each traced to queue rows, verification docs and code (specialist A §3) | V 25, IU 8, P 28, IF 1, PP 9, NP 9, D 16 | A |
| E-021 | E3 | Scope definitions | `docs/REQUIREMENTS.md:3-5` (M0–M6 is the proposed v1); `docs/BUILD-PLAN.md` §1 (first stable boundary: viewer plus culler); `docs/handoff/LEAD-PLAN-2026-10-22.md` §6, §9 | Three different v1 boundaries | A |
| E-022 | E3/E2 | UX audit | `docs/verification/AUDIT-UX-6cc87ee.md` (majors: corrupt versus unsupported, >64 MP, animation on the GUI thread; minors). Code still matches on `15a8fe8`. | Open | A |
| E-023 | E2 | Licensing | `LICENSE` (GPL-3.0-or-later); `THIRD_PARTY_NOTICES.md` (JPEG and PNG only); Qt `qtimageformats` plugins shipped; `assets/brand` (no licence statement) | Gaps | D |
| E-024 | E1 | Repository bloat | `git ls-files docs/verification \| wc -l`: 4,883 files and about 56.5 MB of the 5,542 tracked files | 88% of files | D |
| E-025 | E2 | Docker exposure | `compose.yaml` (loopback bind, hardening); `Dockerfile`; `docs/DOCKER.md` | Weak authentication by design | D |
| E-026 | E2 | Queue drift | `docs/WORK-QUEUE.yaml`: no `id: A1` or `id: B1` rows; D1, D2, B8 and E5 marked `implementing` with no remote branch; `slice_cap` 12 against AGENTS.md "four" | Drift | B, A, D |
| E-027 | E2 | Positive assurances | `settings_file.cpp:100-218`; `file_lock.hpp:20-67`; `src/core/file_operations.cpp:227-305`; `transfer_segment.hpp:1-14`; `viewer_controller.cpp:380-386,1070-1085`; `thumbnail_service.cpp:127-242` | Retain | B, C |
| E-028 | E2 | Opt-in tests | Real Recycle Bin and cross-volume tests gated on environment variables (specialist C, C-08) that neither `build.yml` nor the gate sets | Never run in a gate | C |
| E-029 | E3/E2 | Performance budgets | `docs/PERFORMANCE-STRATEGY.md`; PERF-MEASURE-01 records; fixed limits at `io_scheduler.cpp:188,291`, `decode_cache.hpp:13`, `thumbnail_service.cpp:255`, `worker/main.cpp:50` | No qualifying measurement | C |
| E-030 | E3 | Lost work | Session record of 2026-11-12. B1 round 2: 25 commits on `0324e94` (tip `047771e`), never pushed. D1, D2, B8 and E5 never pushed a branch (no matching remote ref on 2026-12-17). About 41 local worktrees and local gate evidence also deleted. | Unrecoverable from GitHub. Cloud environments unchecked. | Parent |

## Tests run

None locally. Every E1 item comes from logs of earlier GitHub Actions runs. No workflow was triggered, re-run or cancelled during the audit.
