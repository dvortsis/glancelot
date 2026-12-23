# GATE-HERMETIC handoff

- **Branch:** `claude/gate-hermetic`, PR 73 (draft). The tip is the PR's head.
- **Base:** `55f646d` (`origin/main`). Not stacked.
- **State: not finished.** No hosted build had completed when this was written. See "Unverified".

## What changed

- `scripts/ci/ctest_report.py run` starts ctest with a TEMP folder of its own, clears old results and settings, can retry failures while keeping the first attempt, and checks the required opt-in tests. `scripts/build.ps1 -Test` and both viewer jobs in `build.yml` use it.
- `cmake/TestLabels.cmake` gives every test its own settings and QML cache folder.
- `tests/budget_assert_selftest.cpp` and `cmake/BudgetSelfTest.cmake`: the self-test, strict and advisory.
- The report used to count a program that ctest couldn't find as passed, because CTest 4 logs "Test Passed." for it. That is fixed.
- The four notes of `INTEGRATE-2-REVIEW.md`: three in `scripts/performance-cores.ps1`, the fourth in `docs/TESTING.md`.

## Grant check

All changed files are in the queue row's grant, except these:

- Granted later by the lead: `scripts/performance-cores.ps1`, `scripts/ci/test_ctest_report.py`, `tests/folder_tree_tests.cpp`.
- Named in the brief: this handoff and `docs/verification/GATE-HERMETIC/README.md`.

## How the hosted job proves that the opt-in tests ran

They no longer run on the gate PC by default. The hosted Windows `viewer` job runs with `--opt-in require`:

- The "Tests" step log and the run summary have the line `required opt-in tests: 3 ran, 0 skipped`.
- Under it, each test is named: `copy_move` `CopyMoveTests::testOverwriteMoveCrossVolume: ran`, and `file_operation_service` `realTrashSmoke: ran` and `realTrashLockedFileStays: ran`.
- "Ran" needs a `PASS` or `FAIL!` line for that function in the result file of the same run; old result files are deleted first. A skip or a missing line fails the job.
- The result files are in the artifact `viewer-windows-tests-<run>-<attempt>`.

**No hosted run has shown this line yet.**

## Test output

Targeted run on this PC, through the new runner:

```
1/7 Test  #9: folder_tree ......................   Passed   10.95 sec
2/7 Test #15: file_operation_service ...........   Passed    1.29 sec
3/7 Test #30: filter ...........................   Passed    2.93 sec
4/7 Test #32: io_scheduler .....................   Passed    0.31 sec
5/7 Test #36: copy_move ........................   Passed    1.77 sec
6/7 Test #72: budget_selftest_strict ...........   Passed    0.07 sec
7/7 Test #73: budget_selftest_advisory .........   Passed    0.04 sec
required opt-in tests: 0 ran, 0 skipped, 3 not run here
```

Across that run and four runs of five UI tests, nothing changed in the `*_tests*` folders of local application data. `python scripts/ci/test_ctest_report.py`: 24 tests, OK.

`build.ps1 -Test` was tried in PowerShell 7 and 5.1 on a scratch copy with the configure and build lines removed and a stand-in test list: `-RetryFailed` and a filtered run in both, `-OptIn require` in 7 only.

**Time.** Five UI tests (`pathbar_ui`, `layout_presets_ui`, `command_routing`, `high_contrast_ui`, `literal_text_ui`), new empty caches against kept caches:

| | Empty caches (this change) | Kept caches |
| --- | --- | --- |
| Pair 1 | 80.2 s | 77.2 s |
| Pair 2 | 85.8 s | 78.4 s |

That is 3 to 7 s for five tests, runner included. Pair 2 is noisy: most of its difference is in two tests. With about 17 UI tests, the whole suite would gain roughly 10 to 25 s. That is an estimate, not a measurement. Budget tests were not measured.

## Fail-before evidence

| Check | Broken on purpose | Result |
| --- | --- | --- |
| Settings folder per test | `filter_tests` without the CTest variables | writes to `%LOCALAPPDATA%\filter_tests` |
| Guard in `folder_tree_tests` | the file from `main`, with the CTest variables | writes to `%LOCALAPPDATA%\folder_tree_tests` |
| Settings reset per run | plain `ctest` | the changed setting is still there; after the runner it is gone |
| Budget self-test, strict | macro never fails | `budget_selftest_strict` fails |
| Budget self-test, advisory | macro never warns | `budget_selftest_advisory` fails |
| Opt-in rule | variable unset with `require`; variable set to a folder on the same volume | exit code 1 both times |

The unit tests were run against eleven broken copies of the runner, and each one was caught: no own TEMP, settings not cleared, old results kept, first attempt not kept, settings kept for the retry, skip ignored, missing program counted as passed, links followed, another folder deleted, TEMP inside the checkout allowed, retry result ignored.

## Decisions taken

- **Opt-in tests (changed acceptance, lead decision).** They are required in the hosted Windows `viewer` job. On the gate PC they are named "not run here" while their variable is unset; if it is set and the test still skips, the gate fails. `GLANCELOT_TRASH_SMOKE` is no longer set in `windows-gate.yml`, because it would use the owner's Recycle Bin. `-OptIn require` makes them mandatory.
- **No retry in the gate.** `-RetryFailed` is a switch for local runs.
- **One cache folder per test,** not per build directory, because the measured cost is small. The pipeline cache has no path setting, so it is off in tests.
- **The runner is in `ctest_report.py`,** so Windows and Linux share one implementation.
- **A TEMP folder that can't be deleted** is a warning with its path, not a failure.

## Unverified

- **Hosted CI.** The Windows, Linux and core jobs had not finished. The full suite has not run with this change anywhere.
- **The real-trash tests on a hosted runner.** They have not run there before.
- **The virtual disk** that `build.yml` creates when the hosted image has no second drive. Commit `9dbc7f9` forced it as a trial and the next commit removes that. No result was read.
- **The two consecutive full gates:** steps in [the README](../verification/GATE-HERMETIC/README.md). Its helper and setting steps were tried with two tests.
- **Crash dialogs.** ctest starts tests with Windows' default error mode. This change adds nothing that crashes, and doesn't change that mode.

## Open questions for the lead

None.
