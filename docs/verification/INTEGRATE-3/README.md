# Integration batch 3: gate evidence

PR 44, head `24d698e38ada88a82add32681caeab29f3f2d9d8`, merged to `main` as `45f7142` on December 22, 2026. It carries PR 26 (E1, part a), PR 36 (SAFETY-02), PR 43 (FUZZ-SMOKE) and PR 48 (right-click target in a scrolled grid).

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 65 of 65, 1047 s, no reruns | [run 51072250909](https://github.com/dvortsis/glancelot/actions/runs/51072250909), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build` | 64 of 64, 616 s | The same run, [ctest-docker.txt](ctest-docker.txt) |
| Hosted CI | All jobs green, `fuzz-smoke` included | PR 44 |

The QTest files count 1503 test functions passed, 0 failed and 15 skipped. The user name in temporary paths is replaced with `<user>`.

## Reviews

| Part | Document |
| --- | --- |
| E1, part a | [E1-REVIEW-R2.md](../E1-REVIEW-R2.md) |
| SAFETY-02 | [SAFETY-02-REVIEW.md](../SAFETY-02-REVIEW.md) |
| FUZZ-SMOKE | [FUZZ-SMOKE-REVIEW.md](../FUZZ-SMOKE-REVIEW.md) |
| Right-click target | [GRID-CONTEXT-REVIEW.md](../GRID-CONTEXT-REVIEW.md) |
| The one conflict, in root `CMakeLists.txt`, and the lead's comment commit | [INTEGRATE-3-REVIEW.md](../INTEGRATE-3-REVIEW.md) |

The later merges into the batch had no conflicts.

[SAFETY-01-REVIEW.md](../SAFETY-01-REVIEW.md) is published now because its open note was fixed by SAFETY-02.

## Not covered

- The right-click fix was approved from the code and from offscreen test runs. Its extra cases (detached window, combined view, scaling) were still to run at the merge.
- No physical mouse, display, network share or suspend and resume was tested.
