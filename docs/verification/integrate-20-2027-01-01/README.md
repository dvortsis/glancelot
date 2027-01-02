# Integration batch 20: gate evidence

PR 167, head `aaa371637b0e3904141e9b58246c4e07f2d649b2`, merged as `05e557d0` on January 1, 2027. It adds to [batch 19](../integrate-19-2027-01-01/README.md):

- **Ratings in sidecar files** (PR 131, C1B): the service that writes stars, flags and labels through the worker and the journal. No command uses it yet.
- **A fast journal** (PR 148, JOURNAL-SPEED): a write no longer gets slower with every record that is kept.
- **Kept files** (PR 154, KEPT-FILES-CLEAR): earlier versions of sidecars can go to the trash together.
- **Small fixes**: a question during an export takes no late key press or click (PR 142), the focus ring is easier to see (PR 143), the backdrop is kept over a restart (PR 150), and a close on a slow disk isn't taken for a crash (PR 151).

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 129 of 129, 4497 s, no retries | [run 53208766156](https://github.com/dvortsis/glancelot/actions/runs/53208766156), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build` | 126 of 126, 2766 s | [run 53208790064](https://github.com/dvortsis/glancelot/actions/runs/53208790064), [ctest-docker.txt](ctest-docker.txt) |
| Hosted CI on the merged head | All jobs green. `viewer` ran 129 tests in 3771 s and `linux-viewer` 127 in 2153 s | [run 53191492036](https://github.com/dvortsis/glancelot/actions/runs/53191492036) |

All of them ran on January 1, 2027 on the head that was merged. For the first time, both halves of the gate ran at the same time; [the decision](../../decisions/2027-01-01-both-gate-machines.md) compares the times with batch 19. In the files of the Windows gate, `<temp>` and `<runner>` stand for the temporary folder and the runner's folder, and `<file>` for the encoded part of a thumbnail's address.

## Before the gate

| Head | Run | Result |
| --- | --- | --- |
| `8d127dc3` (the joined pieces) | Targeted, Linux | Didn't compile: `restart_report.cpp`, line 700 |
| `212ee342` | Targeted, Windows | The same line was refused, and nothing else. The 7 tests of the worker, which don't need that file, passed |
| `0fe98563` (that line fixed) | Targeted, Linux | 50 of 52. Red: `kept_files_clear_ui` (2 test functions) and `contrast_ui` (its 240 seconds were used up) |
| `0fe98563` | Targeted, Windows | 49 of 52. The same two, and `kept_files_clear`: 500 files of one change weren't done within 120 seconds |
| `0c6b0473` (fixes of PRs 143 and 154) | Targeted, Linux | 51 of 52. Red: `restart_report_ui`, one row with large text |
| `0c6b0473` | Targeted, Windows, 7 programs | 6 of 7. The same row |
| `0cb74c7a` (the fix for it) | Targeted, Linux and Windows | `restart_report_ui` green on both, and with it `kept_files_clear_ui` on Linux and `restart_report` on Windows |
| `1a5af462` (with `main`, documents only) | Hosted, [run 53177755735](https://github.com/dvortsis/glancelot/actions/runs/53177755735) | `viewer` (128 of 129 tests) and `linux-viewer` red, both in `diagnostics`: `theDecoderStaysSmall` |
| `93df14d0` (the decoder is small again) | Targeted, Linux | 9 of 9 |

Targeted runs are started by hand on the gate machines, so there is no run to link to. The causes of red runs are in `docs/RED-RUNS.yaml`.

- **Reading didn't find the compile error.** The packet's review and the first review of the batch both missed it. Since then each pushed state of the code is built once before its review counts (AGENTS.md).
- **The list of targeted tests had a hole.** It had no `diagnostics`, although PR 131 added a file to the decoder. That file brought the services and the performance trace with it, whose 2.5 MB buffer was set up at every start of the decoder. The two functions that did this have files of their own now.
- **Clearing 500 kept files of one change** took 27.2 seconds on Linux, and on Windows more than the test's 120. It now takes 13.3 seconds on Windows, and 1,000 files take 26.2, so the time grows in step with the number of files. The lead accepted this for 1.0.
- **One new test is weak.** `aButtonComesIntoSightWithTheFocus` stays green when the step that it is meant for is taken out. The fix itself is shown by `itFitsASmallWindowWithLargeText`, red at `0c6b0473` and green at `0cb74c7a` on both systems. PR 172 repairs the test.
- **Files that were cleared one by one got slower on Windows** with the faster clearing of one change: 250 of them take 8.4 seconds instead of 2.7. PR 172 (KEPT-FILES-SINGLE-SPEED) fixes that in batch 21.

## Skipped test functions

| Machine | Batch 19 | Batch 20 |
| --- | --- | --- |
| Windows gate | 166 | 167 |
| Hosted Windows (`viewer`) | 162 | 162 |
| Hosted Linux (`linux-viewer`) | 211 | 211 |

One skip is new, on the Windows gate only: `SidecarWriteTests::aLinkedSidecarIsNotFollowed`, because the account there can't create a symbolic link. It ran in both hosted jobs. All skips of batch 19 are still there.

The QTest files count 6146 test functions passed and 2 failed on the Windows gate, 6151 and 2 in the hosted Windows job, and 5901 and 2 in the hosted Linux job. The two failures are on purpose: `budget_selftest_strict` passes only if its missed time budgets are reported as failures.

## Reviews

| Part | Document |
| --- | --- |
| The joined batch, the fixes on it and the smaller decoder | [BATCH-20-REVIEW.md](../BATCH-20-REVIEW.md) |
| C1B (131) | [Round 1](../C1B-REVIEW.md), [2](../C1B-REVIEW-R2.md), [3](../C1B-REVIEW-R3.md), [4](../C1B-REVIEW-R4.md), [the merge of `main`](../C1B-MERGE-REVIEW.md), [when a drive doesn't confirm a write](../C1B-REVIEW-LAST.md), [the rule for copies that are kept](../C1B-REVIEW-RULE.md) |
| JOURNAL-SPEED (148) | [All three rounds](../JOURNAL-SPEED-REVIEW.md) |
| KEPT-FILES-CLEAR (154) | [Round 1](../KEPT-FILES-CLEAR-REVIEW.md), [2](../KEPT-FILES-CLEAR-REVIEW-R2.md), [the fixes after the first run](../KEPT-FILES-CLEAR-REVIEW-B20.md), [the speed](../KEPT-FILES-CLEAR-REVIEW-SPEED.md), [the focus that stays in sight](../KEPT-FILES-CLEAR-REVIEW-SIGHT.md) |
| EXPORT-QUESTION-TIMING (142) | [Both rounds](../EXPORT-QUESTION-TIMING-REVIEW.md) |
| CONTRAST-AFTER-E6 (143) | [Both rounds](../CONTRAST-AFTER-E6-REVIEW.md). The row stays open for the filter pin |
| BACKGROUND-PRESET-KEEP (150) | [Both rounds](../BACKGROUND-PRESET-KEEP-REVIEW.md) |
| CLOSE-CLEAN-SLOW (151) | [Both rounds](../CLOSE-CLEAN-SLOW-REVIEW.md) |
