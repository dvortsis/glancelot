# Fresh review: PRs 29 and 30 (December 17, 2026 docs)

- **Reviewer:** fresh-context Opus subagent. It wrote neither PR.
- **Mode:** read-only detached checkout at the pinned heads. One review round (docs PRs).

| PR | Branch | Diff reviewed | Verdict |
| --- | --- | --- | --- |
| 29 | `lead/v1-scope-rules` | `git diff 15a8fe838ef0697fc3b33ceaf24c2a9b9508939c 430a53eb3ce44284dac0263006290947d67c7871` | **APPROVED** (non-blocking notes only) |
| 30 | `lead/process-rules`, stacked on 29 | `git diff 430a53eb3ce44284dac0263006290947d67c7871 ef6b6840713e2b66a4f4e75d05afe0d4bed8d629` | **CHANGES REQUIRED** (findings 1-3) |

Line numbers refer to the file at the PR's head: `430a53e` for PR 29 and `ef6b684` for PR 30.

## Checks performed

1. **REQUIREMENTS rows: a scripted per-row comparison of `15a8fe8` and `430a53e`.**
   - The file has 96 rows before and after.
   - 16 rows changed. In every one only the Phase cell changed; the requirement and acceptance cells are byte-identical.
   - The changed rows are exactly the decision's list: PERF-02, UX-07, UX-09, VIEW-06, ADV-03, ADV-04, ADV-05, ADV-12, ADV-13, COLOR-03, META-08, META-09, FMT-04, FMT-05, FMT-07 and FMT-11. FMT-11 only gains the "(in 1.0)" note; see note N2.
   - No other row changed.
2. **Queue: strict YAML load with a duplicate-key constructor, at `15a8fe8`, `430a53e` and `ef6b684`.**
   - It parses at all three heads, with no duplicate keys and no duplicate task ids (103 tasks at both PR heads).
   - Every state is one of `ready`, `implementing`, `review`, `integration` or `done`.
   - Every `depends` id exists. The base had two dangling dependencies, B2 -> B1 and A2 -> A1, which the new A1 and B1 rows fix.
   - The PR numbers match `gh pr list`: A1 7 (with 12 stacked), B1 16 (on 14 and 13), F3 24, E6 25, E1 26, B9 27, REL-01 28.
   - D1 now depends on EN-12.
3. **Guard.** `python scripts/ci/pr_guard.py --base origin/main --head-ref lead/process-rules` (head `ef6b684`) gives `code=False, 0 error(s)`, and the same command with `--head 430a53e --head-ref lead/v1-scope-rules` gives the same result.
   - `pr_guard.py` restricts files only for `claude/*` branches: the queue-row check at lines 95-108 and the lead-only paths check at line 156.
   - A `lead/` branch may touch any file. Whether a lead PR counts as bookkeeping is decided by `scripts/lead-merge.ps1` (`Test-Bookkeeping`, line 24), not by guard. PR 30 edits `AGENTS.md`, so it is a docs-only PR, not bookkeeping, and needs `fresh-review`.
4. **Privacy.** The added lines of both PRs were grepped for emails, IPs, drive and user-profile paths, tokens and keys, and the hits were read.
   - Nothing new is exposed.
   - `C:\src\Github\Glancelot` and the runner name `MONDOSHAWAN` already appear in tracked files at `15a8fe8`, including `AGENTS.md`, `docs/CI-GATE-RUNNER.md` and `.github/workflows/windows-gate.yml`.
   - `127.0.0.1` is the documented loopback bind.
   - The "secret", "token" and "password" hits describe controls and contain no values.
   - FYI, not introduced by these PRs: `AGENTS.md` (Memory section) and `docs/handoff/LEAD-PLAN-2026-10-22.md:81` already publish a LAN address for AgentMemory.
5. **Audit (`docs/audit/2026-12-17/`).** Skimmed only. Its D-1 entry and Option B description agree with the decision. See note N5 for stale references.

## Findings: PR 30

### 1. Blocking: queue rows contradict PR 30's own new `implementing` rule

**Files:** `AGENTS.md:88`, `docs/decisions/2026-12-17-resume-rules.md:15`, `docs/WORK-QUEUE.yaml:1400` and `:1409`.

- **The rule.** `AGENTS.md:88` and the resume rules (rule 1) say "A queue row is `implementing` only once its remote branch exists."
- **The violation.** At `ef6b684`, two rows are `implementing` with no remote branch:
  - SAFETY-01 (`branch: claude/safety-01`, `docs/WORK-QUEUE.yaml:1400`);
  - EN-12 (`branch: claude/en-12-decode-client`, `:1409`).
- **Evidence.** `git ls-remote origin 'refs/heads/claude/safety*' 'refs/heads/claude/en-12*'` returns nothing, and neither has an open PR.
- **Why it blocks.** The stack's head breaks the rule it enacts. "Implementing" with no pushed branch is how D1, D2, B8 and E5 were lost.
- **Fix (one line each).** Set both rows to `ready` until their branches are pushed. Or, if the sessions push before merge, confirm that and this finding is void.
- **Also (non-blocking).** EN-01 (`:1139`) has been `implementing` with no branch since before these PRs.

### 2. Blocking: "Do not push red" contradicts "push after every commit"

**Files:** `AGENTS.md:23` and `AGENTS.md:88`.

- **The conflict.**
  - Pre-handoff checklist item 4 (`AGENTS.md:23`) still ends "Do not push red."
  - The new rule (`AGENTS.md:88`) says "Push after every commit ..., work in progress included."
- **Why it blocks.** A session that follows line 23 keeps red work-in-progress commits local, which is the loss mode the new rule exists to prevent. This is the leftover-rule class this review was asked to catch.
- **Fix (one line).** Replace "Do not push red." with "Do not mark the PR ready or hand off while red." (or equivalent).

### 3. Blocking: AGENTS.md calls the gate lock machine-wide, but the script it cites keeps it per clone

**Files:** `AGENTS.md:53`, `:54` and `:100`; `scripts/lock-common.ps1:1-2` and `:9-12`; `docs/decisions/2026-12-17-resume-rules.md:24`.

- **What AGENTS.md says.**
  - `AGENTS.md:53` says "The lock is machine-wide (`scripts/lock-common.ps1` says where)".
  - `AGENTS.md:100` says capacity "lives in a machine-wide lock folder".
- **What the script does.** At `ef6b684` (unchanged from `main`), `scripts/lock-common.ps1` keeps every lock "in the git common dir of the current directory's repository" (`git rev-parse --git-common-dir`). That is per clone, not machine-wide.
- **The failure.** Two rules interact:
  - `AGENTS.md:54` now allows any `<checkout>` script, where the old text named the main checkout's script.
  - Resume rule 7 has the gate runner work "from its own checkout".
  - Together, a runner gate and a local tester gate would take different locks and could overlap. That breaks the one-gate-at-a-time guarantee the section exists for.
- **Why it blocks.** The document contradicts the code it points to, on a gate-safety mechanism.
- **Fix (one of):**
  - land the machine-wide lock path in `lock-common.ps1` first, the audit's Wave 0 / F-001 item;
  - or word lines 53, 54 and 100 as the current state, with the change pending: "in the git common dir of the clone today; until F-001 makes it machine-wide, every gate and build on this machine runs from the same clone".

### 4. Non-blocking: the rulesets bullet overstates the merge script and GitHub enforcement

**File:** `AGENTS.md:78`.

- **The fallback claim.** "until the rulesets exist, the merge script checks them" is true only for the `fresh-review` and `local-gate` statuses (`scripts/lead-merge.ps1:45-59`). The script cannot restrict `gate/**` pushes or check that actions are pinned by SHA.
- **SHA pinning.** It is an Actions policy setting ("require actions to be pinned to a full-length commit SHA"), not a ruleset rule.
- **What a ruleset enforces.** A ruleset requires that a status context is present and successful, but anyone with write access can post a commit status. Suggest one clause saying so, so nobody reads `fresh-review` as tamper-proof.
- **Accurate as written.** `docs/decisions/2026-12-17-resume-rules.md:30` ("rulesets cannot require a check by path") is correct.

### 5. Non-blocking: AGENTS.md omits the decision's limit on same-reviewer confirmation

**Files:** `AGENTS.md:9` and `docs/decisions/2026-12-17-resume-rules.md:29`.

- `AGENTS.md:9` allows "the same reviewer may confirm a mechanical fix" but never states the other half.
- The decision's Consequences section does state it: a non-mechanical fix, or a conflict resolution in code, still needs a new fresh reviewer.
- Suggest adding that sentence to `AGENTS.md:9`. The merge-gate bullet covers only conflict resolutions.

### 6. Non-blocking: AGENTS.md still names LEAD-PLAN as "the current plan"

**Files:** `AGENTS.md:5` and `:30`; `docs/WORK-QUEUE.yaml:15`; `README.md`.

- **The disagreement.**
  - `AGENTS.md:5` still says "The current plan is docs/handoff/LEAD-PLAN-2026-10-22.md."
  - The README (PR 29) and `current_cycle` (PR 30) now point to `docs/audit/2026-12-17/REMEDIATION_ROADMAP.md`.
- **Hot files.** `AGENTS.md:30` says the cycle's hot-file grants are "in its cycle document under docs/handoff/". `current_cycle` no longer points under `docs/handoff/`.
- **Suggested fix.** Say LEAD-PLAN still governs ownership (section 2), while scope comes from the 1.0 decision and sequencing from the roadmap. Name where per-cycle grants now live.

### 7. Non-blocking: the audit roadmap still lists D-2 as open

**File:** `docs/audit/2026-12-17/REMEDIATION_ROADMAP.md:7` and `:12`.

The roadmap still reads "D-1 decided; D-2 to D-4 open". PR 30 decides D-2, so record it as decided there, as PR 29 did for D-1.

## Findings: PR 29

No blocking findings.

### N1. Non-blocking: UX-04 still reads "M5 histogram"

**Files:** `docs/REQUIREMENTS.md:50`; `docs/WORK-QUEUE.yaml:652`.

- **The gap.** The decision moves the histogram feature to 1.x: ADV-05, and packet D6. But UX-04 (`docs/REQUIREMENTS.md:50`) keeps "M3 metadata; M5 histogram", and META-HUD-01's acceptance (`docs/WORK-QUEUE.yaml:652`) says "histogram remains M5".
- **Why it is only a note.** The amendment's boundary ("M5 items already delivered") already excludes the undelivered HUD histogram.
- **Why it still needs fixing.** The same amendment says rows reading "1.x" are the ones outside 1.0. ICO (FMT-11) shows that an undelivered M5 item can be in 1.0. So UX-04 is ambiguous.
- **Suggested fix.** Phase "M3 metadata; 1.x histogram", and add UX-04 to the decision's table.

### N2. Non-blocking: FMT-11 does not match the decision's wording

**File:** `docs/decisions/2026-12-17-v1-scope.md:39` and `:46`.

- The decision says "Each row below changes its phase to '1.x'" and lists FMT-11 as "ICNS".
- ICNS was E3 and stays E3, and the row only gains "ICO M5 (in 1.0)". The REQUIREMENTS edit is correct; the decision's wording is not.
- Suggest: "FMT-11: ICO stays in 1.0; ICNS is already E3."

### N3. Non-blocking: B8's F069 move is missing from the decision

**Files:** `docs/WORK-QUEUE.yaml:1332`; `docs/decisions/2026-12-17-v1-scope.md:56-58`.

- **F069.** B8's `scope_note` moves the F069 CLI entry points to 1.1, but the decision's "Also moved to 1.1" list does not name F069.
- **Terminology.** The decision uses "1.x" for rows and "1.1" for packets. One term, or a sentence relating them, would help.

### N4. Non-blocking: stale queue fields

**File:** `docs/WORK-QUEUE.yaml`.

- **Lost slices.** D1, D2, B8 and E5 are back to `ready`, but they keep `branch:` and `cycle:` values naming branches that do not exist and the old cycle. That is acceptable as the intended names; say so, or drop them.
- **REL-01.** Its `state_note` (`:1293`) still says "Implementing from 2026-11-12" while the state is `review`.
- **E1 and D1 splits.** The decision splits E1 (E1a in flight, E1b lost) and D1 (D1a/D1b), but the E1 and D1 rows do not record the split.
- **SAFETY-01 and EN-12.** These rows are added here as `implementing` with no branch. See PR 30, finding 1.
- **SAFETY-01 scope.** It is not in the decision's packet table. That is fine for a security fix, but a one-line mention would close it.

### N5. Non-blocking: the audit cites a decision draft that is not in the folder

**Files:** `docs/audit/2026-12-17/REMEDIATION_ROADMAP.md:11` and `:16`; `docs/audit/2026-12-17/FINAL_AUDIT_REPORT.md:385`.

- These lines cite `decisions/2026-12-17-v1-scope.md`, and the roadmap adds "in this folder". No such file exists under `docs/audit/2026-12-17/`; the committed decision is `docs/decisions/2026-12-17-v1-scope.md`.
- Also: `docs/audit/2026-12-17/BASELINE.md:54` keeps the audit's absolute output path. It is historical and already public, but it is the kind of machine path the new rule 7 discourages.

## Summary

- **PR 29: APPROVED.** The phase amendments match the decision exactly, acceptance text and the row count are unchanged, the queue parses strictly, and the PR numbers are right. Nothing private was added. Notes N1-N5 can be applied by the lead.
- **PR 30: CHANGES REQUIRED.** Three blocking contradictions, each a one-line edit:
  - the SAFETY-01 and EN-12 states (or push their branches);
  - "Do not push red";
  - the gate-lock wording against `lock-common.ps1`.

  Findings 4-7 are notes. Under the new rules the fixes are mechanical, so the same reviewer may confirm them.

## Round 2 (fix diff ef6b684..9028194)

- **Diff reviewed:** `git diff ef6b6840713e2b66a4f4e75d05afe0d4bed8d629 9028194d641c12b18d9e675e1a7fda65765e9a14` on `lead/process-rules`. The same reviewer confirms mechanical fixes, as the new rules allow.
- **Verdict for PR 30: APPROVED** at `9028194d641c12b18d9e675e1a7fda65765e9a14`.

### Blocking findings

1. **Resolved.** SAFETY-01 and EN-12 are now `ready`, each with a `state_note` saying it becomes `implementing` once its branch exists on origin (`docs/WORK-QUEUE.yaml:1400`, `:1410`). `git ls-remote` still shows neither branch, so `ready` is correct.
2. **Resolved.** `AGENTS.md:23` now reads "Do not mark a PR ready or hand off while it is red." No other "push red" or "push once per round" text remains.
3. **Resolved.** The lock text now agrees with `scripts/lock-common.ps1`:
   - `AGENTS.md:53` says the lock is in the git common directory of the clone until audit F-001 lands, and that every gate and heavy build goes through the main checkout's scripts.
   - `AGENTS.md:100` says capacity lives in the lock folder that `scripts/lock-common.ps1` names.
   - Resume rule 7 now says the separate runner checkout comes only after F-001.

### Applied notes

- **PR 30, finding 4:** `AGENTS.md:78` no longer claims a fallback the merge script can't provide, and now says anyone with write access can post a status.
- **PR 30, findings 5 to 7:** applied. AGENTS.md now says a fix that is not mechanical gets a new fresh reviewer, it names the remediation roadmap as the current plan, and the roadmap records D-2 as decided.
- **PR 29, notes N1 to N5:** applied.
  - UX-04 now reads "1.x histogram". Only its phase cell changed, and the row count is still 96.
  - META-HUD-01's acceptance text is updated.
  - The FMT-11 wording is clarified.
  - F069 has moved to the 1.1 list, which is defined as the first 1.x release.
  - SAFETY-01 and EN-12 are named in the decision.
  - REL-01's `state_note` is updated.
  - The planned `branch` and `cycle` values are annotated.
  - The audit links now point to `docs/decisions/` through `../../decisions/`, which resolves.
  - `BASELINE.md` no longer contains an absolute path.

### New-defect checks

- **Queue:** strict duplicate-key load at `9028194` passes, with 103 tasks, no duplicate ids, all states valid and every dependency resolved. The trailing `# planned name` comments on `branch` and `cycle` parse as comments, so the values are unchanged.
- **Guard:** `python scripts/ci/pr_guard.py --base origin/main --head-ref lead/process-rules` gives `code=False, 0 error(s)`.
- **GitHub state, checked against the new AGENTS.md:78 text:**
  - `branches/main/protection` requires `ci-ok`, `fresh-review` and `local-gate`.
  - The ruleset "gate branches: owner only" is active.
- **Privacy:** the diff adds no private data.

### Non-blocking notes (round 2)

- **R2-1.** `AGENTS.md:5` ends "LEAD-PLAN-2026-10-22.md is its background.md." The ".md" after "background" is a typo.
- **R2-2.** `AGENTS.md:78` states "Workflows pin actions by commit SHA" as current fact. At this head no workflow pins by SHA:
  - every workflow uses tag references, for example `actions/checkout@v4` (`.github/workflows/build.yml:20`) and `jurplel/install-qt-action@v4` (`:58`);
  - the repository's Actions setting has `sha_pinning_required: false`.

  Suggest wording it as a requirement that is still pending ("workflows must pin...") until the CI change lands. Resume rule 4 has the same wording.
- **R2-3.** `AGENTS.md:59` still says branch protection enforces "the `ci-ok` check". It now requires all three statuses, as line 78 says.
- **R2-4.** EN-12's `state_note` (`docs/WORK-QUEUE.yaml:1411`) names `claude/en-12`, but the row's `branch` is `claude/en-12-decode-client`.
