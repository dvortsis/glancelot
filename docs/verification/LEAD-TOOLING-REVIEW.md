# LEAD-TOOLING review (PR 37)

- **Verdict: APPROVED**, with non-blocking notes
- **Reviewed:** `afb71efe7f474e8b6d20d232d042b941eef3a4df` against `main` at `aba84eb`
- **Reviewer:** fresh context, wrote none of it. One round

## Blocking findings

None.

## Non-blocking findings

1. **The B2-slim decision defers a reconcile row that 1.0 needs on POSIX.** `docs/decisions/2026-12-21-b2-slim.md`, backup table row 4 and the "extra hard link" line of protocol step 4, say only Overwrite's backup makes a second link. The frozen contract also puts a file back with `link` then `unlink` on POSIX (`OPERATION-JOURNAL.md:197`), and 1.0 does that. A crash between the two leaves both names on one file. Without row 4 that falls to row 6, so every start reports "An older copy of <name> is still in this folder" about the same file. No data is lost. Fix: make row 4, its deletion rule and one kill test 1.0 (A). `B2-SLIM-A` is `ready`, so settle this before it starts.
2. **FAILED-OPEN-CLEAR and INFO-PANE-FIX are missing from the plan's checks.** In the 2026-12-21 roadmap they are in no wave exit, not in the critical path and not in the hot-file table, though both edit `ui/Main.qml` and `viewer_controller.cpp`. FAILED-OPEN-CLEAR is at least reached through C2; nothing depends on INFO-PANE-FIX, so 1.0 could ship without it and pass every exit. The sentence "These are exactly the `depends` entries ... (checked by script)" is no longer true: four edges are missing (EN-12 and SAFETY-02 to FAILED-OPEN-CLEAR, FAILED-OPEN-CLEAR to INFO-PANE-FIX and to C2). Fix: add both to Wave 1's exit, the graph and the table.
3. **LEAD-TOOLING's row promises something the script does not do.** Its `outcome` says `lead-merge.ps1` posts the "not applicable" statuses itself; it does not. Its `state_note`, and the roadmap's Wave 0 items 2 and 7, also say the tooling lands before the rows, but this PR carries both. Fix the text.
4. **The waiver check matches one spelling only.** `scripts/lead-merge.ps1:61` refuses descriptions starting "not applicable" in any case. In the stub run, "N/A: docs only", a leading space, "waived: docs" and an empty description were accepted on a code PR. The documented wording is caught, and a status can always be mis-posted, so this is hardening: require a description that names `docs/verification/` or a run URL. A `fresh-review` described as "not applicable" is likewise accepted on a code PR.
5. **`-Check -Auto` reports "meets the merge gate" while `ci-ok` is red** on a PR without code, because `-Auto` skips that check. It merges nothing. Fix: refuse the two switches together, or always check `ci-ok` under `-Check`.
6. **The definition of `planned` does not match some rows.** `AGENTS.md` says `blocked_on_user` means the row can't start, but E5-REQ, FMT-FIXTURES and F5A are `ready` with it set (part of each is blocked). D1A is `planned` and "may start now". B8 and E5 are `planned` with nothing open. Fix: say that a `ready` row may carry `blocked_on_user` for a named part, and mark B8 and E5 as retired or 1.1.
7. **EN-01's acceptance lost clauses.** Only the runner clause moved to WAVE0-EXIT. The hosted run, gate-only triggering, uploaded results and image pruning were dropped without a note. `progress` records evidence for them, so one sentence is enough.
8. **Small text points.** The roadmap still says "To be committed as ..." and cites `QUEUE-ROWS.yaml`, which is not in the repository. The acceptance texts of B1 and E1 run two sentences together. The B2-slim header says only lines 1 and 2 change what the user sees, but the restart report, its actions and the notice (lines 3, 5, 7, 8) do too; say why those stay with the lead. Letting PR 27's review move TAB-LIST-EXTRACT into 1.0 skips the scope decision's rule that a scope increase needs a decision file and the user's approval.

## What was checked

- **`lead-merge.ps1`**, run with `gh` and `git` replaced by stub functions, never against a real PR. `-Check` never reached `gh pr merge` or the branch deletion in any case; the code returns before both. A code PR with a "not applicable" gate is refused, also for a rename from `src/` to `docs/`, a removed `README.md` and `scripts/build.ps1`. A real gate, a docs-only waiver and a CI-tooling waiver pass.
- **`pr_guard.py`**: `test_pr_guard.py` passes 47 of 47, and the guard run on this branch reports 0 errors. `planned` is not in `main`'s state list, so the new test can fail.
- **Queue**, by script: parses with no duplicate key; 103 rows became 152; none removed; IDs unique; every dependency exists; no cycle; no `ready` row has an unmet dependency. All 49 added rows and every changed field were listed; changes that lose text are in notes 7 and 8 or are replaced by the split rows.
- **Roadmap and decision**: relative links resolve. The graph matches the queue apart from note 2 and edges of the older parent rows. The two unconfirmed B2-slim lines are marked for the user in the decision, the roadmap (U-12, U-13) and the queue. Apart from note 1, the 1.0 and 1.1 split agrees with the contract sections it cites and with the December 17 scope decision.

## Unverified

- No build was run; none is needed for this change.
- Audit findings cited by ID whose reports are not published could not be compared with their source.
- `ci-ok` was still running when this was written. Rows describe PR 34's batch as in integration, so merge after PR 34, as the PR says.

## Fix confirmation

- **Verdict: APPROVED** at `15967c9e6840e6130e93d27f8fa0adfc0a385f1e`. Only `git diff afb71ef 15967c9` was read. The same reviewer confirmed it: the script change is small and implements notes 4 and 5 as written
- **Notes 1 to 8 are addressed.** Row 4, its deletion rule and a POSIX kill test are 1.0 (A). By script, the roadmap's dependency list matches the queue again, apart from edges of older rows outside the plan
- **`lead-merge.ps1`, stubbed as before, 31 cases.** On a code PR, every `local-gate` description without `docs/verification/` or an Actions run URL is refused, and so is "not applicable: see docs/verification/X". A real evidence path and a run URL pass. A waived `fresh-review` is refused. `-Check -Auto` is refused with `ci-ok` red. `-Check` still never merges
- `test_pr_guard.py` passes 47 of 47, the guard reports 0 errors, and the queue checks give the same clean result
- **One leftover, not blocking:** the roadmap's introduction still cites `QUEUE-ROWS.yaml`, which is not in the repository
