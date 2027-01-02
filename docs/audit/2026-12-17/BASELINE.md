# Audit baseline and shared context packet

Audit ID: GLANCELOT-AUDIT-2026-12-17. Parent: the Glancelot lead session (Claude Opus 5.5). Mode: audit only, read-only.

## Project and revision

- Repository: `dvortsis/glancelot` (public). Default branch `main` at `15a8fe838ef0697fc3b33ceaf24c2a9b9508939c` (merge of PR 22, 2026-11-12 16:22 MST). No push to the repository since 2026-11-12 23:27 UTC.
- Read-only clone with every remote branch fetched: a read-only local clone (scratch folder, not kept). Clean, no local changes. Use `git -C <clone> show <ref>:<path>` and `git -C <clone> diff <a> <b>` to read open-PR branches without checking them out.
- Stack: C++20, Qt 6.8.3 Quick, GPU canvas, out-of-process decode worker; Windows and Linux; Docker browser image (`Dockerfile`, `compose.yaml`). Source size outside `docs/verification`: about 41.5k lines of .cpp, 5.8k .hpp, 9.5k QML, 3.5k Python, 0.9k PowerShell. 5,542 tracked files, most of them raw verification logs under `docs/verification/`.
- Execution mode: **In-development / unfinished build** (Phase 3 of `docs/handoff/LEAD-PLAN-2026-10-22.md`). No release has been made: version `0.1.0` in root `CMakeLists.txt`, and no tags.

## Authority (read these first)

- `AGENTS.md`: operating model, merge gate, engineering rules.
- `docs/REQUIREMENTS.md`: 96 requirement rows, approved. M0–M6 (with M2.1) form the proposed v1; E1–E3 are expansion milestones.
- `docs/handoff/LEAD-PLAN-2026-10-22.md`: approved plan. Tracks A–F, sections 6–9 give the packets, dependencies and the F001–F080 inventory.
- `docs/handoff/PHASE3-CYCLE1-2026-11-12.md`: the current cycle and the file ownership of the nine in-flight slices.
- `docs/WORK-QUEUE.yaml`: 99 task rows, of which 82 are done, 10 implementing, 5 ready and 2 integration.
- `docs/contracts/*` (seven frozen contracts), `docs/decisions/*`, `docs/FEATURE-OPPORTUNITIES.md`, `docs/PERFORMANCE-STRATEGY.md`, `docs/SUPPORTED-CAPABILITIES.md`, `docs/DEP-DECISIONS.md`, `docs/*-FEASIBILITY.md`, `docs/RELEASING.md`, `docs/TESTING.md`, `BUILDING.md`, `docs/CI-GATE-RUNNER.md`.

## In-flight work that survived (on GitHub)

| PR | Branch @ head | State | Size | Checks | Review status |
| --- | --- | --- | --- | --- | --- |
| 7 | `claude/a1-perf-enum` @ `5018b8f` | open | +3237 −207, 17 files | ci-ok green | A1-REVIEW-R3 (`claude/review-a1` @ `9b8ec0f`): CHANGES REQUIRED. R3-B1 is blocking: under a text or kind filter, `ui/PhotoGrid.qml` `onModelReset` restores the anchor through `Qt.callLater`, so the first frame lands 397 rows off. R3-I1: an anchor test fails 1 run in 4. R3-I2: the selection count lags by one batch. Also needs main merged in (conflicts with EN-07). |
| 12 | `claude/a1-load-more` @ `7258906`, stacked on PR 7 | draft | +3639 −215, 35 files | guard red | The red guard is the known `lead-grant` artefact of the stacking. Needs a fresh review after PR 7. Only 10 of its 28 mutation tests were rerun. |
| 13 | `claude/b1-asset-group` @ `e0e76ca` | open | +1133, 5 files | green | B1-REVIEW (`claude/review-b1` @ `e1a4859`): approved with I-1..I-4, P-1, L-1..L-4 to fix |
| 14 | `claude/b1-asset-services` @ `8650d78`, stacked on 13 | open | +1033 −34, 10 files | green | Same review |
| 16 | `claude/b1-asset-ui` @ `0324e94`, stacked on 14 | open | +3093 −17, 35 files | green | Same review |
| 24 | `claude/f3-gps-handoff` @ `3373fd4` | draft | +1326, 13 files | green | Not reviewed |
| 25 | `claude/e6-contrast` @ `ed6eb4e` | draft | +1190 −10, 23 files | green | Not reviewed |
| 26 | `claude/e1-resource-ledger` @ `5ff64cf` | draft | +1345 −7, 8 files | green | Not reviewed |
| 27 | `claude/b9-restore-ui` @ `ec46f01` | draft | +1378 −1, 13 files | green | Not reviewed |
| 28 | `claude/rel-01-provenance` @ `b4298cd` | draft | +1188 −6, 22 files | **viewer job red** | Not reviewed |

Other unmerged branches without a PR: `claude/contracts-draft-a`, `claude/contracts-draft-b` (Oct 22, superseded by PR 5), `claude/en-02-cloud-proof` (Oct 23), `claude/gracious-turing-3ksbsy` (Nov 5, Conventional Commits draft, superseded by PR 19), `claude/project-roadmap-status-2vri7j` (Nov 5, superseded slot rule). Review documents are on `claude/review-*` branches; they are never merged.

## Work lost when the local folder was deleted (after 2026-11-12)

- **B1 round 2**: 25 local commits on top of `0324e94` (tip `047771e`), never pushed. They contained: main merged in (the `Main.qml` conflict, with the clipboard handlers moved from TransferHud into TransferFlow per EN-07), I-1 partial-read test, I-2 cancel in the second loop and a single read of the destination, I-3 group keying of Derived files with their sidecar, I-4 removal of `qWait(1000)`, P-1 clearing the clipboard only when it still holds the request's paths, and L-3 the own-folder duplicate rule. All of it must be redone from `0324e94` using B1-REVIEW and `docs/contracts/ASSET-GROUP.md` (merged in PR 22).
- **Cloud slices D1, D2, B8 and E5** never pushed a branch. Their output is unknown, and may still sit unpushed in their cloud environments.
- Local-only items: about 41 old worktrees (unknown unpushed content), uncommitted gate evidence, an uncommitted `README.md` edit, `.tools/Qt` and all build directories, and the `core.hooksPath` setting.

## Environment facts that limit verification

- **No local build or test is possible.** Qt and the build directories are gone. Do not build, install packages, or run `ctest`. Reproduced evidence (E1) comes only from GitHub Actions logs: `gh run list -R dvortsis/glancelot`, `gh run view <id> --log-failed`, `gh pr checks <n>`.
- **The authoritative gate is broken.** The self-hosted runner `MONDOSHAWAN-glancelot-gate` is offline (stopped at the pause), and `.github/workflows/windows-gate.yml:81` sets `MAIN_CHECKOUT: C:\src\Github\Glancelot`, the deleted checkout. `scripts/gate-lock.ps1`, `scripts/build-slot.ps1` and AGENTS.md assume that path and its shared git directory.
- `main` CI (`Build and test`) was green on `15a8fe8`.
- Physical hardware qualification (displays, GPU, NVDA/Orca) is user-run through RUNBOOKs; headless results are not physical evidence.

## Rules for specialists

- Read-only. Do not change the clone, push, comment on PRs, post statuses or merge. Use `gh` for reading only.
- No nested agents. Write your report only to `audit-report-2026-12-17/specialists/<letter>-<name>.md` in the local checkout (committed later under `docs/audit/2026-12-17/specialists/`).
- Evidence classes E1–E5, finding types, severities P0–P4 and dispositions follow the audit skill's `references/evidence-and-findings.md`. Catalog rows are in `.../references/audit-catalog.md`.
- Distinguish planned work (in LEAD-PLAN or the queue) from unexpected defects. Do not report an unbuilt planned packet as a defect.
- Scale depth to risk. Spend depth on: data safety in file mutations (delete, copy, move, rename, B1/B2), correctness of the in-flight PRs, release gates, and the critical path to v1. Be brief on low-risk areas.
- No secrets or personal data in reports. Cite repo-relative paths with line numbers and commit SHAs.
