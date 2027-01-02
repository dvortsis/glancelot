# Integration batch 9: gate evidence

PR 83, head `f326ef5892ae61a8d05fffc317769b28af892e7b`, merged to `main` as `f2a0a39` on December 23, 2026. It carries PR 73 (GATE-HERMETIC) and PR 75 (READER-LIMITS), merged without conflicts. The lead ran the gate on the user's PC, under one gate lock, as two Windows runs in a row and then Docker.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test`, run 1 | 82 of 82, 1712 s | [ctest-windows.txt](ctest-windows.txt) |
| Windows, run 2 | 82 of 82, 1754 s | [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build` | 81 of 81, 1020 s | [ctest-docker.txt](ctest-docker.txt) |
| Hosted CI | All jobs green; viewer 82 of 82 without a retry, required opt-in tests: 3 ran, 0 skipped | [run 51449483979](https://github.com/dvortsis/glancelot/actions/runs/51449483979) |

In each run, the QTest files count 3322 test functions passed, 2 failed and 22 skipped. The two failures are on purpose: `budget_selftest_strict` passes only if its missed time budgets are reported as failures. The user name in paths is replaced with `<user>`.

The two-run check of GATE-HERMETIC is in [GATE-HERMETIC/README.md](../GATE-HERMETIC/README.md#results).

## Reviews

| Part | Document |
| --- | --- |
| GATE-HERMETIC | [GATE-HERMETIC-REVIEW-R3.md](../GATE-HERMETIC-REVIEW-R3.md) |
| READER-LIMITS | [READER-LIMITS-REVIEW-R2.md](../READER-LIMITS-REVIEW-R2.md) |

## Not covered

- Real camera files.
- The three required opt-in tests on this PC. They ran in the hosted viewer job.
