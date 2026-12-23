# Integration batch 8: gate evidence

PR 80, head `60a7f7f5e2fc3432faaab1cc8c26f15a6261a7b7`, merged to `main` as `88a6479` on December 23, 2026. It carries PR 68 (the lead's CI lines for C1A, with PR 66 inside) and PR 74 (FMT-FIXTURES). One conflict in `CMakeLists.txt`, between two include lines, was resolved by keeping both.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 79 of 79, 1671 s | [run 51427933018](https://github.com/dvortsis/glancelot/actions/runs/51427933018), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build` | 78 of 78, 992 s | The same run, [ctest-docker.txt](ctest-docker.txt) |
| Hosted CI | All jobs green | [run 51416165810](https://github.com/dvortsis/glancelot/actions/runs/51416165810) |

The QTest files count 3240 test functions passed, 0 failed and 20 skipped. The user name in temporary paths is replaced with `<user>`.

## Reviews

| Part | Document |
| --- | --- |
| C1A | [C1A-REVIEW-R4.md](../C1A-REVIEW-R4.md) |
| FMT-FIXTURES | [FMT-FIXTURES-REVIEW-R2.md](../FMT-FIXTURES-REVIEW-R2.md), with the confirmation at `dbdc82f` |
| The two merges | [INTEGRATE-8-REVIEW.md](../INTEGRATE-8-REVIEW.md) |

## Not covered

- Real camera files, and sidecar files written by other applications.
