# Integration batch 6: gate evidence

PR 70, head `8f3525b26ebbc1a2e4bd8434e553ef1f03e9d877`, merged to `main` as `55f646d` on December 23, 2026. It carries PR 7 (A1), PR 58 (DIAG) and PR 61 (OWN-PLUGINS-FIRST).

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 76 of 76, 1497 s | [run 51326308795](https://github.com/dvortsis/glancelot/actions/runs/51326308795), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build` | 75 of 75, 862 s | The same run, [ctest-docker.txt](ctest-docker.txt) |
| Hosted CI | All jobs green | [run 51305090245](https://github.com/dvortsis/glancelot/actions/runs/51305090245) |

The QTest files count 2453 test functions passed, 0 failed and 20 skipped. The user name in temporary paths is replaced with `<user>`.

## The lead's change in the batch

PR 58's hosted `viewer` job failed at `ace02e7` ([run 51289442313](https://github.com/dvortsis/glancelot/actions/runs/51289442313)) in `crashesAreRecorded(overflow)`. The comparison process, which runs **without** the log, ended with an access violation (`c0000005`) instead of a stack overflow (`c00000fd`). The test now accepts that code from the comparison process, and in that case doesn't compare the two exit codes. The cause isn't proven: the reviewer couldn't reproduce it in about 4,800 overflows.

## Reviews

| Part | Document |
| --- | --- |
| A1 | [A1-REVIEW-R8.md](../A1-REVIEW-R8.md); its open points are row A1-FOLLOWUP |
| DIAG | [DIAG-REVIEW-R3.md](../DIAG-REVIEW-R3.md) |
| OWN-PLUGINS-FIRST | [OWN-PLUGINS-FIRST-REVIEW-R2.md](../OWN-PLUGINS-FIRST-REVIEW-R2.md) |
| The batch and the lead's test change | [INTEGRATE-6-REVIEW.md](../INTEGRATE-6-REVIEW.md) |

## Not covered

- Physical checks on real monitors, network drives and removable drives.
- An extreme log flood, over 100,000 lines a second, can push the crash text out of the log. Accepted for 1.0.
