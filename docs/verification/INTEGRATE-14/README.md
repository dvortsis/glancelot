# Integration batch 14: gate evidence

PR 111, head `02621306a11850dfe9286268271518c60d902874`, merged to `main` as `c24483a` on December 25, 2026. It carries PR 69 (D1A, with PR 67 in it), PR 78 (TAB-FILE-NAME) and PR 100 (B2-SLIM-B, part 1: the journal engine, which the app doesn't use yet).

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 100 of 100, 2796 s, no retries | [run 51792491549](https://github.com/dvortsis/glancelot/actions/runs/51792491549), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build` | 98 of 98, 1601 s | The same run, [ctest-docker.txt](ctest-docker.txt) |
| Hosted CI | All jobs green | [run 51786449135](https://github.com/dvortsis/glancelot/actions/runs/51786449135) |

The QTest files count 4151 test functions passed, 2 failed and 138 skipped. The two failures are on purpose: `budget_selftest_strict` passes only if its missed time budgets are reported as failures. Of the skipped ones, 116 are rows of `b1_followup_opened_ui` that run as tests of their own. The user and computer names, the temporary folder and the runner's folder in paths are replaced with `<user>`, `<host>`, `<temp>` and `<runner>`.

Before the merge, PR 115 (documents only) brought `main`'s wording of one queue row in line with the batch, to remove a conflict.

## Reviews

| Part | Document |
| --- | --- |
| D1A | [D1A-REVIEW-R5.md](../D1A-REVIEW-R5.md), then part A of [INTEGRATE-14-REVIEW.md](../INTEGRATE-14-REVIEW.md) |
| B2-SLIM-B, part 1 | [B2-SLIM-B1-REVIEW.md](../B2-SLIM-B1-REVIEW.md) |
| TAB-FILE-NAME | [TAB-FILE-NAME-REVIEW-R2.md](../TAB-FILE-NAME-REVIEW-R2.md), [TAB-FILE-NAME-REVIEW-R4.md](../TAB-FILE-NAME-REVIEW-R4.md) |
| The merges | [INTEGRATE-14-REVIEW.md](../INTEGRATE-14-REVIEW.md), up to `f3cfa41b`, without PR 78 |

After `f3cfa41b` came only PR 78, merged without a conflict, and a change to the queue.
