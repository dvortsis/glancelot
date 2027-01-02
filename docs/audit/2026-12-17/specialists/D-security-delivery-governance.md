# Specialist D: security, delivery and governance

Audit GLANCELOT-AUDIT-2026-12-17. Specialist D (security, delivery and governance). Static and read-only.

## 1. Baseline, mode and scope

- **Baseline:** `main` at `15a8fe8`. Open PR branches were read with `git show` and `git diff`. GitHub metadata was read with `gh` read calls on 2026-12-17.
- **Execution mode:** in development, Phase 3 cycle 1. No release and no tags; the version is 0.1.0.
- **Assigned IDs:**
  - 07 Security and privacy
  - 29 Supply chain
  - 31 Workflow and governance
  - 32 Documentation
  - 33 Portability
  - 34 Packaging
  - 36 Updates and migrations
  - 37 Operations
  - 38 Cost
  - 39 Licensing
- **Inspected:**
  - `AGENTS.md`
  - `.github/workflows/build.yml`, `.github/workflows/windows-gate.yml`
  - `scripts/lead-merge.ps1`, `scripts/ci/pr_guard.py`, `scripts/gate-lock.ps1`, `scripts/lock-common.ps1`, `scripts/build.ps1` (packaging)
  - `Dockerfile`, `compose.yaml`, `docker/start.py`, `docs/DOCKER.md`
  - `src/worker/main.cpp`, `src/app/metadata_parser.cpp`, `src/app/raw_preview.cpp` (bounds only), the IPC validation in `src/app/thumbnail_service.cpp` and `src/app/viewer_controller.cpp`, and `src/app/transfer_segment.hpp`
  - Settings load and import (`src/app/settings_file.cpp`, `src/app/settings_policy.cpp`)
  - The diff of PR 24 (GPS handoff), and the failing CI log of PR 28
  - `LICENSE`, `THIRD_PARTY_NOTICES.md`, `docs/DEP-DECISIONS.md`, `docs/RELEASING.md`, `README.md`, `docs/SUPPORTED-CAPABILITIES.md`, `docs/CI-GATE-RUNNER.md`
  - `docs/WORK-QUEUE.yaml`, read at six points in history
- **GitHub reads:**
  - The PR list, with open, merge and close times
  - 315 workflow runs, from 2026-10-17 to 2026-11-12
  - Commit statuses on the heads of merged PRs
  - Branch protection, Actions permissions, the fork-PR approval policy and the runner list
  - Review documents on 50 `claude/review-*` refs plus those on `main`
- **Excluded:**
  - No build, test or fuzz run (environment limit).
  - Qt advisories were not checked online, so external support status is E4.
  - The cost of cloud sessions is E5.
  - The reasons for the user's pauses are not recorded in the repository (E5).

Commands, all read-only:

- `gh pr list --state all --json ...`
- `gh run list --limit 1000 --json ...`
- `gh run view <id> --json jobs` and `--log-failed`
- `gh api repos/dvortsis/glancelot/{branches/main/protection, actions/permissions, actions/permissions/workflow, actions/permissions/fork-pr-contributor-approval, actions/runners, commits/<sha>/statuses}`
- `git count-objects -vH`, `git ls-files`, `git log --first-parent`
- `git show <rev>:docs/WORK-QUEUE.yaml`, parsed with PyYAML

## 2. Summary

- **Governance (31) is the main lever on speed, but the user's pauses cost more time than the process did.** Of the 22 calendar days from Oct 22 to Nov 12, work ran on six: Oct 22–24, Nov 4–5 and Nov 12. The rest were pauses the user decided.
  - **Throughput on active days.** `done` rose from 51 to 63 (+12) over Oct 22–24, and from 63 to 82 (+19) over Nov 4–5. Most of the second jump is integration rows that turned done after their gates, not new implementation.
  - **Merges.** Under the PR regime, four packet PRs merged (3, 5, 9, 18) and fourteen lead PRs. Nothing reached `done` from Nov 6 to Dec 17.
  - **Review rounds.** Since the Oct 22 plan, 27 subjects were reviewed, with 59 rounds in total (mean 2.2). Thirteen subjects (48%) needed 3 or more rounds. PR 22, a 31-line docs-only contract clarification, took 3. The governance tooling itself (merge protections, lead scripts, PR 19, PR 22) took 13 rounds.
  - **Gate wait.** From `fresh-review` to `local-gate` took 70–118 minutes per merged code PR (measured). PRs merged one at a time on Nov 5, because each merge invalidated the other gated heads.
- **The authoritative CI gate has never passed (D-01).** `lead-windows-gate` has run twice, by manual dispatch on Oct 22, and failed both times. Every merge was gated by the local tester. The runner is offline and its checkout path has been deleted. A cloud-led lead today has no gate at all.
- **The controls that matter are soft (D-02).** Branch protection requires only `ci-ok`. `fresh-review` and `local-gate` are enforced only by `scripts/lead-merge.ps1`.
- **Security (07): one material potential defect (D-04).** The EXIF/TIFF parser runs in the GUI process and checks bounds with `int` arithmetic that can overflow. A crafted image could probably crash the viewer: E2 reasoning, not reproduced.
  - **Positive assurances:**
    - out-of-process decode with validated IPC
    - no network modules linked (SYS-01)
    - GPS handoff only on request, limited to http and https
    - a hardened Docker compose file
    - fork-PR approval for all external contributors
    - secret scanning with push protection
- **Supply chain and licensing (29, 39):**
  - GPL-3.0-or-later with dynamically linked LGPL Qt is coherent.
  - The notices are stale: they list JPEG/PNG only, but WebP, TIFF and TGA (libwebp, libtiff) are shipped.
  - Brand-artwork licensing is still open while the repository is already public.
  - Qt 6.8.3 is probably out of open-source patch support by now (E4).
  - Actions and the base image are pinned by tag only.
- **Delivery (33–38):**
  - Packaging is a portable ZIP plus Docker, consistent with SYS-04's "M1 skeleton".
  - There is no installer, no Linux native package, no signing and no checksums. Those are planned for M6.
  - REL-01 (PR 28) is red on Windows: its `vendored_release` case fails.
- **Documentation (32):**
  - 4,883 of the 5,542 tracked files, about 56.5 MB, are raw verification logs, against about 3.4 MB of source.
  - `README.md` and `SUPPORTED-CAPABILITIES.md` were last checked on Oct 22.
  - AGENTS.md contradicts the queue's slice cap, and hard-codes the deleted checkout path and a LAN service address in a public repository.

## 3. Coverage by audit area

| ID | Applicability | Maturity | Disposition | Evidence | Findings |
| --- | --- | --- | --- | --- | --- |
| 07 Security and privacy | Applicable: local viewer that parses untrusted files, Docker browser desktop, public repo with self-hosted runner | Design and code partly built; B8 single-instance IPC and META-10 tool slots not built | Reviewed, findings recorded (static only; no fuzzing, no runtime) | E2 | D-04, D-05, D-09, D-13; positive assurances in section 5 |
| 29 Supply chain | Applicable | Qt only third-party lib; CI actions; Docker apt and aqt | Reviewed, findings recorded | E2 for pinning; E4 for Qt support | D-07, D-08 |
| 31 Workflow and governance | Applicable, main lever on speed | Mature, heavy | Reviewed, findings recorded | E1 (GitHub metadata), E2 | D-01, D-02, D-03, D-06, D-10 |
| 32 Documentation | Applicable | Extensive, partly stale | Reviewed, findings recorded | E2 | D-10, D-11, D-12 |
| 33 Portability | Applicable: Windows 11, Linux Docker, Linux native experimental | Windows primary; Linux native experimental | Partially reviewed. Hardware and physical evidence are user-run (RUNBOOK); A and C own the test evidence | E3 | None new; see SUPPORTED-CAPABILITIES staleness (D-11) |
| 34 Packaging | Applicable | Portable ZIP and Docker; installer planned M6 | Reviewed, findings recorded | E2 | D-08 (notices), D-14 |
| 36 Updates and migrations | Applicable | Settings schema 1, newer schema refused; no migration code yet; no auto-update (by rule) | Reviewed, no material findings at this maturity | E2 | Note in section 5; REL-01 in D-14 |
| 37 Operations | Applicable to the dev operation (runner, locks, sessions) and Docker | Docker has a healthcheck and graceful stop | Reviewed, findings recorded | E2, E1 | D-01, D-06 |
| 38 Cost | Applicable | Hosted CI free (public repo); runner is the user's PC; cloud sessions unmeasured | Partially reviewed (cloud cost E5) | E1 for CI minutes | D-03 (latency is the cost) |
| 39 Licensing | Applicable | GPL-3.0-or-later and LGPL Qt; OFL fonts; artwork unresolved | Reviewed, findings recorded. Not legal advice; qualified review advised before distribution | E2, E3 | D-08, D-12 |

## 4. Findings

### D-01: The authoritative CI gate has never passed and cannot run today

- **Primary audit ID / related IDs:** 31; related 37 and 33.
- **Type / severity / confidence / evidence class:** Blocker / P1 / high / E1 (GitHub run history and runner API) and E2.
- **Affected requirements, components, platforms and implementation maturity:** The AGENTS.md "Gate" rule, `operating_model` in the queue ("CI lead-windows-gate decides done"), `.github/workflows/windows-gate.yml` and `docs/CI-GATE-RUNNER.md`. Windows.
- **Observed condition:**
  - **Run history.** `windows-gate` has run twice, both by `workflow_dispatch` on 2026-10-22 (runs 39870526245 and 39874250713). Both times `lead-windows-gate (authoritative)` failed in "Full gates under the machine gate lock", after about 29–30 minutes. The hosted advisory job passed both times, in about 27 minutes.
  - **No other runs.** No `gate/**` push has ever triggered it.
  - **What gated the merges.** Every merge gate (PRs 3, 5, 9, 18 and 19) used a `local-gate` status from the local tester, for example "Windows 52/52 (2048 s), Docker 51/51" on PR 5.
  - **Runner offline.** `MONDOSHAWAN-glancelot-gate` reports `offline`.
  - **Checkout deleted.** `windows-gate.yml:81` sets `MAIN_CHECKOUT: C:\src\Github\Glancelot`, which has been deleted.
  - **Lock tied to the checkout.** The gate lock lives in that checkout's git common dir (`scripts/lock-common.ps1:10-13`, `AGENTS.md:54`).
- **Expected condition and source of expectation:** AGENTS.md:16 says the CI job decides done "when the lead is in the cloud or the tester is unavailable". That path should be proven before work depends on it.
- **Evidence references and reproduction steps:**
  - `gh run list -R dvortsis/glancelot --workflow windows-gate.yml`
  - `gh run view 39874250713 --json jobs`
  - `gh api repos/dvortsis/glancelot/actions/runners`
  - `gh api repos/.../commits/<head>/statuses` for PRs 3, 5, 9, 18 and 19
- **Impact, likelihood/exposure and preconditions:**
  - No code PR can satisfy the merge gate until the local checkout, Qt, the tester and the lock are rebuilt, or the CI gate is fixed.
  - The documented fallback for a cloud lead has never worked, so the plan's statement that the gate "decides done" is aspirational.
  - Certain to block any resume.
- **Root cause or suspected cause:**
  - The gate depends on one machine, an interactive session, a hard-coded path and a lock in a git common dir.
  - The two failures were never triaged in the repository (suspected budget-test timing; unverified, E4).
- **Simplest recommended remedy:** proposal; the user approves.
  1. Make the gate path-independent:
     - Let the job check out with `actions/checkout` into the runner `_work` directory, instead of adding a worktree of `MAIN_CHECKOUT`.
     - Take the lock from a fixed machine path such as `%ProgramData%\glancelot\gate-lock`, or from an environment variable set on the runner, instead of a git common dir.
     - Drop `MAIN_CHECKOUT`.
  2. Run one `workflow_dispatch` on `main` and record it as the first passing CI gate.
  3. Until that passes, make the documents say "local tester gate only".
- **Alternatives and tradeoffs:** Re-clone exactly to `C:\src\Github\Glancelot`. That is fastest, but keeps the fragility.
- **Dependencies, migration/compatibility risks, relative effort:** Needs Qt reinstalled on the PC (`.tools/Qt`). Effort S.
- **Acceptance criteria and verification procedure:**
  - A `windows-gate` run on a clean clone at any path passes Windows and Docker.
  - A second concurrent local `build.ps1 -Test` waits on the same lock.
- **Recommended disposition:** fix before dependency, as the first resume step.
- **Limitations / open questions:** The root cause of the Oct 22 failures was not read. The logs may have expired.

### D-02: The merge gate's quality controls are enforced only by a local script

- **Primary audit ID / related IDs:** 31; related 07.
- **Type / severity / confidence / evidence class:** Design risk / P2 / high / E1 (API) and E2.
- **Affected requirements, components, platforms and implementation maturity:** Branch protection on `main`, `scripts/lead-merge.ps1` and the AGENTS.md merge rules.
- **Observed condition:**
  - **Branch protection.**
    - Required status check: `ci-ok` only.
    - `enforce_admins` is true.
    - `required_approving_review_count` is 0.
    - `strict` is false.
    - No rulesets.
  - **Statuses.** `fresh-review` and `local-gate` are commit statuses that any token with write access can post.
  - **Where the gate lives.** The independent-review and full-gate conditions, the "main has no code the head lacks" check and the lead-only file check all live only in `scripts/lead-merge.ps1:45-73`.
  - **Bypass.** Merging through the GitHub UI or `gh pr merge` bypasses all of them. `allow_auto_merge` is on.
- **Expected condition and source of expectation:** AGENTS.md:57-79 presents these conditions as the merge gate. Every cloud session holds a write-capable token.
- **Evidence references:** `gh api repos/dvortsis/glancelot/branches/main/protection` and `gh api repos/dvortsis/glancelot/rulesets` (returns `[]`).
- **Impact, likelihood/exposure and preconditions:**
  - A session that does not follow AGENTS.md, or a mistaken manual merge, can land unreviewed or ungated code.
  - Only `ci-ok` would stop it, and the hosted `ci-ok` treats budget tests as advisory.
  - Likelihood is low with a disciplined lead, and higher with many parallel sessions (the cap is now 12).
- **Root cause:** The statuses were added as conventions; the November 4 decision chose script enforcement.
- **Simplest recommended remedy:** proposal; the user approves.
  - Add `fresh-review` and `local-gate` as required contexts for `main`, or in a ruleset with a docs-only bypass handled by a path-filtered ruleset.
  - Keep `lead-merge.ps1` for the drift check, which GitHub cannot express.
  - This keeps review and gate exactly as strict, but makes them hard to bypass.
- **Alternatives and tradeoffs:**
  - Required contexts would block docs-only and bookkeeping PRs, which have no `local-gate`. Either the lead posts a `local-gate` "not applicable" status, which is cheap, or a ruleset is used.
  - A GitHub merge queue would serialize and gate automatically, but needs a runner that works (D-01).
- **Dependencies, effort:** Effort XS–S. Depends on the docs-only convention.
- **Acceptance criteria:** `gh pr merge` on a code PR without `local-gate` is refused by GitHub.
- **Recommended disposition:** decision required.
- **Limitations:** Remote settings were read through the API. The token's scopes were not tested by attempting a write (correctly so).

### D-03: Review rounds and serial gating dominate the cycle time of active work

- **Primary audit ID / related IDs:** 31; related 38.
- **Type / severity / confidence / evidence class:** Optimization / P2 / medium / E1 (GitHub metadata, review documents).
- **Affected components:** Review process, integration batching, `build.yml` concurrency.
- **Observed condition (measured):**
  - **Activity.** On `main`, first-parent commits fell on Oct 22–24, Nov 4–5 and Nov 12 only. Oct 25 to Nov 3, Nov 6–11 and Nov 13 to Dec 17 had none. The process costs below exclude those pauses.
  - **Queue throughput.** Counted as `done` over `tasks`:

    | Snapshot | `done` / tasks |
    | --- | --- |
    | Oct 22 17:00 | 51 / 56 |
    | Oct 25 | 63 / 85 |
    | Nov 6 | 82 / 91 |
    | Nov 13 | 82 / 99 |

    In the Oct 20 and Oct 22 00:00 snapshots, the queue on `main` did not parse as YAML. That was before `guard` checked it; it is fixed now.
  - **PR durations, open to merge:**
    - packet PRs: 3 took 13.3 h, 5 took 6.7 h, 9 took 8.5 h and 18 took 4.4 h;
    - lead PRs: median about 0.5 h;
    - PR 7 (A1) has been open since Nov 5, through 3 review rounds, and is still CHANGES REQUIRED;
    - B1 (13, 14 and 16) has been open since Nov 5. Its round-2 fixes were lost.
  - **Review rounds since Oct 22.** 27 subjects took 59 rounds:

    | Rounds | Subjects |
    | --- | --- |
    | 5 | STACK-CONFIRM |
    | 4 | PR 19 |
    | 3 | A1, B3, EN-03, EN-08, EN-09, LEAD-SCRIPTS, MERGE-PROTECTIONS, PHASE2-CONTRACTS, PR 22, F015, F040 |
    | 2 | PR 21, EN-04, COPY-SAFETY-01 |
    | 1 | the other 11 subjects |

    - PR 22 changed 31 lines of docs and took 3 rounds (R1 and R2 "CHANGES REQUIRED" for text accuracy).
    - Process and tooling PRs alone took 13 rounds.
  - **Gate wait.** From `fresh-review` to `local-gate` on a merged head:

    | PR | Wait |
    | --- | --- |
    | 3 | 80 min |
    | 5 | 118 min |
    | 9 | 98 min |
    | 18 | 73 min |
    | 19 | 70 min |

    The Windows gate itself took 2048 s, about 34 min, on PR 5, plus the Docker build.
  - **Serial merging.** PRs 3, 5, 9, 18 and 19 merged one at a time on Nov 5. The `lead/integrate-<n>` batching rule (AGENTS.md:85) was not used. The "main holds no code the head lacks" rule therefore forced a regate after every merge.
  - **Hosted CI.**
    - A PR `Build and test` run took a median of 43.6 min (p90 70.9).
    - 18 of 68 PR runs since Nov 4 (26%) were cancelled by new pushes (`cancel-in-progress`).
    - Since Nov 4, PR runs used about 2,274 run-minutes in total. That costs nothing on a public repo, so the cost is latency.
- **Expected condition:** Independent review and a full gate are kept (user decisions), but their cost scales with risk.
- **Impact:** On active days a code packet needs about 4–13 h from PR to merge, and many need 3 review rounds. With 12 slices, the serial gate (about 1–2 h each) caps merges at roughly 6–10 a day, before any review round trips.
- **Root cause:** Several causes:
  - One review tier for every change. Docs-only contract text gets the same fresh Opus review.
  - Integration is not batched.
  - The drift rule forces a regate after every merge.
  - Fixes go back to a fresh implementer and then a fresh reviewer each round.
- **Simplest recommended remedy:** proposals; the user approves. None of them weakens independent review of code or the gate.
  1. **Tier the review by risk.**
     - *Docs-only or bookkeeping PRs:* one review round at most. A reviewer's non-blocking text comments are applied by the lead without re-review.
     - *Code PRs:* unchanged.
     - *A re-review after a round of fixes:* limited to the fix diff, with the same reviewer allowed to confirm when the fixes are mechanical. AGENTS.md:9 now requires a new fresh reviewer each round.
  2. **Use the existing batching rule.** Batch 2–4 approved packets per `lead/integrate-<n>` and gate once, as AGENTS.md:85 already says. This removes the regate cascade.
  3. **Let the drift rule ignore non-overlapping changes** for a re-gate when the hosted `viewer` job is green on the merge result. This is a decision, because it trades certainty for speed; option 2 is preferred.
  4. **Make the hosted job enforce the budget tests**, or move them to the self-hosted gate only, so a red hosted run is meaningful. Optional.
- **Dependencies, effort:** Items 1 and 2 are documentation and practice changes (XS). Item 3 needs a `lead-merge.ps1` change (S).
- **Acceptance criteria:** Measure the same metrics over the next cycle: median rounds per code packet ≤2, docs PRs ≤1 round, and one gate per batch.
- **Recommended disposition:** decision required (process).
- **Limitations:**
  - Round counts come from review document names on review refs and `main`. A few rounds may have been folded into one document.
  - Wall-clock includes waiting for the lead, which this audit cannot separate out.

### D-04: The in-process EXIF/TIFF parser's bounds check can overflow (potential out-of-bounds read)

- **Primary audit ID / related IDs:** 07; related SYS-02, and C (reliability), B (architecture).
- **Type / severity / confidence / evidence class:** Security/privacy risk (memory safety, denial of service) / P2 / medium / E2 (static reasoning; not reproduced, no build possible).
- **Affected requirements, components, platforms and implementation maturity:** SYS-02 ("Robust resource and parser boundaries", M1–M6). `src/app/metadata_parser.cpp`, all platforms, merged code.
- **Observed condition:**
  - **The check.** `TiffReader::canRead(int offset, int len)` returns `offset >= 0 && len >= 0 && offset + len <= size` (`metadata_parser.cpp:49-50`).
  - **Where the offsets come from.**
    - Offsets are taken from the file as `quint32` and cast to `int`: `firstIfd` (`:400-402`), the next-IFD pointer (`:374-378`), and `valueOffset = static_cast<int>(tiff.u32(entryOffset + 8))` (`:147-150`).
    - `totalBytes = count * typeSize` wraps in `quint32` (`:147`).
  - **Chain 1.** A TIFF payload (JPEG APP1 "Exif", `:571-575`) whose first IFD offset is close to `INT_MAX`, for example `0x7FFFFFFF`, reaches `canRead(ifdOffset, 2)` (`:122`).
    - `offset + len` then overflows a signed `int`. That is undefined behaviour, and in practice it wraps to a negative value, so `<= size` is true.
    - `tiff.u16(ifdOffset)` then reads `data + 0x7FFFFFFF`.
  - **Chain 2.** An ASCII tag with `count` = 0x200 and `valueOffset` = 0x7FFFFF00 passes `canRead(valueOffset, 0x200)` the same way. `string()` then reads up to 4,096 bytes from that address (`:84-94`).
  - **Where it runs.** The parser runs in the GUI process on a `QtConcurrent` thread (`src/app/viewer_controller.cpp:325-328`), not in the decoder worker.
  - **Contrast.** `raw_preview.cpp:22-23` uses `qint64` for the same check and runs in the worker.
  - **No fuzz target yet.** None exists. The fuzz work is planned as F4 at the end of the plan (`LEAD-PLAN-2026-10-22.md:195,267`).
- **Expected condition:** Parser bounds that cannot overflow, a fuzz corpus (SYS-02), and parsing of untrusted metadata in the worker. DEP-01 (`docs/DEP-DECISIONS.md:15`) already proposes worker-side XMP.
- **Evidence references:**
  - `metadata_parser.cpp:44-52, 120-150, 374-402, 550-575`
  - `viewer_controller.cpp:325-328`
  - Reproduction (not run): a JPEG with an APP1 Exif payload `II*\0` followed by the IFD offset `FF FF FF 7F`. Open it with the metadata panel visible.
- **Impact, likelihood/exposure and preconditions:**
  - A crafted or corrupt photo crashes the whole viewer, with an access violation reading far outside a buffer of at most 256 KiB.
  - Unsaved session state is subject to recovery behaviour, which C and B cover.
  - Turning an out-of-bounds read into data disclosure is unlikely, because the offset is about 2 GiB away. The dominant impact is a crash (DoS).
  - Exposure: any folder of downloaded images.
  - Severity P2, because this is a local viewer with no privilege boundary crossing. It would be P1 if a crash corrupted settings or recovery files (cross-check with C).
- **Root cause:** `int` arithmetic on file-controlled offsets.
- **Simplest recommended remedy:**
  - Write the check as `offset >= 0 && len >= 0 && len <= size - offset`, or use `qint64` throughout as `raw_preview.cpp` does.
  - Treat `count * typeSize` in 64 bits.
  - Add unit tests with the offsets `0x7FFFFFFF` and `0x7FFFFF00`.
  - Bring forward the F4 metadata fuzz target (libFuzzer on Linux) ahead of other F4 work, because it is small.
- **Alternatives and tradeoffs:** Move metadata parsing into `glancelot-decoder`. That gives crash isolation for every future parser (XMP, IPTC), at the cost of an IPC round trip. Record it as a design decision (B).
- **Dependencies, effort:** Effort XS for the arithmetic, S for the tests, M for moving the parser.
- **Acceptance criteria:**
  - The new tests fail before the fix and pass after it.
  - A UBSan build of `metadata_tests` is clean.
  - A fuzz run of at least 10 minutes produces no crash.
- **Recommended disposition:** fix now; it is small and on the parser boundary.
- **Limitations:** Not executed. An optimizing compiler could in theory fold the check differently, because signed overflow is undefined. The conclusion holds: the check is not reliable.

### D-05: The self-hosted gate runner executes any `gate/**` push on the user's desktop session

- **Primary audit ID / related IDs:** 07; related 31 and 37.
- **Type / severity / confidence / evidence class:** Security/privacy risk / P3 / high / E1 (API) and E2.
- **Observed condition:**
  - **Positive.**
    - `build.yml` uses only hosted runners.
    - `windows-gate.yml` triggers only on `push` to `gate/**` and on `workflow_dispatch` (`:5-13`).
    - The fork-PR approval policy is `all_external_contributors`.
    - `pr_guard.py` lints that no pull-request workflow can reach a self-hosted runner. The workflow file says this is only a backstop.
  - **Residual.**
    - Any holder of write access, which includes every cloud session's token, can push `gate/x`, and that branch runs its own `scripts/build.ps1`.
    - The runner runs as the user, logged in interactively (`docs/CI-GATE-RUNNER.md:42-47`, `-RunLevel Limited`), on the user's main PC alongside Docker and the LAN memory server.
    - `allowed_actions: all` and `sha_pinning_required: false`. `actions/upload-artifact@v4` runs on that machine, pinned by tag.
- **Expected condition:** Only the lead pushes `gate/*` (AGENTS.md:16). Today that is a convention.
- **Impact:** A compromised or misbehaving session could run arbitrary code as the user. That needs a write token, so likelihood is low.
- **Simplest recommended remedy:** proposal.
  - Add a ruleset that restricts creation of `gate/**` refs to the owner.
  - Pin the actions used on the runner by full SHA.
  - Keep the runner stopped when no gate is expected, as now.
- **Alternatives:** Run the runner under a dedicated local user account with no access to the user's profile. That is stronger, but GPU and interactive-session tests may need the desktop session (documented reason).
- **Effort:** XS–S.
- **Acceptance criteria:** A push to `gate/test` by a non-owner token is rejected.
- **Recommended disposition:** before dependency, when the runner is next enabled.

### D-06: Unpushed local and cloud work is a single point of failure

- **Primary audit ID / related IDs:** 31 and 37.
- **Type / severity / confidence / evidence class:** Design risk / P1 / high / E3 (BASELINE.md lost-work list) and E2 (no rule found).
- **Observed condition:** These were lost when the local folder was deleted:
  - 25 local commits of B1 round 2 (tip `047771e`), never pushed;
  - four cloud slices (D1, D2, B8 and E5), which never pushed a branch;
  - about 41 worktrees, uncommitted gate evidence, and the `core.hooksPath` setting.

  Neither AGENTS.md nor the pre-handoff checklist requires pushing work in progress. "Push once per round of fixes" (AGENTS.md:87) discourages intermediate pushes, to save CI.
- **Expected condition:** Work survives the loss of any single machine or session.
- **Impact:** A full review round of data-safety fixes (B1) and four slices must be redone. That is days of active capacity.
- **Root cause:** The CI cost of each push (cancel-and-restart) discouraged pushing, and local branches were treated as the working store.
- **Simplest recommended remedy:** proposal.
  - Push the branch at every commit, or at least at the end of every work session. Remove the push-once rule, or scope it to "do not push while your own CI run matters".
  - To avoid CI churn, run PR CI only on `ready_for_review` and on pushes to non-draft PRs, or label-gate the heavy `viewer` job.
  - Cloud sessions push their branch with their first commit. They already open a draft PR with the first push (AGENTS.md:12), but four never did.
- **Alternatives:** Back up `.worktrees` nightly. That is more fragile than pushing.
- **Effort:** XS (a rule) or S (a CI trigger change).
- **Acceptance criteria:** Every live session has a remote branch whose tip is no more than one commit behind its local tip.
- **Recommended disposition:** fix now, as a process rule before resume.

### D-07: Supply-chain inputs pinned by tag only; Qt 6.8.3 support status unverified

- **Primary audit ID / related IDs:** 29; related 07.
- **Type / severity / confidence / evidence class:** Design risk / P3 (P2 for Qt before release) / medium / E2 for pinning, E4 for Qt support.
- **Observed condition:**
  - **Actions.** `actions/checkout@v4`, `jurplel/install-qt-action@v4`, `actions/cache@v4`, `actions/setup-python@v5` and `actions/upload-artifact@v4` are pinned by tag. `jurplel/install-qt-action@v4` is a third-party action.
  - **Docker base.** `FROM ubuntu:24.04` uses a tag, not a digest, and the apt packages are unpinned (`Dockerfile:2,4,25,27`).
  - **Python tools.** `aqtinstall==3.3.0` and `pyyaml==6.0.2` are pinned by version, without hashes.
  - **Qt archives.** Qt comes from the Qt mirrors via aqt, whose integrity is checked only against same-origin metadata.
  - **No SBOM of our own.** Qt's SBOMs are copied, per `THIRD_PARTY_NOTICES.md`. Whether the aqt archives include `sbom/` is not verified (E4).
  - **Dependabot.** Dependabot security updates are disabled. There are no dependency manifests, so the impact is limited.
  - **Qt 6.8.3** (released in 2025) is fixed by the Qt-ABI rule (`DEP-DECISIONS.md:37`). DEP-DECISIONS notes that vcpkg already carries 6.11.2 and that kimageformats stops supporting Qt 6.8 at v6.24.0 (`:120`). Open-source patch releases for 6.8 have probably ended (E4; not verified online).
  - **Bundled parsers.** qtimageformats 6.8.3 bundles libwebp 1.5.0 and libtiff 4.7.0 (`DEP-DECISIONS.md:129`), which parse untrusted files in the worker.
- **Expected condition:** Reproducible build inputs and notices (SYS-04), and a dependency with an open High advisory blocks release (DEP rule 8).
- **Impact:** Build drift between gates (apt updates), a third-party action running with a read token, and image-handler CVEs in an unpatched Qt with no watch in place.
- **Simplest recommended remedy:**
  - Pin actions by SHA, with a comment naming the tag.
  - Pin the Docker base by digest, refreshed deliberately.
  - Record the Qt advisory feed in DEP-DECISIONS and make a Qt upgrade decision (6.8.3 to a supported LTS) before M6.
  - Optionally enable Dependabot for `github-actions`.
- **Effort:** S. A Qt upgrade is M–L, and is a decision.
- **Recommended disposition:** pinning before release. Qt version: decision required before M6.

### D-08: THIRD_PARTY_NOTICES is stale on shipped codecs and artwork licensing is unresolved in a public repo

- **Primary audit ID / related IDs:** 39 and 34.
- **Type / severity / confidence / evidence class:** Unexpected gap / P2 (before distribution) / high / E2.
- **Observed condition:**
  - **Formats.** `THIRD_PARTY_NOTICES.md` says the "viewer decode allowlist remains JPEG/PNG" and names libjpeg-turbo, libpng and zlib. The README and Dockerfile (`:37-38`) ship and require the WebP, TIFF and TGA plugins, which include libwebp and libtiff. RAW previews are also decoded.
  - **Artwork.** The notice says that "public-release licensing of brand artwork remains a release prerequisite". The repository is already public with the artwork in `assets/brand`.
  - **Viewer licence.** GPL-3.0-or-later with dynamically linked LGPL-3 Qt is compatible, as is the OFL-1.1 Geist font, which is properly attributed.
  - **Qt Shader Tools.** Its licence (possibly GPL-only) is not stated. It is a build tool, compatible with the GPL app either way (E4).
- **Expected condition:** SYS-04 requires accurate notices, and distribution needs the codec licences listed.
- **Impact:** A notices gap at the first external distribution. The artwork is already redistributed publicly without a stated licence, which is a decision for the user (owner-supplied assets).
- **Simplest recommended remedy:**
  - Update the notices to name qtimageformats with libwebp and libtiff, and the RAW preview path.
  - Have the user state a licence for the brand assets, or exclude them from the public tree.
  - Get a qualified review before the first binary release.
- **Effort:** XS for the notices; the artwork is a user decision.
- **Recommended disposition:** before release. The artwork question needs a user decision now.
- **Limitations:** This is not legal advice.

### D-09: Docker browser desktop: weak authentication by design, exposure guarded by defaults

- **Primary audit ID / related IDs:** 07 and 34.
- **Type / severity / confidence / evidence class:** Security/privacy risk (accepted, documented) / P3 / high / E2.
- **Observed condition:**
  - **Hardening.**
    - `compose.yaml` binds to `127.0.0.1` by default.
    - The photos volume is mounted read-only.
    - `cap_drop: ALL` and `no-new-privileges` are set.
    - The VNC password comes from a secret file.
    - Raw VNC listens only on loopback inside the container.
  - **Weak authentication.** Authentication is 8-character VncAuth (DES challenge-response) over plain HTTP and WebSocket. websockify has no TLS and no Origin check.
  - **Documented.** `docs/DOCKER.md:49` explains this and recommends a trusted LAN or VPN, or an authenticated HTTPS reverse proxy. The documented LAN example (`DOCKER.md:24`) binds to a LAN address over plain HTTP.
- **Impact:** On a LAN, a passive observer can attempt an offline attack on the password, and anyone on the LAN can try passwords. TigerVNC's default blacklisting slows this, which is unverified for this build. Exposure is opt-in.
- **Simplest recommended remedy:** Keep it as is. In `DOCKER.md`, show the reverse-proxy option first and the LAN bind as the less safe option. No code change for v1.
- **Recommended disposition:** accept risk (documented), until F077's design work.

### D-10: Authority documents contradict each other and embed machine-specific facts

- **Primary audit ID / related IDs:** 32 and 31; related 07 (information exposure).
- **Type / severity / confidence / evidence class:** Defect (documentation) / P3 / high / E2.
- **Observed condition:**
  - **Slot cap.** AGENTS.md:15 caps child sessions at four. The queue's `slice_cap` (2026-11-12) allows 12 "until AGENTS.md is updated".
  - **Hard-coded path.** AGENTS.md:54, `scripts/gate-lock.ps1:9-10`, `windows-gate.yml:81` and `docs/CI-GATE-RUNNER.md` hard-code `C:\src\Github\Glancelot`.
  - **LAN address.** AGENTS.md:116 publishes a private LAN IP and port for the AgentMemory server in a public repository.
  - **Personal path.** 25 documents under `docs/` contain a personal Windows user-profile path.
  - **Stale queue keys.** The queue's top-level keys still carry retired lane-era routing (`lane_tools`, `review_routing_2026_10_20`, `lead_round_2026_10_21`), marked as superseded but still present.
- **Impact:** Sessions follow contradictory caps. A fresh checkout at another path breaks the documented commands. Minor information exposure (the topology of a home LAN and a username).
- **Simplest recommended remedy:**
  - Update AGENTS.md to the current cap.
  - Replace absolute paths with "the main checkout (`$env:GLANCELOT_MAIN`)".
  - Move the memory-server address to a local, untracked config.
  - Drop the superseded queue keys, or move them to a history document.
- **Effort:** XS.
- **Recommended disposition:** fix now, as a docs PR.

### D-11: README and SUPPORTED-CAPABILITIES are stale relative to `main`

- **Primary audit ID / related IDs:** 32; related 33.
- **Type / severity / confidence / evidence class:** Defect (documentation) / P3 / high / E2.
- **Observed condition:**
  - **SUPPORTED-CAPABILITIES.** It says "Last checked against `main` at `f325ef6` (October 22, 2026)" and cites 43/43 tests. Later gates show 55/55 (PR 18 status). B3 export, EN-07 and the STACK-CONFIRM fixes merged after that check.
  - **README.** It was last changed on Oct 22. It links `docs/AGENT-BUILD-PLAN.md` as the "execution plan", but the current plan is `docs/handoff/LEAD-PLAN-2026-10-22.md`. An uncommitted README edit was lost (BASELINE).
- **Impact:** Users and new sessions get wrong capability claims, a release-note risk.
- **Remedy:**
  - Add to the merge checklist: a `feat` PR updates its SUPPORTED-CAPABILITIES row.
  - Fix the README link.
- **Effort:** XS.
- **Recommended disposition:** fix now (docs).
- **Cross-reference:** A owns the accuracy of capability claims.

### D-12: Raw verification logs are 88% of the tracked files and about 17 times the source size

- **Primary audit ID / related IDs:** 32 and 38.
- **Type / severity / confidence / evidence class:** Optimization / P3 / high / E1 (measured).
- **Observed condition:**
  - **Counts.** `docs/verification` holds 4,883 of 5,542 tracked files and about 56.5 MB of working-tree bytes. Source, UI, tests, scripts and CMake together are about 3.4 MB; assets are about 10.9 MB.
  - **Pack size.** The pack is 40.7 MiB, and the GitHub repository size is about 40.5 MB.
  - **File types.** Contents include 3,005 `.txt` files, about 800 `.json` files, 339 `.png` files, and 88 committed `.lock` files under paths with non-ASCII names, for example `safe-mode-01/.../sessions.json.lock`.
  - **Concentration.** One task, `safe-mode-01`, accounts for about 2,400 files.
- **Impact:**
  - Slower clones for every cloud session. Every cloud implementer clones the repository.
  - Noisy search.
  - Evidence files with odd paths can break tools on Windows.
  - Review branches carry more of these files.
- **Remedy:** proposal.
  - Keep only summary evidence (the gate summary, the QTest results of failures, and hashes) in git.
  - Upload raw logs as Actions artifacts or release assets, with a retention policy, and link them by run URL.
  - Do not rewrite history; stop adding to it.
  - Add a `guard` size or count check on `docs/verification`.
- **Alternatives:** Git LFS, which adds a dependency and costs quota.
- **Effort:** S.
- **Recommended disposition:** decision required. It changes evidence practice.

### D-13: Planned attack surfaces need security acceptance criteria before they are built

- **Primary audit ID / related IDs:** 07.
- **Type / severity / confidence / evidence class:** Planned work / P4 / medium / E3.
- **Observed condition:**
  - **B8 single-instance and CLI IPC** is not built; its slice was lost.
  - **META-10 external-tool slots.** The requirement already says "argument arrays ... no shell interpolation" (`REQUIREMENTS.md:124`).
  - **Settings import.** It is bounded at 1 MiB and refuses schemas newer than 1, which is good (`settings_file.cpp:26-45, 417-430`).
  - **GPS handoff (PR 24).** It opens only on request through `QDesktopServices::openUrl`. Templates are limited to http and https with a host and known placeholders, and coordinates are formatted with `number(..., 'f', 6)`. No background request was found. PR 24 is unreviewed.
- **Remedy:** Add to the B8 brief:
  - a per-user local socket name, with no world-accessible endpoint (Windows: a named pipe with the default per-user DACL; Linux: a socket under `XDG_RUNTIME_DIR`);
  - a message size cap;
  - accepting only file paths, never commands, from a second instance.

  Add to the META-10 brief: `QProcess::start(program, args)` only, never `cmd /c` or `sh -c`.
- **Recommended disposition:** planned. Fold into the briefs.

### D-14: Packaging and provenance are at skeleton stage; REL-01 is red on Windows

- **Primary audit ID / related IDs:** 34 and 36.
- **Type / severity / confidence / evidence class:** Planned work, plus one in-flight defect / P3 / high / E1 (PR 28 CI log) and E2.
- **Observed condition:**
  - **Packaging.** Windows packaging is `scripts/build.ps1 -Package`, which produces `dist/Glancelot.zip` (`:41-48`). There is no installer, no file associations, no uninstall, no code signing and no published checksums. Linux native is experimental; Docker is source-built.
  - **Release process.** `docs/RELEASING.md` defines tags, provenance and rollback by digests. Builds are local, on the user's PC, not on a clean hosted runner.
  - **PR 28 (REL-01).** It fails on the hosted Windows `viewer` job: `provenance_configure`, case `vendored_release: output names "not the root of its own"` (run 43328851635).
  - **Settings migration.** There is only schema 1, and a newer schema is refused with Unsupported. SYS-03's migration path is still to be built. That is fine before the first release.
- **Expected condition:** SYS-04 "M1 skeleton; M6 release". These gaps are planned.
- **Remedy:**
  - Fix the Windows-only `vendored_release` expectation in PR 28. The message on Windows probably differs, perhaps from git's path output; unverified.
  - Before M6, build release artifacts on a hosted runner from the tag. That gives reproducible, clean-machine inputs, and the gate machine is not a build host.
  - Sign the Windows binaries, or document SmartScreen behaviour.
  - Publish SHA-256 checksums.
- **Recommended disposition:** planned. PR 28: fix before merge.

## 5. Positive assurances (retain)

- **Decoder isolation and IPC validation.**
  - `glancelot-decoder` caps request lines at 128 KiB and the thumbnail edge at 16–256.
  - It sets `QImageReader::setAllocationLimit(256)` and caps RAW previews at 32,768 px (`src/worker/main.cpp:49-57,131,181-185`).
  - The viewer rejects any response whose id, geometry or byte count is inconsistent (`thumbnail_service.cpp:150-158`, `viewer_controller.cpp:729-760`).
  - Shared-memory keys are random UUIDs, created exclusively (`transfer_segment.hpp:42-44,99`).
  - This is not an OS sandbox, as documented (`SUPPORTED-CAPABILITIES.md:159`).
- **SYS-01 offline.**
  - No Qt Network, sockets or URL loading are linked or used on `main` (`CMakeLists.txt:36`; grep of `src`, `ui`, `include` and `app`).
  - The only outbound action is PR 24's explicit, user-initiated browser handoff.
- **RAW preview parser** uses 64-bit bounds and runs in the worker (`raw_preview.cpp:22-23`).
- **Settings** use a 1 MiB cap, a schema check, a last-known-good copy and a refusal of newer schemas (SYS-03 basis).
- **Repository security settings.**
  - Secret scanning and push protection are enabled.
  - The default workflow token is read-only.
  - Actions cannot approve PRs.
  - Fork PRs from all external contributors need approval.
  - No pull-request trigger can reach the self-hosted runner.
  - Force-push and deletion of `main` are disabled, and admins are included.
- **No secrets were found** in tracked files (grep for common token and key patterns).
- **The `guard` job** works as an inexpensive, effective gate: Conventional Commits, queue-row scope, sleep lint, size limits and the workflow-trigger lint. Keep it.
- **DEP-DECISIONS** is thorough and current: licences, provenance, advisories and the libarchive minimisation plan. Keep it as the dependency authority.

## 6. Cross-domain dependencies

- **C (reliability):**
  - whether a metadata-parser crash (D-04) can corrupt settings, recovery or journal state;
  - triage of the Oct 22 CI gate failures (D-01);
  - the flaky budget tests, which drive regates.
- **B (architecture):** whether metadata parsing moves into the decoder worker (D-04 alternative). DEP-01 already puts XMP there.
- **A (product):**
  - the accuracy of SUPPORTED-CAPABILITIES and the README (D-11);
  - the B1 redo, made necessary by D-06;
  - review status of PR 24.

## 7. Blockers

- No build, so D-04 is not reproduced and PR 28's cause is not confirmed.
- The logs of the CI gate failures were not read.
- Cloud-session cost and the reasons for the pauses: E5.

## 8. Challenges to the likely plan (input to ID 44)

1. **"Restore the runner and resume at 12 slices"** would recreate the bottleneck. With one serial gate of about 35 min each, plus regates on drift, 12 slices outrun merge capacity. Fix D-01 first, then batch integration (D-03), and size the slot count to measured merge throughput.
2. **"Redo B1 round 2 first"** is right for data safety. Adopt D-06's push rule before starting, or the same loss can recur.
3. **The planned F4 fuzzing at the end of the plan is too late for the metadata parser** (D-04). Pull a minimal metadata fuzz target forward.
4. **More process rules are not the answer.** Thirteen review rounds went into governance tooling. Prefer GitHub-native enforcement (D-02) and fewer, risk-tiered reviews (D-03) over new scripts.

## 9. Evidence index

| ID | Evidence |
| --- | --- |
| E-D01 | `gh run list --workflow windows-gate.yml`: 2 runs, both `workflow_dispatch` on 2026-10-22, gate job failed both times. Runner `offline` (`gh api .../actions/runners`). |
| E-D02 | `gh api .../branches/main/protection`: required `ci-ok` only, `enforce_admins` true, 0 approving reviews. Rulesets: `[]`. `allow_auto_merge` true. |
| E-D03 | `gh api .../actions/permissions/fork-pr-contributor-approval` returns `all_external_contributors`. `actions/permissions` returns `allowed_actions: all`, `sha_pinning_required: false`. Workflow token read-only. |
| E-D04 | PR durations from `gh pr list --state all` (section 4, D-03). Statuses on PR heads 3, 5, 9, 18 and 19, with `fresh-review` and `local-gate` timestamps. |
| E-D05 | Queue snapshots on first-parent `main`: Oct 22 17:00 `d632a53` 51/56; Oct 25 `8a53196` 63/85; Nov 6 `bdef861` 82/91; Nov 13 `15a8fe8` 82/99; Oct 20 `c17dd1d` and Oct 22 00:00 `302643c` fail to parse. |
| E-D06 | Review documents on 50 `claude/review-*` refs plus `main`: per-subject maximum round (section 4, D-03). |
| E-D07 | 315 runs. PR `Build and test`: median 43.6 min for successful runs. 18 of 68 PR runs since Nov 4 cancelled. |
| E-D08 | `src/app/metadata_parser.cpp:44-52,120-150,374-402`; `src/app/viewer_controller.cpp:325-328`; `src/app/raw_preview.cpp:22-23`. |
| E-D09 | `Dockerfile`, `compose.yaml`, `docker/start.py:36-60`, `docs/DOCKER.md:24,49`. |
| E-D10 | `git count-objects -vH` (size-pack 40.72 MiB). `git ls-files docs/verification` (4,883 files, 56,536,950 bytes). Source, UI, tests, scripts and CMake: 3,399,713 bytes. |
| E-D11 | PR 28 run 43328851635: `provenance_configure` fails `vendored_release` on windows-2022. |
| E-D12 | `THIRD_PARTY_NOTICES.md` lines 3–11, against `Dockerfile:37-38` and `docs/DEP-DECISIONS.md:23,129`. |
