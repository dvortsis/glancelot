# Glancelot: comprehensive application audit, December 17, 2026

Audit GLANCELOT-AUDIT-2026-12-17. Full audit, all 58 areas. Audit only: no application code, test, configuration or repository state was changed. The only files written are the ones in this folder.

Companion files:
- [AUDIT_COVERAGE.csv](AUDIT_COVERAGE.csv)
- [FINDINGS.csv](FINDINGS.csv)
- [EVIDENCE_INDEX.md](EVIDENCE_INDEX.md)
- [REMEDIATION_ROADMAP.md](REMEDIATION_ROADMAP.md)
- [BASELINE.md](BASELINE.md)
- [specialists/](specialists/)

## 1. Executive summary

**Project and stage.** Glancelot is a C++20 / Qt 6.8.3 Quick image viewer and organizer, in active development in Phase 3 of the October 22 lead plan. It has not been released (version 0.1.0). The product is carefully engineered:
- the decoder is isolated in its own process;
- settings writes are transactional;
- deletion is revalidated item by item;
- the interfaces are covered by seven frozen contracts.

The approved M2.1 and M3 workspace priorities are largely delivered with automated evidence. Of the 96 requirement rows, 25 are verified (automated, on Windows and Docker), 8 are implemented but unverified, 28 are partial, and the rest are planned, unplanned or deferred.

**What was audited.** GitHub `main` at `15a8fe8`, all ten open PRs and the review branches. Specialist B also read every branch's diff against `main`. Nothing could be built or run locally, because the Qt install and build directories were lost with the local folder. Runtime evidence is limited to earlier GitHub Actions logs.

**Release readiness was assessed:** the project is **not ready**, as expected for an unfinished build.

**Overall assessment.** The foundation is sound and needs no redesign. Three things stand between the project and a final version, and none of them is a code-architecture problem:

1. **The merge gate is broken.**
   - The authoritative CI gate has never passed.
   - Its runner is offline, and it is hard-wired to the deleted checkout.
   - Seven test suites, including the grid-delete suite, only ever blocked merges through the local gate, which is gone (F-001, F-002).
2. **"Final version" is undefined.**
   - Three documents define v1 differently.
   - The plan holds about 151 points of remaining work, about a third of which is feature-proposal work that no requirement asks for (F-005).
3. **Lost work and process cost.**
   - B1 round 2 and four cloud slices were lost because work in progress was not pushed (F-003).
   - Measured review rounds and one-at-a-time gating dominate cycle time (F-016).

**Top product risks** (34 unique findings: 6 P1, 18 P2, 7 P3, 3 P4; no P0):

| Finding | Severity | Risk |
| --- | --- | --- |
| F-004 | P1 | A crafted image can trigger an out-of-bounds read in the in-process metadata parser. The fix is one line. |
| F-006 | P1 | The B1 file-operation work must be redone against the November 12 contract before B2 can build on it. |
| F-007 | P2 | Copy can truncate a file created after its existence check. |
| F-008 | P2 | Copy and move failures are invisible on `main`. |
| F-025 | P2 | "Open terminal here" may allow command injection through a crafted folder name. |
| F-012 | P2 | High-quality downsampling at fit (VIEW-05, M3) has no packet. |

**Most important decisions.**
- **The user must choose the 1.0 scope.**
  - Recommended: Option B, "viewer and culler" (about 76 points). It is about half of the current plan and needs the least change to approved scope.
  - Fastest credible release: Option A, about 49 points.
- **The user should approve four process changes.**
  - Push every commit.
  - Tier reviews by risk.
  - Batch integration.
  - Have GitHub enforce the review and gate statuses.

## 2. Scope and baseline

- **Revision.** `dvortsis/glancelot` `main` @ `15a8fe838ef0697fc3b33ceaf24c2a9b9508939c`. No push since 2026-11-12 23:27 UTC.
- **Clone.** A read-only scratch clone with all 144 remote branches.
- **Mode.** In-development, unfinished build.
- **Platforms.** Windows 11 (primary), Docker Linux (browser image), native Linux (experimental).
- **Authority.**
  - `AGENTS.md`
  - `docs/REQUIREMENTS.md` (96 rows)
  - `docs/handoff/LEAD-PLAN-2026-10-22.md`
  - `docs/handoff/PHASE3-CYCLE1-2026-11-12.md`
  - `docs/WORK-QUEUE.yaml`
  - `docs/contracts/*`
  - `docs/decisions/*`
- **In-flight PRs.**

  | Track | PRs |
  | --- | --- |
  | A1 | 7, 12 |
  | B1 | 13 → 14 → 16 |
  | Cloud drafts | 24 F3, 25 E6, 26 E1, 27 B9, 28 REL-01 |

  Detail is in BASELINE.md.
- **Lost work (accounted for in the plan).**

  | Lost item | What it was | Redo cost |
  | --- | --- | --- |
  | B1 round 2 | 25 unpushed commits on `0324e94` | About 2 points. Specialist B rebuilt the scope exactly as redo list R1–R10. |
  | D1, D2, B8, E5 | Cloud slices that never pushed a branch | About 12 points, unless their cloud environments still hold the work (decision D-3) |
  | About 41 old local worktrees | Contents unknown | — |
  | Local gate evidence | Not committed | — |
  | Rebuildable state | Qt, build directories, `core.hooksPath` | Rebuild only |
- **Tools.** `git` and `gh`, read-only. Four specialist subagents (Claude Opus 5.5).
- **Limitations.**
  - No local build or test.
  - No physical-hardware evidence.
  - The cloud session contents are inaccessible.
  - The Qt support policy was not checked online.
  - The skill's optional `validate_report.py` does not exist, so structural checks were done by hand (§12).

## 3. Current-state assessment

**Topology (observed).**
- `app/main.cpp` wires the QML context into `ui/Main.qml` (2248 lines). Main keeps invoke, scope routing and the canvas and window commands. Feature components own their commands (EN-07).
- `ViewerController` (2254 lines) holds the decode client and the prefetch client inline, plus tabs, recovery and settings saves. It talks to `glancelot-decoder` through JSON lines capped at 64 KiB and a shared-memory transfer segment.
- `glancelot_core` (navigation, listing, delete planning) is Qt-free.
- `glancelot_platform` holds the I/O scheduler, metadata, the mutation, copy and move services, and display management.
- Persistence:
  - `settings.json` via a locked transaction with `.bak` and `QSaveFile`;
  - window slots in their own state file;
  - recovery checkpoints in the settings file.

**Trust boundaries.**
- Untrusted image bytes are decoded in the worker process, which has no OS sandbox (a documented limit).
- **Metadata (EXIF/TIFF) is parsed in the GUI process** (F-004).
- The Docker image exposes a browser desktop bound to loopback by default (F-028).
- The self-hosted runner executes `gate/**` pushes on the user's desktop (F-015).

**Functionality.**
- Delivered and verified (automated):
  - M2 traversal, viewing and input;
  - the M2.1 folder tree and per-slot persistence;
  - the M3 workspace priorities UX-13..16, UX-18 and FS-02;
  - safe deletion;
  - the RAW embedded preview.
- Partial: UX-17, FS-01 (the paired-file policy waits on B1), META-07, and most M3/M4 items.
- In flight: A1 incremental listing, B1 asset groups, F3, E6a, E1a, B9 and REL-01.
- Unplanned v1 rows: 9, almost all M5 breadth, plus VIEW-05 (F-012).
- Full per-row table: `specialists/A-product-ux-completion.md` §3.

**Documented versus observed.**
- The queue lacks A1 and B1 rows.
- It shows four lost slices as `implementing`.
- AGENTS.md's capacity and paths are stale.
- The README and the capability page lag `main` (F-022).

## 4. Audit coverage summary

| Disposition | Count |
| --- | --- |
| Reviewed, findings recorded | 41 |
| Reviewed, no material findings | 8 |
| Partially reviewed | 9 |
| Blocked / not verified | 0 |
| Not applicable | 0 |
| **Total** | **58** |

"Partially reviewed" means static review only where the area needs runtime or physical evidence: areas 03, 09, 12, 19, 21, 33, 38, 41 and 50. Each row's limitation is stated. The complete 58-row matrix, with owner, applicability, maturity, evidence IDs and finding IDs, is [AUDIT_COVERAGE.csv](AUDIT_COVERAGE.csv).

Owners:

| Specialist | Areas |
| --- | --- |
| A: product, UX, completion | 01, 02, 03, 11–17, 43, 50, 51, 56, 58 |
| B: architecture, data | 04, 05, 06, 08, 09, 21, 27, 28, 30, 42, 45, 46, 47, 49, 52, 53, 54, 57 |
| C: performance, reliability, quality | 10, 18–20, 22–26, 35, 40, 41, 48, 55 |
| D: security, delivery, governance | 07, 29, 31–34, 36–39 |
| Parent | 44, and the synthesis of 58 |

## 5. Consolidated findings

Sorted by severity, then by dependency order. Full fields (recommendation, effort, dependencies, acceptance criteria) are in [FINDINGS.csv](FINDINGS.csv). The specialist IDs map as shown.

| ID | Sev | Type | Title | Area | Specialist IDs | Disposition |
| --- | --- | --- | --- | --- | --- | --- |
| F-001 | P1 | Blocker | No working authoritative merge gate: the CI gate never passed, and its runner and checkout are gone | 31 | D-01 | Fix now |
| F-002 | P1 | Validation gap | Seven whole suites, including `folder_grid`, never block a merge in hosted CI | 10 | C-01 | Before dependency |
| F-003 | P1 | Design risk | In-flight work lived only in unpushed local and cloud state, and was lost | 26 | B-03, C-06, D-06 | Fix now |
| F-004 | P1 | Security | Metadata parser bounds check overflows, so a crafted image can cause an out-of-bounds read in the GUI process | 07 | D-04, C-09 | Fix now |
| F-005 | P1 | Blocker | "Final version" undefined; about 50 points of unrequired work; 9 v1 rows unplanned | 58 | A-08, A-07, A-04 | Decision required |
| F-006 | P1 | Planned | B1 does not meet the November 12 contract; its round-2 fixes were lost | 06 | B-02 | Before B2 |
| F-007 | P2 | Defect | Copy truncates a late-created target, follows dangling links, truncates on name exhaustion | 06 | B-01, B-05 | With the B1 redo |
| F-008 | P2 | Defect | Copy and move failures invisible on `main`; a kept source is reported as success | 16 | A-01 | With the B1 redo |
| F-009 | P2 | Design risk | Clipboard model can move a stale, invisible cut set | 13 | A-02 | Decision, then fix |
| F-010 | P2 | Defect | A1 anchor lands 397 rows off under a filter; anchor test flakes | 14 | A-09, C-04 (part) | Before PR 7 merges |
| F-011 | P2 | Planned | UX-audit majors still on `main`; their fix packet D1 was lost | 51 | A-10 | Before release |
| F-012 | P2 | Unexpected gap | VIEW-05 high-quality downsampling has no packet; fit view aliases | 51 | A-03 | Before release |
| F-013 | P2 | Design risk | `ViewerController` keeps absorbing logic; cycle grants exceeded | 28 | B-04 | Before D1 |
| F-014 | P2 | Blocker | Dependency route, XMP preservation level and Qt line undecided | 53 | B-07, D-07 (Qt) | Decision before C1 |
| F-015 | P2 | Design risk | Review and gate statuses, `gate/**` pushes and action pinning enforced only by a script or by convention | 31 | D-02, D-05, D-07 (pinning) | Before dependency |
| F-016 | P2 | Optimization | Review rounds and serial gating dominate cycle time | 31 | D-03 | Decision (process) |
| F-017 | P2 | Validation gap | Retry-once hides flakes (`resource_ledger`); flakes cluster in files with fixed waits | 10 | C-02, C-04 | Before release |
| F-018 | P2 | Unexpected gap | CI failures cannot be triaged: no QTest detail or artifacts | 35 | C-07 | Before dependency |
| F-019 | P2 | Validation gap | Performance budgets unmeasured; baselines lost | 18 | C-05 | Before release |
| F-020 | P2 | Validation gap | Opt-in real-trash and cross-volume tests run in no gate | 10 | C-08 | Before release |
| F-021 | P2 | Validation gap | No milestone exit records | 43 | A-05 | Before release |
| F-023 | P2 | Unexpected gap | Notices omit shipped codecs; artwork licence unstated | 39 | D-08 | Before distribution |
| F-024 | P2 | Validation gap | Accessibility gates (AT, text scale) unmet | 12 | A-12 | Before release |
| F-025 | P2 | Security | "Open terminal here" passes a path inside a PowerShell command string escaped for ASCII quotes only | 07 | parent (raised by B) | Fix now |
| F-022 | P3 | Defect (docs) | Queue, AGENTS.md, README and capability page contradict the code | 32 | A-06, B-06, D-10, D-11 | Fix now |
| F-026 | P3 | Defect | REL-01 (PR 28) red from a test defect; packaging at skeleton stage | 34 | C-03, D-14 | Before PR 28 merges |
| F-027 | P3 | Optimization | Raw verification logs are 88% of the tracked files | 32 | D-12 | Adopt for new evidence |
| F-028 | P3 | Security | Docker desktop has weak authentication by design; relies on loopback | 07 | D-09 | Accept or document |
| F-029 | P3 | Validation gap | i18n is pseudo-locale only; hard-coded formats | 17 | A-11 | Decision |
| F-030 | P3 | Validation gap | v1 format promise ahead of the fixture tests | 51 | A-13 | Before release |
| F-031 | P3 | Unexpected gap | Thin diagnostics: no log categories, local log or crash dump | 35 | C-10 | Before release |
| F-032 | P4 | Planned | B8 attack surfaces need security acceptance criteria | 07 | D-13 | Planned |
| F-033 | P4 | Optimization | Dense one-line style in core state code | 27 | B-09 | Defer |
| F-034 | P4 | Optional | Checkpoints rewrite `settings.json` and `.bak` about every 500 ms | 30 | B-10 | Defer; measure |

**Rating changes made by the parent.**
- **F-004 raised from P2 to P1.** Untrusted image files are this product's primary input. The parser runs in the GUI process, outside the worker isolation the architecture relies on. Any folder of downloaded images exposes it. The fix is trivial. Confidence is high on the defect, and the impact (crash, possible memory read) is unreproduced.
- **F-025 added by the parent.** Specialist B handed it to D, and D's report did not cover it.
  - The PowerShell path is confirmed in code (E2). Its exploitability rests on PowerShell treating typographic quotes as quote characters (E4).
  - The `wt.exe` path is probably safe: the folder is a single argument, and Windows Terminal splits commands only on a `;` argument boundary. That is E4.
  - Rated P2: it needs a crafted folder name plus a user action.

## 6. Detailed conclusions by area

These are short. Each specialist report has the full per-area rows and evidence.

- **Product and requirements (01, 02, 43, 51, 56, 58).**
  - The requirements are approved and detailed, but v1 is defined three ways (F-005).
  - Traceability exists only through the queue, with no milestone records (F-021), and several `done` rows carry unmet acceptance clauses (F-022).
  - The 96-row traceability table is in specialist A §3.
- **Competition (03).** Ratings, picks, XMP and compare are table stakes for cullers. High-quality fit resampling is table stakes for viewers. This supports Option B and F-012. E4: no external research.
- **UX, accessibility, consistency, defaults and user control (11–16).**
  - Delete and confirmation design are above the norm.
  - Transfer feedback (F-008) and clipboard semantics (F-009) are the gaps.
  - Accessibility evidence is automated only (F-024).
- **i18n (17).** Pseudo-locale and RTL only (F-029).
- **Architecture, stack, protocols, algorithms and data access (04, 05, 08, 09, 21).** Sound.
  - Qt is the only dependency.
  - The IPC is bounded.
  - Listing and grouping are O(n log n) with hash indexes.
  - The only structural risk is the controller hot spot (F-013).
- **Data integrity and configuration (06, 30).**
  - The settings, recovery and deletion layers are mature.
  - The copy path has a check-then-truncate defect (F-007).
  - B1 is safe but incomplete (F-006).
- **Security and supply chain (07, 29, 39).** F-004, F-025, F-015, F-028, F-014 and F-023. Also confirmed:
  - offline, with no network modules linked;
  - the map handoff (PR 24) opens only http(s) URLs, and only when the user asks;
  - no `pull_request` trigger can reach the self-hosted runner;
  - secret scanning is on.
- **Testing, history and temporary implementations (10, 48, 55).**
  - The portfolio is strong.
  - The gating design leaves seven suites advisory (F-002).
  - Retries hide flakes (F-017), and logs can't be triaged (F-018).
  - The opt-in data-safety tests never run (F-020).
  - There are no TODO or FIXME markers. 239 legacy `qWait` calls are concentrated in the flaky files.
- **Performance, scalability, resources and caching (18–22).** Well instrumented and bounded by fixed constants, but unmeasured against budgets (F-019). E1 (PR 26) unifies the budgets.
- **Storage, edge cases, fault tolerance and backup (23–26).**
  - Temporary files and full-volume handling are good.
  - The decoder deadline and crash recovery are good.
  - Fuzzing is absent (F-004).
  - Backup of development state failed (F-003).
- **Governance, docs, operations and cost (31, 32, 37, 38).** F-001, F-015, F-016, F-022 and F-027. Hosted CI costs nothing. Latency is the cost.
- **Portability, packaging and migrations (33, 34, 36).**
  - Windows is primary, and Docker builds.
  - No Linux viewer suite runs in CI (F-002).
  - Packaging is at skeleton stage (F-026).
  - Settings schema 1 refuses newer schemas, and no migration exists yet.
- **Diagnostics (35).** F-018, F-031.
- **Release and end-to-end (40, 41).**
  - Not ready. The physical runbooks have not been run.
  - `viewer_acceptance` and `recovery_process` exercise the real executable.
- **Debt, drift, dead code, legacy, refactoring and premature optimization (42, 45–47, 49, 57).**
  - No dead files.
  - No premature abstraction.
  - Qt 6.8.3's patch status needs a recorded posture (F-014).
  - Consolidate the collision namers (inside F-007).
- **Feasibility and rework (53, 54).**
  - The first third-party dependency route is unproven (F-014).
  - The rework risk is the controller (F-013) and unpushed work (F-003).

## 7. Cross-domain synthesis

**Common root causes.**
1. *Machine-local state treated as durable* caused F-001, F-003, F-019 (raw baselines) and the lost gate evidence: the checkout path, the gate lock, unpushed commits, and evidence kept only on the PC.

   The remedy is one principle: whatever matters lives on GitHub, and any machine can be rebuilt from it.
2. *Enforcement by convention and script, not by the platform* explains F-015 and F-002, and part of F-016.
3. *Scope growth through planning documents* explains F-005: feature proposals became packets without requirement rows.

**Contradictions resolved.**
- **Process speed versus quality.**
  - Specialist D proposes lighter review for docs and fix diffs. Code PRs keep a fresh independent review and the full gate, so the user's priority "UX and performance first" and the quality bar are preserved.
  - D's optional idea to relax re-gating on drift is *not* recommended. Batching (an existing rule) gives most of the gain without weakening the gate.
- **The B1 redo versus F-007.** Both touch `copy_move_service.cpp`. The roadmap lands the F-007 fix once, either first in the Wave 1 PR or folded into B1 R3, to avoid a double edit.
- **Restarting at 12 slices** (the November 12 decision) versus gate capacity. With one serial gate, 12 slices outrun merge capacity. The roadmap proposes 4–6 slots, scaled to measured gate throughput. The 12-slice cap stays the ceiling the user approved.
- **Option B versus approved scope.** BUILD-PLAN §1 already draws the first-stable boundary near Option B, so Option B mostly reconciles the documents rather than cutting commitments. It still moves M5 rows, so the user must approve it.

**Risks of the proposed changes.**
- Extracting the decode client (F-013a) before D1 adds about one packet of delay to the decode chain, but removes duplicated work in D1, D5 and D6.
- B2-slim defers undo. The Recycle Bin remains the recovery path, which is the norm for viewers.

**Retain unchanged.**
- the out-of-process decoder with generation fencing;
- the seven frozen contracts;
- EN-05's source list and EN-07's per-component commands;
- the settings transaction, file lock and backup;
- deletion revalidation;
- B1's file-only-by-default confirmations;
- the honest capability page;
- the perf trace;
- the Docker compose hardening.

## 8. Prioritized remediation and development roadmap

The full plan, with acceptance criteria per wave, is in [REMEDIATION_ROADMAP.md](REMEDIATION_ROADMAP.md).

| Wave | Content | Points | Gate to next |
| --- | --- | --- | --- |
| 0. Decisions and environment | User decisions D-1..D-4. Rebuild the checkout. Make the gate path-independent and green on `main` (F-001). Fix the CI gating (F-002, F-017, F-018, F-020). Rulesets (F-015). Bookkeeping (F-022) | lead work | `main` gated green; `folder_grid` blocking |
| 1. Safety fixes | F-004 (with a metadata fuzz target), F-025, F-007 | 2 | Tests fail before and pass after |
| 2. Land survivors | PR 7 plus the R3-B1 fix, then PR 12. The B1 redo R1–R10 plus F-008. PRs 24–28 reviewed and batched (PR 28 test fix, PR 26 flake check, PR 27 tab extraction decision) | about 9 | No open pre-pause PR |
| 3. Restart lost foundations | `decode_client` extraction, then D1a and D1b (fixes F-011), then D2. E1b. F-014 decisions plus a dependency-route experiment | about 12 | Decode tiers and UX majors gated |
| 4. Complete 1.0 scope (Option B) | A2 → rating badge, A7a; **B2-slim → C1 → C2** (critical path); C3, D4; VIEW-05 packet (F-012), D3; B8a/b, E4, E6b, E5-req, META-01, clipboard fix (F-009), B3-FOLLOWUPS | about 40 | Every 1.0 row has a packet merged or a recorded deferral |
| 5. Harden and qualify | F4 soak and fuzz, performance qualification (F-019), F5 runbooks (user-run, F-024), F6 packaging and notices (F-023, F-026), F-030, F-031, milestone records (F-021), F7 retest, then release 1.0.0 on user approval | about 11 | Release gate (§9) |

**Totals.**

| Option | Total | Includes |
| --- | --- | --- |
| A | about 49 points | Waves 1–3 + 5, plus the Wave 4 work that Option A keeps |
| B | about 76 points | Waves 1–5 |
| C | about 101 points | Waves 1–5 plus about 25 more points in Wave 4 |
| Current plan | about 151 points | — |

**Critical path (Option B).** gate → B1 redo → B2-slim → C1 → C2 → hardening → 1.0. The decode chain (`decode_client` → D1 → D2 → D4) and the resource chain (E1 → C3) run in parallel.

No dates are given. The cycle time measured before the pause (4–13 hours from PR to merge on active days, 70–118 minutes of gate wait per PR) is evidence of the process changes' value, not a schedule.

## 9. Requirements and release gates

| Gate | Status |
| --- | --- |
| Authoritative gate green on the release commit | **Fail.** The gate has never passed, and the runner is offline (F-001). |
| All functional suites blocking | **Fail** (F-002) |
| Requirement rows in scope verified or deferred | **Fail.** 25 of 96 verified, and the scope is undecided (F-005, F-021) |
| No open P1 or P2 in scope | **Fail.** 6 P1 and 18 P2 open. |
| Soak (30 min) and fuzz clean (SYS-02, SYS-05) | Not tested. F4 is planned and fuzzing is not built. |
| Performance budgets measured (PERF-01, PERF-02, PERF-04) | Not tested (F-019) |
| Physical display, ICC and AT runbooks (UX-10, UX-11, COLOR-01, MONITOR-VERIFY-01) | Not tested. User-run. |
| Clean install, upgrade and uninstall (SYS-04) | Not tested. Packaging is a skeleton (F-026). |
| Notices and licences complete | **Fail** (F-023) |
| Offline, no telemetry (SYS-01) | Pass on static review. No network modules are linked, and the map handoff opens only on request. Not tested at runtime. |
| Viewing never writes sources (SYS-06) | Pass on static review. The mutation paths are explicit. F-007 is a mutation-path defect, not a viewing write. |

The per-row requirement status is in specialist A §3.

## 10. Verification record

- **Local.** No build, test or benchmark ran. Qt and the build directories do not exist on this machine.
- **GitHub, read-only.** These calls were made:
  - `gh pr list`, `gh pr view` and `gh pr checks` for PRs 7, 12, 13, 14, 16 and 24–28;
  - `gh run list` for 200 `Build and test` runs and the `windows-gate.yml` history;
  - `gh run view --log-failed` for the cited run IDs;
  - `gh api` for runners, branch protection and Actions permissions.

  Exact IDs are in the [EVIDENCE_INDEX.md](EVIDENCE_INDEX.md).
- **Observed failures.**
  - PR 28: `provenance_configure` failed identically on both attempts (a test defect).
  - PR 12: `guard` red (stacking artefact).
  - PR 26: `resource_ledger` passed only on retry.
  - `folder_grid`: advisory red 3 times, once on `main`.
  - `fs_watch`: red once on `main`.
  - An rcc file-lock build failure once on `main`.
  - `windows-gate.yml`: 2 runs, both failed (October 22).
- **Parent re-verification of consequential claims (E2, read at `15a8fe8`).**

  | Claim | Location |
  | --- | --- |
  | Seven suites advisory | `build.yml:67-70` with `TestLabels.cmake:120-130` |
  | Parser overflow | `metadata_parser.cpp:49-50,149-152` |
  | Copy check-then-truncate and exhaustion | `copy_move_service.cpp:66-97,927-928` |
  | B1 plan short of the contract (F-006) | `0324e94:src/app/copy_move_service.cpp:605-660` |
  | Terminal launch string | `platform_integration.cpp:57-65` |
  | Bilinear, no mipmaps | `image_canvas.cpp:135-137` |
  | Transfer results unconsumed | `copy_move_service.hpp:84-85`, grep |
  | Runner offline, gate path hard-coded | runners API, `windows-gate.yml:81` |

- **Not verified.**
  - Any runtime behaviour.
  - The B1 redo list beyond static reading.
  - The PowerShell quote-character behaviour (E4).
  - The Qt 6.8 patch policy (E4).
  - Contents of the cloud environments (E5).

## 11. Outstanding decisions and residual risks

| # | Decision or risk | Owner | Needed evidence | Impact of delay | Recommendation |
| --- | --- | --- | --- | --- | --- |
| 1 | 1.0 scope (F-005) | **User** | This report, specialist A §5 | Everything downstream is unsized | **Decided December 17, 2026: Option B** ([`docs/decisions/2026-12-17-v1-scope.md`](../../decisions/2026-12-17-v1-scope.md)) |
| 2 | Process: push rule, review tiers, batching, GitHub-enforced statuses, 4–6 slots (F-003, F-015, F-016) | **User** | D-03 metrics | The same losses and latency recur | Approve all four. Keep code review and the gate unchanged. |
| 3 | Check the D1, D2, B8 and E5 cloud sessions for unpushed work | **User** (in the app) | — | Up to about 12 points of redo | Check before Wave 3 |
| 4 | Clipboard key bindings and the stale-cut rule (F-009) | User (product) | — | Wave 4 rework | Mark cut items, and confirm a stale cut |
| 5 | English-only 1.0 (F-029) | User | — | Scope of E6b | Yes, with QLocale formats |
| 6 | Artwork licence (F-023) | User | — | Blocks distribution | State it before 1.0 |
| 7 | DEP-16 route, DEP-01 XMP level, Qt posture (F-014) | Lead | Route experiment | Blocks C1 on the critical path | Decide in Wave 2 |
| 8 | B9's controller grant breach (F-013b) | Lead | — | Debt grows | Accept B9 with a follow-up extraction |
| 9 | Docker LAN exposure (F-028) | User | — | Low | Document. Keep the loopback default. |
| 10 | Residual: no OS sandbox for the decoder | Accepted limit (LEAD-PLAN §8) | — | — | Keep. Consider moving metadata parsing into the worker after F-004. |

## 12. Final independent review and conclusion

**Reviewers.**
- Four specialist subagents (A, B, C, D) ran independently from a shared baseline packet. The parent consolidated their reports and performed area 44.
- All reviewers are Claude Opus 5.5 instances, so their independence is procedural, not across model families.
- The parent personally re-verified every P1 code claim (F-001, F-002, F-004, and F-006's three core points at `0324e94`: cancel checked only in the first plan loop, asset keying only for `Asset && File`, single-item `completeBaseName` naming), and the P2 code claims listed in §10, against source at the pinned SHAs.
- No reciprocal review round between specialists was run. The parent's re-verification of the consequential claims stood in for it, and no material contradiction between specialists needed a follow-up round.

**Cross-checks and deduplication.**
- 47 specialist findings (A 13, B 10, C 10, D 14) were reduced to 34 unique findings:
  - three specialists found the same push-cadence root cause (F-003);
  - D-07's Qt portion joined F-014, and its pinning portion joined F-015;
  - four docs-drift findings merged into F-022;
  - B-05 folded into F-007's remedy.
  - B-08 (critical path and sequencing) is not a separate finding; it became the roadmap's critical path (§8).
- The parent added one finding (F-025) that fell between owners.

**Structural checks**, done by hand because the skill ships no validator script:
- `AUDIT_COVERAGE.csv` has exactly 58 data rows, with IDs 01–58 unique and in order.
- Every finding ID cited in the coverage file exists in `FINDINGS.csv`, and every finding is cited by at least one area.
- 34 unique finding IDs.
- The disposition totals reconcile to 58.

**Coverage gaps.** All runtime, physical and cloud-environment evidence, as stated per area.

**Remaining critical and high items.** No P0. Six P1: F-001, F-002, F-003, F-004, F-005 and F-006.

**Status.**

| Item | Status |
| --- | --- |
| Audit | **Complete** (full, 58 of 58 dispositions; 9 areas partially reviewed with stated limits) |
| Evidence confidence | High for static and CI-history conclusions. Low or none for runtime and physical behaviour. |
| Project state | In development, about a quarter of the requirement rows verified |
| Release | **Not ready** |
| Remediation | **Recommended only.** Nothing authorized or implemented. |

**Next recommended action.** The user makes decisions D-1 to D-3. Then the lead executes Wave 0: rebuild the checkout, make the gate path-independent, and record the first green CI gate on `main`.

No application code, tests, configuration, branches, PRs, statuses or CI runs were changed by this audit. The only writes are the files in `audit-report-2026-12-17/` and a scratch clone in the session's temporary directory.
