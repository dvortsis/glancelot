# GATE-HERMETIC handoff

- **Branch:** `claude/gate-hermetic`, PR 73. The tip is the PR's head.
- **Base:** `55f646d` (`origin/main`). Not stacked. `main` is merged in up to `88a6479`; the one conflict, with `7a75bc0`, two neighbouring include lines in `CMakeLists.txt`, keeps both.
- **State: fixed after review, waiting for the re-review.** All hosted jobs passed on `068b29a`, the runner fixes (run [51397402374](https://github.com/dvortsis/glancelot/actions/runs/51397402374)): Windows 78 tests, Linux 77, no retries, `3 ran, 0 skipped`. After it come the `pathbar_ui` fix and the merge of `main`.

## What changed

- `scripts/ci/ctest_report.py run` starts ctest with a TEMP folder of its own, clears old results and settings, can retry failures while keeping the first attempt, and checks the required opt-in tests. `scripts/build.ps1 -Test` and both viewer jobs in `build.yml` use it.
- `cmake/TestLabels.cmake` gives every test its own settings and QML cache folder.
- `tests/budget_assert_selftest.cpp` and `cmake/BudgetSelfTest.cmake`: the self-test, strict and advisory.
- The report used to count a program that ctest couldn't find as passed, because CTest 4 logs "Test Passed." for it. That is fixed.
- The four notes of `INTEGRATE-2-REVIEW.md`: three in `scripts/performance-cores.ps1`, the fourth in `docs/TESTING.md`.

## Grant check

All changed files are in the queue row's grant, except these:

- Granted later by the lead: `scripts/performance-cores.ps1`, `scripts/ci/test_ctest_report.py`, `tests/folder_tree_tests.cpp`, `tests/pathbar_ui_tests.cpp`.
- Named in the brief: this handoff and `docs/verification/GATE-HERMETIC/README.md`.

## How the hosted job proves that the opt-in tests ran

They no longer run on the gate PC by default. The hosted Windows `viewer` job runs with `--opt-in require`:

- The "Tests" step log and the run summary have the line `required opt-in tests: 3 ran, 0 skipped`.
- Under it, each test is named: `copy_move` `CopyMoveTests::testOverwriteMoveCrossVolume: ran`, and `file_operation_service` `realTrashSmoke: ran` and `realTrashLockedFileStays: ran`.
- "Ran" needs a `PASS` or `FAIL!` line for that function in the result file of the same run; old result files are deleted first. A skip or a missing line fails the job.
- The result files are in the artifact `viewer-windows-tests-<run>-<attempt>`.

From the `viewer` log of run 51357433785, on `e3c502a`:

```
Second volume: D:\
100% tests passed, 0 tests failed out of 78
Total Test time (real) = 1455.58 sec
78 tests, 0 failed, 0 passed only on a retry.
required opt-in tests: 3 ran, 0 skipped
- `copy_move` CopyMoveTests::testOverwriteMoveCrossVolume: ran
- `file_operation_service` FileOperationServiceTests::realTrashSmoke: ran
- `file_operation_service` FileOperationServiceTests::realTrashLockedFileStays: ran
```

If an image ever has no second volume, the setup step stops the job with one sentence that says what to do. That was tried on this PC with a free-space limit no drive meets:

```
THROWS: This runner image has no second local volume for the cross-volume test: use an image that has one, or add a step here that creates one.
```

## `pathbar_ui`: the test was wrong, not the app

`breadcrumbsJumpToAncestors` clicked the middle of the parent folder's breadcrumb. The bar (263 px wide, starting at x = 8) shows the end of the path, so a longer name pushes that middle out on the left. Measured through ctest, with the old test:

| Length of the TEMP folder's name | Parent in the bar | Click at window x | Result |
| --- | --- | --- | --- |
| 1 | 22 to 66 | 52 | passes |
| 12 | -56 to 65 | 13 | passes |
| 17 | -86 to 70 | 0, left of the bar | fails |
| 23 | -134 to 64 | -27 | fails |

A click on the part that shows opens the folder at every length tried. A parent that is wholly scrolled out comes back by dragging the bar. So a visible breadcrumb always works, and `ui/FolderTree.qml` is unchanged.

The test now makes folders with names of its own (short, middle scrolled out, wholly scrolled out), waits until the bar is laid out, drags if it has to, and clicks the part that shows. It no longer depends on TEMP.

The old test also took its position 50 ms after the tree appeared, and in one measurement the bar wasn't laid out at first. That may explain the one failure on Linux in run 51357433785, but it isn't proven.

## Fixes after the review (`GATE-HERMETIC-REVIEW.md`)

- **Deletes.** Before the first ctest starts, and again before each round of deletes, every path is checked from the build directory down. A link or junction on the way, a path outside, or a folder without the marker `.glancelot-test-run` fails the run before anything is deleted. Links inside a folder are removed, never followed. The check comes before the first ctest because even `ctest -N` rewrites `LastTest.log`, through a junction too.
- **A folder swapped for a link between the check and the delete.** `test-home` and `Testing` get a new random name first, are checked again under it, and only then is anything in them deleted; afterwards they get their name back. The whole top folder is renamed, not the one to delete in it: renaming `test-home/<test>` through a junction would move the outside folder in. Result files must lie directly in the build directory. The test swaps the folder right before the rename, and right before the delete.
- **Tests that never ran.** No test selected, a selected test that never started in the first attempt, and a passed test without proof (see round 2) all fail, with and without `--retry-failed`. Selected means what `ctest -N` lists for the same arguments.
- **The two changes that weren't caught** (the link check in `remove_tree`, first results copied instead of moved) now have tests.
- **Non-blocking notes:** the runner's tests also run on Windows in CI (`core`); a test missing from a `-CoreOnly` build is named as that; a disabled test no longer counts as failed. Not changed: a read-only file outside that a test hard-links into TEMP loses its read-only flag. The file itself survives.

## Fixes after round 2 (`GATE-HERMETIC-REVIEW-R2.md`)

- **The build folder or its parent swapped for a link.** The runner makes the build folder its working directory while it deletes, checks once that it is still the same folder, and uses relative paths. Windows then refuses the swap. On Linux the swap works, but the deletes stay in the original folder; `shutil.rmtree` uses `dir_fd` there. The remaining limit is in the script's description.
- **Wrong passes.** A passed test needs a `Totals:` line that counts no failure; a test marked `WILL_FAIL` needs one that does. Twelve programs without QTest are listed in `NO_QTEST`; any other test without a result file fails. The run also fails whenever its report counts a failed test, whatever ctest returned.
- **Tests** for result files in a subfolder and for a retry after another exit code than 8.
- **Removed:** the script's own delete loop, the marker-last order, the `realpath` comparison per path, a doubled check, and `--no-tests=error`. A folder on Linux that nobody may read is no longer forced open; the run then warns or stops.

| Broken on purpose | Result |
| --- | --- |
| `c3544b8`, build folder or parent swapped before any of four steps | all eight cases fail |
| `c3544b8`, no `Totals:` line, a counted failure, unknown program, retry that does nothing but returns 0 | exit 0, tests fail |
| Subfolder rule off; retry after any exit code; `Totals:` not needed; count ignored; unknown program accepted; failed test not counted | each caught |

The swap test also passed under Linux (WSL), where the swap really happens. **Not verified here:** that all QTest programs write `Totals:`; the hosted viewer jobs on this head show it.

## Fixes after round 3 (`GATE-HERMETIC-REVIEW-R3.md`)

The reviewer's two tests and the change to the error handler are taken over as written. Two Linux tests for the handler are mine: links and a hard link in a read-only folder, and a read-only TEMP. The limit for Linux mounts is in the script's description (lead decision).

| Broken on purpose | Windows | Linux (WSL) |
| --- | --- | --- |
| Build folder not compared with the original | caught | caught |
| `..` and absolute paths allowed | caught | needs ctest, not run |
| Handler of `ff6e909` | tests skipped | both handler tests fail |
| Handler of `ff6e909` without its link check | tests skipped | caught: a folder outside goes from `0755` to `0700` |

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

Across that run and four runs of five UI tests, nothing changed in the `*_tests*` folders of local application data. `python scripts/ci/test_ctest_report.py`: 44 tests, OK (2 are for Linux only), on this PC with junctions. The hosted `guard` job runs them with symlinks.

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

After the review, the new unit tests were run against the reviewed runner (`9c21d70`): 11 failures and 11 errors, counting subtests. Eleven more broken copies were each caught: link checks off, marker check off, no check before the first ctest, result files not checked, `remove_tree` following a link, first results left in place, not-started tests ignored, only the retry looked at, empty results accepted, disabled tests counted, inner links followed.

The swap test fails without the second check, without the rename, and without both.

`build.ps1 -Test -Package` on a scratch copy without configure and build, in PowerShell 7 and 5.1:

| Test list | Reviewed runner | Now |
| --- | --- | --- |
| One good test | exit 0, packages | exit 0, packages |
| Empty, no `CTestTestfile.cmake`, or a filter that matches nothing (also with `-RetryFailed`) | exit 0, packages | exit 1, no packaging |

`pathbar_ui` on this PC through ctest, with TEMP folder names of 1, 12, 17 and 40 characters: all three rows pass each time. With the old click on the breadcrumb's middle, and no drag:

```
PASS   : breadcrumbsJumpToAncestors(short names)                      68 of 68 px visible
FAIL!  : breadcrumbsJumpToAncestors(parent's middle scrolled out)     83 of 356 px visible
FAIL!  : breadcrumbsJumpToAncestors(parent scrolled out)              0 of 132 px visible
```

## Decisions taken

- **CMake still empties `test-home` at configure.** The reviewer showed that it removes a junction there without touching the target.

- **Opt-in tests (changed acceptance, lead decision).** They are required in the hosted Windows `viewer` job. On the gate PC they are named "not run here" while their variable is unset; if it is set and the test still skips, the gate fails. `GLANCELOT_TRASH_SMOKE` is no longer set in `windows-gate.yml`, because it would use the owner's Recycle Bin. `-OptIn require` makes them mandatory.
- **No retry in the gate.** `-RetryFailed` is a switch for local runs.
- **One cache folder per test,** not per build directory, because the measured cost is small. The pipeline cache has no path setting, so it is off in tests.
- **The runner is in `ctest_report.py`,** so Windows and Linux share one implementation.
- **No virtual disk as a stand-in for a second volume (lead decision).** An earlier version of `build.yml` created one; it was removed because it was never proven.
- **A TEMP folder that can't be deleted** is a warning with its path, not a failure.

## Unverified

- **Hosted CI on the last commit.** The results above are from the commit before it.
- **The full suite with strict budgets,** which only the gate runs.
- **The cause of the one `pathbar_ui` failure on Linux** above.
- **The two consecutive full gates:** steps in [the README](../verification/GATE-HERMETIC/README.md). Its helper and setting steps were tried with two tests.
- **Crash dialogs.** ctest starts tests with Windows' default error mode. This change adds nothing that crashes, and doesn't change that mode.

## Open questions for the lead

None.
