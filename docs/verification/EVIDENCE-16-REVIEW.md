# Records of batches 16 and 17: review

**Verdict: APPROVED** at `c7b4398853960f6ff615f25fc1eae5276d8d8248`

**Confirmed: APPROVED** at `d86429865f30e6acd4a7658c7691117a84c333bb` (`git diff c7b43988 d8642986`, the same reviewer). All six notes are dealt with, and the two new queue rows are in order. The cleaned result files differ only in the addresses of thumbnails. The cause given for `aStepListsNothing(shuffle)` agrees with the test: with the starting photo in place 59 or 60 of 60, two steps forward and two back can't return to it. That it was place 59 isn't in the job's log, so I didn't confirm the number. Not blocking: the test itself still has this fault, in both shuffled rows, and by calculation fails in about 1 of 15 runs. Nothing in the queue or `docs/RED-RUNS.yaml` tracks it.

- **PR:** [dvortsis/glancelot#136](https://github.com/dvortsis/glancelot/pull/136), documents only: `AGENTS.md` and files under `docs/`
- **Reviewed:** `git diff origin/main...c7b43988`, with `origin/main` at `5bcb9bdf`
- **Reviewer:** a fresh session that wrote none of it. Nothing was built and no test of the app was run.

## Blocking

None.

## Not blocking

1. **One test passed only on a retry, and the record doesn't say so.** In the hosted `viewer` job of run 52742098539, on the merged head, `step_without_listing` failed first at `aStepListsNothing(shuffle)` and passed when it was repeated. `docs/verification/INTEGRATE-17/README.md:9` says "All jobs green", which is true. The program is new in this batch, and nothing in the README or `docs/RED-RUNS.yaml` names the failure. Add it to the README and have it traced. The job's log doesn't show the message of the failure.
2. **"Three opt-in tests ran only in the hosted `viewer` job" isn't quite right** (both READMEs, line 13 of each). The hosted `linux-viewer` job ran two of them as well, `testOverwriteMoveCrossVolume` and `realTrashSmoke`. "Ran only in the hosted jobs" would be right.
3. **Two entries of `docs/RED-RUNS.yaml` have no `fixed_in` and a wide pattern:** `target-of-the-other-system` (any unknown target) and `rights-of-a-remote-session` (any failure of that check). By the file's header, whatever fits such an entry stays quiet. Today the tool reads neither line, as the entries say. If it learns to, both would hide new causes. Narrow the patterns before that.
4. **Two 1.1 rows cover the same thing.** The second sentence of DRIVE-IDENTITY's outcome, that a person can say that a drive is gone for good, is already JOURNAL-LOST-DRIVE. Keep it in one of them.
5. **The roadmap's dependency list still has C2** (`docs/audit/2026-12-21/REMEDIATION_ROADMAP.md`, lines 235 and 240), while its exit list and the queue have C2A and C2B.
6. **MERGE-RULES-REST is `ready` without a hold.** TEST-MACHINE holds only slices that have to be built, and this one changes scripts.

## What was checked

**Evidence.**

| | Batch 16 | Batch 17 |
| --- | --- | --- |
| Head of the runs | `7e9ba095` | `f58efe45`, the head that PR 135 merged |
| Windows, README, list and log | 108 of 108, 3387.99 s | 114 of 114, 3645.09 s |
| Docker, README, list and log | 106 of 106, 1977.84 s | 111 of 111, 2151.02 s |
| QTest files, counted again | 4777 passed, 2 failed, 140 skipped | 4966 passed, 2 failed, 158 skipped |
| Skipped rows of `b1_followup_opened_ui` | 116 | 116 |

- Every line of the four CTest lists, with its time, is the same in the log of its run. Both Windows logs say "0 passed only on a retry".
- All nine linked runs exist, on the heads that the READMEs name and with the results that they give. `f58efe45` has the same files as `4b14e5ba`.
- The two failures are both in `budget_selftest_strict`.
- The review documents are the same files as on their review branches.

**Queue.** It parses, with 229 rows: 219 from before and ten new ones. No row was removed, and there is no double ID or key and no unknown dependency. The four rows that became `done`, and DIALOG-FRAME, have a merged PR, a review that ends in APPROVED, and the gate on `f58efe45`. No open 1.0 row depends on a 1.1 row. The requirement IDs of the new rows exist. The PR numbers of the changed rows match GitHub. PR 134 changes `ui/PhotoGrid.qml`, so the hold on B3-FOLLOWUPS applies.

**Scope.** The queue, REQUIREMENTS.md, the roadmap and the decision of December 25 agree on what is 1.1. The three rows that move there fit its rule 2.

**Red runs.** 51 entries and no double ID. Each of the 13 new ones has a cause, a fix and a lesson, its pattern fits its example, and no pattern fits another entry's example. The fixes of six aren't on `main` yet: they are on the branches of PRs 126, 131 and 134. None of those six is about security or losing data.

**Rules and links.** The two new rules in AGENTS.md match what the two READMEs report. Every link in the changed Markdown files points to an existing file and heading. `pr_guard.py` reports no errors, and the 21 self-tests of `red_runs.py` pass.

**Privacy.** The added lines and the commit messages were searched for addresses, names, e-mail addresses, personal folders and keys. Nothing blocks.

## Not verified

- The targeted runs, in batch 17's table and in the About page's handoff: they have no run to compare with.
- That the gate machines' queue is full, which the TEST-MACHINE hold says. GitHub shows only the full gates.
- The measurements and test runs inside the filed reviews were read, not repeated.
