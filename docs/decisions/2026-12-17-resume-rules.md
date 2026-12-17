# Resuming under new process rules

- **Date:** December 17, 2026
- **Decided by:** the user
- **Their words:** "Resume, new rules", in answer to "Resume with Wave 0 under the proposed process rules?"
- **Recorded by:** the lead
- **Source:** audit decision D-2 (`docs/audit/2026-12-17/REMEDIATION_ROADMAP.md`); findings F-003, F-015, F-021

## Why

The November 12 pause ended with the local checkout deleted. About 25 reviewed-fix commits (B1 round 2) and four cloud slices (D1, D2, B8, E5) existed only on one machine or in sessions that never pushed, and they were lost. The audit also found that the merge rules lived only in documents, and that reviews and the serial gate were the bottleneck.

## Rules

1. **Push after every commit.** Work in progress is allowed on a packet branch, and a draft PR opens with the first push. A queue row is `implementing` only once its remote branch exists. Before any pause, every session checks for unpushed commits in every worktree it owns and pushes them.
2. **Risk-tiered review.**
   - Code PRs get one fresh review.
   - A re-review covers only the fix diff, and the same reviewer may confirm a mechanical fix.
   - Docs and bookkeeping PRs get at most one review round. The lead applies non-blocking notes.
3. **Batched gates.** The lead batches two to four approved packets per full gate.
4. **Enforced merge checks.** Branch protection on `main` requires `ci-ok`, `fresh-review` and `local-gate`; a ruleset lets only admins push `gate/**`; workflows pin actions by commit SHA. Where AGENTS.md says a status is not needed, the lead posts it as "not applicable".
5. **Slots.** Start with four to six and scale with what the gate absorbs. Twelve stays the ceiling.
6. **Evidence.** Commit summaries and QTest XML results. Raw logs stay as CI artifacts.
7. **No machine paths.** No script, workflow or document depends on where a checkout lives. Once the portable-gate change (audit F-001) lands, the gate runner works from its own checkout and the lock is machine-wide; until then every gate runs through the main checkout.

## Consequences

- More CI runs, because every push restarts a PR's CI, in exchange for never losing committed work.
- Re-reviews shrink to the fix diff. A new fresh reviewer is still needed for a fix that is not mechanical, and for any conflict resolution in code.
- The lead posts "not applicable" statuses on docs-only PRs, because rulesets cannot require a check by path.
