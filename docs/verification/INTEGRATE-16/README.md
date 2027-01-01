# Integration batch 16: gate evidence

PR 124, head `7e9ba09533af4efa3c10fb0d035c2c09fc87b17e`. It carries PR 103 (DIALOG-FRAME), PR 106 (B2-SLIM-B, part 2) and PR 120 (GATE-MACHINES). It passed its full gate on December 30, 2026, but was **not merged by itself**: it landed with batch 17 in PR 135 (see [below](#why-it-was-not-merged-by-itself)).

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 108 of 108, 3388 s, no retries | [run 52682443482](https://github.com/dvortsis/glancelot/actions/runs/52682443482), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build` | 106 of 106, 1978 s | [run 51912763003](https://github.com/dvortsis/glancelot/actions/runs/51912763003), [ctest-docker.txt](ctest-docker.txt) |
| Hosted CI | All jobs green | [run 52695298893](https://github.com/dvortsis/glancelot/actions/runs/52695298893) |

This is the first batch whose two parts ran as jobs on the two gate machines.

The QTest files count 4777 test functions passed, 2 failed and 140 skipped. The two failures are on purpose: `budget_selftest_strict` passes only if its missed time budgets are reported as failures. Of the skipped ones, 116 are rows of `b1_followup_opened_ui` that run as tests of their own. Three opt-in tests ran only in the hosted `viewer` job: `testOverwriteMoveCrossVolume`, `realTrashSmoke` and `realTrashLockedFileStays`. The temporary folder and the runner's folder in paths are replaced with `<temp>` and `<runner>`.

## Why it was not merged by itself

PRs 132 and 133 (CI tooling) were merged into `main` after the batch was cut. The head lacks them, so `scripts/lead-merge.ps1 -Check` refused it. The check ran only after the gate. [Batch 17](../INTEGRATE-17/README.md) contains this head and the newer `main`, so one gate on PR 135 covered both.

## The attempt before

[Run 51919195209](https://github.com/dvortsis/glancelot/actions/runs/51919195209), the first Windows run on this head, stopped while Qt was being installed. No test ran.

## Reviews

| Part | Document |
| --- | --- |
| DIALOG-FRAME | [DIALOG-FRAME-REVIEW.md](../DIALOG-FRAME-REVIEW.md), [DIALOG-FRAME-REVIEW-R2.md](../DIALOG-FRAME-REVIEW-R2.md) |
| B2-SLIM-B, part 2 | [Round 1](../B2-SLIM-B2-REVIEW.md), [2](../B2-SLIM-B2-REVIEW-R2.md), [3](../B2-SLIM-B2-REVIEW-R3.md), [4](../B2-SLIM-B2-REVIEW-R4.md) |
| GATE-MACHINES | [GATE-MACHINES-REVIEW.md](../GATE-MACHINES-REVIEW.md) |

One merge had a conflict, in the list of test includes in the root `CMakeLists.txt`; both lines were kept. [BATCH-17-MERGE-REVIEW.md](../BATCH-17-MERGE-REVIEW.md) covers it.
