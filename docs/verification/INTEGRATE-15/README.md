# Integration batch 15: gate evidence

PR 117, head `bc17add8c1cc0dc0358b5f927f4221a4e841f683`, merged to `main` as `e252d4f` on December 25, 2026. It carries PR 110 (LONG-PATHS, part 1), PRs 101, 104 and 105 (A2) and PR 113 (GIF-CLEAR-PIXELS).

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 106 of 106, 2885 s, no retries | [run 51849208338](https://github.com/dvortsis/glancelot/actions/runs/51849208338), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build` | 104 of 104, 1949 s | [ctest-docker.txt](ctest-docker.txt) |
| Hosted CI | All jobs green | [run 51840437999](https://github.com/dvortsis/glancelot/actions/runs/51840437999) |

The Docker part ran for the first time on the project's Linux test machine and not in the gate run, which therefore has no Docker log. It was started by hand with the same command, so there is no run to link to. The lead recorded that it built this commit; the log itself doesn't name one.

The QTest files count 4502 test functions passed, 2 failed and 139 skipped. The two failures are on purpose: `budget_selftest_strict` passes only if its missed time budgets are reported as failures. Of the skipped ones, 116 are rows of `b1_followup_opened_ui` that run as tests of their own. The user and computer names, the temporary folder and the runner's folder in paths are replaced with `<user>`, `<host>`, `<temp>` and `<runner>`.

## The attempts before

- [Run 51821162030](https://github.com/dvortsis/glancelot/actions/runs/51821162030) on `88ae0c87`, which carried PR 110 only, gave no verdict: the runner's window was closed by mistake while the Windows tests were running. GitHub shows the run as failed. It was not repeated; PRs 105 and 113 joined the batch first.
- PR 116, the first form of this batch, was closed without a gate, because the review of PR 113 asked for changes.

## Reviews

| Part | Document |
| --- | --- |
| LONG-PATHS, part 1 | [LONG-PATHS-REVIEW.md](../LONG-PATHS-REVIEW.md) |
| A2 | [A2-REVIEW-R2.md](../A2-REVIEW-R2.md), [A2-REVIEW-R3.md](../A2-REVIEW-R3.md) |
| GIF-CLEAR-PIXELS | [GIF-CLEAR-PIXELS-REVIEW.md](../GIF-CLEAR-PIXELS-REVIEW.md), [GIF-CLEAR-PIXELS-REVIEW-R2.md](../GIF-CLEAR-PIXELS-REVIEW-R2.md) |

The three merges had no conflicts and got no review of their own. The lead's own changes are the include line for the GIF tests and queue rows.
