# Remediation and development roadmap: shortest path to Glancelot 1.0

> Amended on December 21, 2026 by [the current roadmap](../2026-12-21/REMEDIATION_ROADMAP.md).

Audit GLANCELOT-AUDIT-2026-12-17, baseline `main` @ `15a8fe8`. This roadmap replaces the November 12 Phase 3 plan. That plan's plan-mode file no longer exists; its content was in LEAD-PLAN §6 and PHASE3-CYCLE1, which stay authoritative for packet scopes. Nothing here has been started. Each wave lists its gate to the next.

Effort uses relative points (S=1, M=2, L=3, XL=5), not dates. The points come from specialist A's scope model and include redoing lost work.

## Decision gate 0: user decisions (D-1 and D-2 decided; D-3 and D-4 open)

| # | Decision | Recommendation | Finding |
| --- | --- | --- | --- |
| D-1 | What "1.0" contains | **Decided December 17, 2026: Option B, "viewer and culler 1.0"** (about 76 points): M0–M4 plus the M5 items already built. F-only packets and M5 breadth move to 1.x. The rows moved and the packets kept are listed in [`docs/decisions/2026-12-17-v1-scope.md`](../../decisions/2026-12-17-v1-scope.md). | F-005 |
| D-2 | Process changes | Push after every commit. Tier reviews by risk. Batch 2–4 packets per gate. Have GitHub enforce `fresh-review` and `local-gate`. Size slots to merge throughput (start at 4–6, not 12). **Decided December 17, 2026: "Resume, new rules"** ([`docs/decisions/2026-12-17-resume-rules.md`](../../decisions/2026-12-17-resume-rules.md)). | F-003, F-015, F-016 |
| D-3 | Check the cloud environments | Open the D1, D2, B8 and E5 cloud sessions in the app and push any work they still hold. Each one recovered saves 2–5 points. | F-003 |
| D-4 | Smaller product calls | Default clipboard keys and the stale-cut rule (F-009). English-only 1.0 or not (F-029). The artwork licence (F-023). Docker LAN exposure posture (F-028). | — |

D-1 is recorded in [`docs/decisions/2026-12-17-v1-scope.md`](../../decisions/2026-12-17-v1-scope.md) with the REQUIREMENTS phase amendments. Options A and C, and the alternative wave sizes for them, are kept below for the record only.

## Wave 0: restore the environment and the gate (lead and user; blocks everything)

1. **Recreate the local checkout at `C:\src\Github\Glancelot`.** That folder now holds `.cache\` and this report, so `git clone` into it will fail. Run `git init`, add `origin`, fetch, and check out `main` in place, or clone elsewhere and move it. Then re-install Qt 6.8.3 into `.tools/Qt` per BUILDING.md, and set `git config core.hooksPath scripts/hooks`.
2. **F-001.** Make `windows-gate.yml` path-independent (`actions/checkout` into the runner workspace, and a lock path that doesn't depend on the checkout). Restart the runner with `C:\actions-runner-glancelot\run.cmd`, and record **one green gate on `main`**. This is the first time the CI gate passes.
3. **Commit the CI fixes in the same lead PR:**
   - F-002: split functional assertions from timing assertions so the seven suites block;
   - F-018: upload QTest results;
   - F-017: mark a pass that needed a retry with a visible warning;
   - F-020: set the opt-in real-trash and cross-volume variables in the gate.
4. **F-015.** Add GitHub rulesets: required `fresh-review` and `local-gate` statuses, `gate/**` restricted to the owner, actions pinned by SHA.
5. **F-022.** One bookkeeping PR:
   - add A1 and B1 queue rows;
   - set D1, D2, B8 and E5 to `ready` (unless D-3 recovered them);
   - sync AGENTS.md (slice cap, no machine paths, the new push rule);
   - refresh the README and the capability page.

**Exit.** `main` passes the authoritative gate. A deliberately broken `folder_grid` assertion turns `ci-ok` red. The rulesets are live.

## Wave 1: safety fixes on `main` (one small PR, 2 points; parallel with Wave 2 reviews)

| Item | Fix | Acceptance |
| --- | --- | --- |
| F-004 | `metadata_parser.cpp`: overflow-safe `canRead`, 64-bit `count*typeSize`. Bring a minimal libFuzzer and UBSan metadata target forward from F4 | New tests fail before the fix and pass after. A 10-minute fuzz run without a crash |
| F-025 | `platform_integration.cpp`: start the terminal with a working directory and no path in the command | Names containing `’`, `;`, `$` or spaces run nothing else |
| F-007 | Non-Overwrite copies open with `NewOnly`. Exhaustion returns empty. Links count as occupied | Tests for a dangling link, a late-created target, and an exhausted name search |

F-007 touches `copy_move_service.cpp`, which B1 also edits. Land it first and merge it into the B1 redo, or fold it into R3 if the B1 redo starts first. Don't do both.

## Wave 2: land the work that survived (about 9 points)

Integration order: batch two to four PRs per gate.

1. **PR 7 (A1).** Merge `main` in. Fix R3-B1: restore on `onModelReset` immediately (F-010). Fix the R3-I1 race. Fresh re-review limited to the fix diff, then gate.
2. **PR 12 (A1 load-more).** Re-review after PR 7 merges, and remove its `lead-grant` label. Gate it in a batch with item 1 if both are ready.
3. **B1 redo (PRs 13 → 14 → 16)** on `0324e94`, in this order:
   - R1: merge `main`, and move cut, copy and paste into `TransferFlow`.
   - R2 and R3 together: read the destination once, check cancel in every loop, use the volume's case rule, key by group membership, and skip the whole asset when its destination changes.
   - R4: copy into the source's own folder.
   - R5–R9: I-1, I-4, P-1, P-3, P-5.
   - R10: CMake lines, which needs a lead grant.
   - F-008: surface failures, and report a kept source as a warning.
   - The shared numbered-name helper (F-007, B-05).

   Then a fresh re-review of `0324e94..tip`, and land the stack as one batch. The full list is in `specialists/B-architecture-data.md`, "B1: what must still change".
4. **Cloud drafts, reviewed and batched:**
   - PR 24 (F3): record its parser edit as granted or not.
   - PR 25 (E6 part 1).
   - PR 26 (E1a): investigate the `resource_ledger` retry first (F-017).
   - PR 27 (B9): accept it with a follow-up to extract the tab list (F-013b), or extract first.
   - PR 28 (REL-01): normalise whitespace in `provenance_configure` (F-026).

**Exit.** No open PR from before the pause. The queue shows A1, B1, E1a, E6a, F3, B9 and REL-01 done, each with gate evidence.

## Wave 3: restart the lost foundations (about 12 points; starts with Wave 2)

- **F-013a, `decode_client` extraction (M).** One worker-session class for decode and prefetch, with no behaviour change. This comes first, because D1 builds on it.
- **D1 (XL): DECODE-TIER, PERF-DECODE, F033.**
  - PR a: tiers, labels, the cache key, and no stale replacement.
  - PR b: the three UX-audit majors (F-011).
- **D2 (M): capability model.** After D1a.
- **E1b (L): IoScheduler, OS and cgroup limits, and pressure.** After PR 26.
- **F-014 decisions (lead):** DEP-16 route, DEP-01 XMP preservation level, and the Qt posture. Then one libjpeg-turbo route experiment (S). These must be settled before C1 starts.

## Wave 4: complete the 1.0 scope (Option B, about 40 points; run concurrently, file ownership per cycle doc)

| Track | Packets, in dependency order | Points |
| --- | --- | --- |
| Browse | A2 (META-ROLES core) → rating badge (slice of A4); A7a hidden-items toggle | 5 |
| Data safety → culling (critical path) | **B2-slim** (journal and restart reconciliation only; the undo UI and operation center move to 1.1) → **C1** XMP engine → **C2** ratings, picks, labels, next-unreviewed | 11 |
| Compare and colour | C3 2-up/4-up compare (needs E1) → D4 per-monitor ICC on the main canvas (needs D2) | 8 |
| View quality | **New VIEW-05/07 packet** (F-012): mipmapped or area/Lanczos minification at fit using the D1 fit tier, plus the nearest/bicubic upscale switch. Then D3 PERF-RENDER and device loss | 5 |
| System and workspace | B8a single instance and associations; B8b tool slots (META-10, with F-032 criteria); E4 recovery UX; E6 part 2; E5-req (IN-01 IME and layouts, IN-06 conflict view); META-01 full inspector; clipboard fix (F-009); B3-FOLLOWUPS | 13 |

**Option A** drops E1b, B2-slim, C1, C2, C3, D4, B8b, META-01 and the rating badge (about 27 points; E1b leaves Wave 3 because only C3 needs it). **Option C** adds D6, D7, the codec packets, the high-precision TIFF path, VIEW-06, COLOR-03, UX-09, UX-07 ambient, Base64, PERF-02 and the full B2 (about 25 points).

## Wave 5: release hardening and qualification (about 11 points; start F4 early)

1. **F4 (L): soak and fuzz.** The metadata target already exists from Wave 1. Add IPC and settings fuzz targets, ASan and UBSan Linux builds, and the 30-minute soak with no-source-write hashes.
2. **F-019 (M): performance qualification.** Run the R1 measurement set on the PC once D1 and E1 land, and commit summaries, not raw logs (F-027).
3. **F5 (L): matrix scripts and runbooks.** The user then runs the physical runbooks: MONITOR-VERIFY-01, CANVAS-UI, DECODE-01, D3 frame pacing, NVDA/Orca and text scale (F-024).
4. **F6 (L): release packaging.** Windows installer plus a portable zip, checksums and a changelog, notices generated from the shipped plugins (F-023), the artwork licence, and CONTRIBUTING and SECURITY files.
5. **Other release items:**
   - F-031: logging categories and a local crash dump (S);
   - F-030: per-format fixture tests (S);
   - F-029: QLocale formats (S).
6. **F-021: milestone records.** M2.1 and M3 can be written now, during Wave 0 or 1; M4 to M6 at their exits.
7. **F7 (M): final UX retest.** The five workflows, keyboard-only, large text and remote.
8. **Release.** The user approves `1.0.0`. The lead bumps `CMakeLists.txt`, tags it, and builds it with REL-01 provenance.

**Release gate (all must pass):**
- the authoritative gate is green on the release commit;
- no open P1 or P2 finding within the 1.0 scope;
- every 1.0 requirement row is verified, or its deferral is recorded;
- soak and fuzz are clean;
- the physical runbooks are recorded;
- the clean-machine install, upgrade and uninstall runbook passes;
- notices are complete.

## Critical path (Option B)

```
Wave 0 gate ─┬─ B1 redo ─ B2-slim ─ C1 ─ C2 ───────────────┐
             ├─ PR 7 ─ PR 12 ─ A2 ─ rating badge ──────────┤
             ├─ decode_client ─ D1a ─ D1b ─ D2 ─ D4 ───────┼─ F4/F5/F6 ─ F7 ─ 1.0
             │                    └─ VIEW-05 ─ D3 ──────────┤
             └─ PR 26 ─ E1b ─ C3 ───────────────────────────┘
F-014 decisions ─ C1 (must be settled before C1 starts)
```

The longest chain is B1 → B2-slim → C1 → C2. Start B2-slim the day B1 merges, and settle F-014 during Wave 2 so C1 never waits.

## Capacity rules for this plan (proposal, D-2)

- **Slots.** Run 4–6 implementation slots. The single serial gate (about 35 minutes plus Docker) caps merges. With batching, 2–4 packets share one gate run. Raise the slot count only if gate throughput keeps up.
- **Reviews.**
  - Code PRs get one fresh review.
  - A re-review covers the fix diff only, and the same reviewer may confirm mechanical fixes.
  - Docs-only and bookkeeping PRs get at most one round. The lead applies non-blocking text notes.
- **Pushes.** Every commit is pushed, and a slice opens its draft PR on the first push. A row is `implementing` only when a remote branch exists. Before any pause, the lead checks for unpushed commits.
- **Evidence.** Commit summaries and QTest XML only. Raw logs go to CI artifacts.

## Retain unchanged

The rest of the architecture can stay as it is (positive assurances in the final report §7):
- the out-of-process decoder with generation fencing;
- the seven frozen contracts;
- EN-05 and EN-07;
- the settings transaction, file lock and backup;
- deletion revalidation;
- B1's file-only-by-default confirmation design;
- the honest capability page.
