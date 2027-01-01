# Integration batch 17: gate evidence

PR 135, head `f58efe452957bd4f4b99822809d0f51bf7fff3ab`, merged as `5bcb9bdf` on December 31, 2026. It contains all of [batch 16](../INTEGRATE-16/README.md) (PRs 103, 106 and 120), and adds PR 114 (LONG-PATHS, part 2), PR 121 (ABOUT-PAGE), PR 122 (RATING-BADGE) and PR 123 (STEP-WITHOUT-LISTING).

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 114 of 114, 3645 s, no retries | [run 52766476766](https://github.com/dvortsis/glancelot/actions/runs/52766476766), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build` | 111 of 111, 2151 s | [run 52752823376](https://github.com/dvortsis/glancelot/actions/runs/52752823376), [ctest-docker.txt](ctest-docker.txt) |
| Hosted CI | All jobs green; in the `viewer` job one test passed only on the retry, see below | [run 52742098539](https://github.com/dvortsis/glancelot/actions/runs/52742098539) |

All three ran on December 30, 2026 on the head that was merged. It is `4b14e5ba` plus an empty commit, which starts the hosted jobs.

The QTest files count 4966 test functions passed, 2 failed and 158 skipped. The two failures are on purpose: `budget_selftest_strict` passes only if its missed time budgets are reported as failures. Of the skipped ones, 116 are rows of `b1_followup_opened_ui` that run as tests of their own. Three opt-in tests ran only in the hosted jobs: `testOverwriteMoveCrossVolume`, `realTrashSmoke` and `realTrashLockedFileStays`. The temporary folder and the runner's folder in paths are replaced with `<temp>` and `<runner>`.

In the hosted `viewer` job, `step_without_listing` failed once, at `aStepListsNothing(shuffle)`, and passed when it was repeated. The test walks two photos forward and two back and expects the same photos. This time it started at photo 59 of 60, and the steps stopped at the last one. The shuffled order puts its starting photo at any place, also near the end. Neither half of the gate had this failure.

## The attempts before

| Head | Run | Result |
| --- | --- | --- |
| `e2a2b5fc` | Targeted, Linux | 11 of 12. `rating_badge_ui` failed: STEP-WITHOUT-LISTING lists a new folder a second time, and the viewer's report then took away the photo that the test had set in the grid. In the app both always name the same photo. The test was corrected in `96c8ea1f` |
| `96c8ea1f` | Full, Linux: [run 52710417591](https://github.com/dvortsis/glancelot/actions/runs/52710417591) | 111 of 111. It doesn't count, because the head changed |
| `96c8ea1f` | Full, Windows: [run 52724463136](https://github.com/dvortsis/glancelot/actions/runs/52724463136) | Compile error, no test ran. A line of `tests/long_paths_tests.cpp` that only Windows compiles called `at()`, which the shared photo list of STEP-WITHOUT-LISTING doesn't have. Corrected in `c1ac7a03` |
| `c1ac7a03` | Targeted, Windows | 27 of 30, see below |
| `4b14e5ba` | Targeted, Windows | 9 of 9: the three that had failed, and six more that copy, move or compare files |

The three failures at `c1ac7a03` had two causes:

- **`long_paths`:** part 2 of B2-SLIM-B had turned round the order in which a copy looks at a file and its folder. A test of LONG-PATHS changes the photo at the look at the folder, so its change came too early to be noticed. `4b14e5ba` restores the order.
- **`directory_listing` and `operation_journal_service`:** the targeted run was started in a remote session with backup rights, which reads files that the tests had made unreadable. The run script now gives these rights up. Both programs had passed in batch 16's gate.

Targeted runs are started by hand on the gate machines, so there is no run to link to. The causes are in `docs/RED-RUNS.yaml`.

## Reviews

| Part | Document |
| --- | --- |
| LONG-PATHS, part 2 | [LONG-PATHS-2-REVIEW.md](../LONG-PATHS-2-REVIEW.md), [LONG-PATHS-2-REVIEW-R2.md](../LONG-PATHS-2-REVIEW-R2.md) |
| ABOUT-PAGE | [ABOUT-PAGE-REVIEW.md](../ABOUT-PAGE-REVIEW.md) |
| RATING-BADGE, and its test at `96c8ea1f` | [RATING-BADGE-REVIEW.md](../RATING-BADGE-REVIEW.md), [RATING-BADGE-REVIEW-R2.md](../RATING-BADGE-REVIEW-R2.md) |
| STEP-WITHOUT-LISTING | [Round 1](../STEP-WITHOUT-LISTING-REVIEW.md), [2](../STEP-WITHOUT-LISTING-REVIEW-R2.md), [3](../STEP-WITHOUT-LISTING-REVIEW-R3.md), [4](../STEP-WITHOUT-LISTING-REVIEW-R4.md) |
| The merges, the build lines, `c1ac7a03` and `4b14e5ba` | [BATCH-17-MERGE-REVIEW.md](../BATCH-17-MERGE-REVIEW.md) |
| Batch 16 | [Its README](../INTEGRATE-16/README.md#reviews) |
