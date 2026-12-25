# Integration batch 11: gate evidence

PR 98, head `63dbd61059deee40b6494cdbda32de448ab43706`, merged to `main` as `b336cac` on December 24, 2026. It carries PR 84 (FAILED-OPEN-RACE), PR 85 (FORMAT-GAPS), PR 91 (OPEN-FILTER-STRINGS) and PR 92 (DOCKER-START). Conflicts in `CMakeLists.txt`, between neighbouring include lines, were resolved by keeping all of them, and one sentence in `docs/SUPPORTED-CAPABILITIES.md` was merged by hand.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 93 of 93, 2147 s, no retries | [run 51535439932](https://github.com/dvortsis/glancelot/actions/runs/51535439932), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build` | 91 of 91, 1205 s | The same run, [ctest-docker.txt](ctest-docker.txt) |
| Hosted CI | All jobs green; viewer 93 of 93 without a retry, required opt-in tests: 3 ran, 0 skipped | [run 51532559888](https://github.com/dvortsis/glancelot/actions/runs/51532559888) |

The QTest files count 3715 test functions passed, 2 failed and 138 skipped. The two failures are on purpose: `budget_selftest_strict` passes only if its missed time budgets are reported as failures. Of the skipped ones, 116 are rows of `b1_followup_opened_ui` that run as tests of their own, `b1_followup_opened_grid_*` and `b1_followup_opened_preview_*`. The user and computer names and the temporary folder in paths are replaced with `<user>`, `<host>` and `<temp>`.

`docker_start` ran on Windows and in the hosted Linux job, but not in the Docker build, whose build stage has no copy of `docker/`. It writes no QTest file, so the batch adds it to the list of such tests in `scripts/ci/ctest_report.py`.

The gate started before the hosted jobs on this head had finished. The head before it, `06180fa4`, has the same product code and tests: every test had passed in its [hosted run](https://github.com/dvortsis/glancelot/actions/runs/51502776558), which is red only because `docker_start` was missing from that list. The hosted jobs on this head were green before the merge.

## Reviews

| Part | Document |
| --- | --- |
| FAILED-OPEN-RACE | [FAILED-OPEN-RACE-REVIEW-R2.md](../FAILED-OPEN-RACE-REVIEW-R2.md) |
| FORMAT-GAPS | [FORMAT-GAPS-REVIEW-R2.md](../FORMAT-GAPS-REVIEW-R2.md) |
| OPEN-FILTER-STRINGS | [OPEN-FILTER-STRINGS-REVIEW.md](../OPEN-FILTER-STRINGS-REVIEW.md) |
| DOCKER-START | [DOCKER-START-REVIEW.md](../DOCKER-START-REVIEW.md) |
| The merges and their conflicts | [Comment on PR 98](https://github.com/dvortsis/glancelot/pull/98#issuecomment-8024558156), by reading only |

## Not covered

- Real camera files and files from print programs.
- The three required opt-in tests on this PC. They ran in the hosted viewer job.
