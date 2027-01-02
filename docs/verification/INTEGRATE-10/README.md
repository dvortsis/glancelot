# Integration batch 10: gate evidence

PR 87, head `0b3bdfe562ddb70904efe2b262b9fa841f5f04c6`, merged to `main` as `6bdc980` on December 23, 2026. It carries PR 59 (B1-FOLLOWUP), PR 79 (INFO-PANE-FIX), PR 88 (MILESTONE-CHECK-FIX) and PR 89 (the rules of December 23), merged without conflicts in code. PRs 88 and 89 are in the batch so that `main` got no newer code while it was gated.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 90 of 90, 2088 s, no retries | [run 51501812079](https://github.com/dvortsis/glancelot/actions/runs/51501812079), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build`, repeated on its own | 89 of 89, 1277 s; 2475 s with the build | [ctest-docker.txt](ctest-docker.txt) |
| Hosted CI | All jobs green; viewer 90 of 90 without a retry, required opt-in tests: 3 ran, 0 skipped | [run 51494640888](https://github.com/dvortsis/glancelot/actions/runs/51494640888) |

The QTest files count 3579 test functions passed, 2 failed and 138 skipped. The two failures are on purpose: `budget_selftest_strict` passes only if its missed time budgets are reported as failures. Of the skipped ones, 116 are rows of `b1_followup_opened_ui` that run as tests of their own, `b1_followup_opened_grid_*` and `b1_followup_opened_preview_*`. The user and computer names and the temporary folder in paths are replaced with `<user>`, `<host>` and `<temp>`.

## The Docker part

The gate ran in the `lead-windows-gate` job on the user's PC. The Windows part passed. Then the runner on that PC was stopped at 21:59, during the Docker part, so GitHub shows the run as failed. No test had failed until then.

The lead repeated the Docker part on the same PC from 22:05 to 22:46, under the gate lock. A script checked first that the checkout was at the head above, with no local changes. Then it ran `docker build --progress=plain` once, wrote the log and removed the image. The build ended with exit code 0.

## Reviews

| Part | Document |
| --- | --- |
| B1-FOLLOWUP | [B1-FOLLOWUP-REVIEW-R5.md](../B1-FOLLOWUP-REVIEW-R5.md) |
| INFO-PANE-FIX | [INFO-PANE-FIX-REVIEW.md](../INFO-PANE-FIX-REVIEW.md) |
| MILESTONE-CHECK-FIX | [MILESTONE-CHECK-FIX-REVIEW.md](../MILESTONE-CHECK-FIX-REVIEW.md) |
| Rules of December 23 | [RULES-DEC23-REVIEW.md](../RULES-DEC23-REVIEW.md) |

## Not covered

- Windows and Docker in one uninterrupted run.
- The three required opt-in tests on this PC. They ran in the hosted viewer job.
