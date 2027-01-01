# PARALLEL-TESTS handoff

Written for: the lead and the fresh-context reviewer. Implementer: a Claude Code (Opus) subagent of the lead. It did not review this packet.

**Nothing has been measured yet.** No test of the app has run with this change. Every saving below is calculated from earlier runs. The measured times go into `docs/verification/PARALLEL-TESTS/`, in the evidence PR: a commit for them here would change the gated head.

| | |
| --- | --- |
| Branch | `lead/parallel-tests`, PR 140 (draft) |
| Base | `d3abeefe`; `main` at `34293cb9` (batch 18) is merged in |
| Code tip | `dec248de`, the merge of `main`; after it only this document |
| Review diff | `git diff 34293cb9..<tip>`: everything of this packet, and nothing of `main` |

## What changed

The full suite runs up to three tests at a time, the long ones first. Then the tests that measure time run alone, one by one.

- **The number** is in `scripts/ci/ctest_report.py run`: `--jobs`, by default 3. `scripts/build.ps1 -Test` takes the default, and `-TestJobs N` changes it. The Dockerfile now calls the same script, because Python and `scripts` are in that stage. Its test step first makes `test-home` and `Testing` anew: they come from an earlier step, and overlayfs refuses to rename such a folder (`EXDEV`), which the script does before it empties them (finding B-1 of the review). The script refuses `-j` and `--parallel` among the ctest arguments.
- **The hosted jobs use 2:** both viewer jobs, and the on-request Windows job of `windows-gate.yml`. They have 4 vCPUs, half of what a gate machine has.
- **One at a time for a targeted run:** `ctest_report.py run --build-dir <build> --jobs 1 -- -R <tests>`. For the full suite: `scripts/build.ps1 -Test -TestJobs 1`.
- **`gate_scope.py`** asks for Docker when only `ctest_report.py` changes, because the image build runs the tests through it.
- **`docs/TESTING.md`** has a table that says when a new test needs a lock or a higher limit.
- **The order** is in `cmake/TestLabels.cmake`. Tests with the label `budget` or the new option `ALONE` get `RUN_SERIAL` and the lowest `COST`. A table gives each test of 20 s or more its seconds as `COST`. A new long test sets its own `COST` next to `add_test`.
- **A run that ends early is red.** Every selected test must have started, as before. The report now also says how many registered tests the arguments left out, and its first line gives the number of skips, which each gate's evidence compares with the last gate. The script refuses to run if a `budget` test lacks `RUN_SERIAL`.
- **`--retry-failed`** runs the failed tests of both kinds once more, one at a time.
- Names and places of `LastTest.log`, `ctest-junit.xml`, the result files, the TEMP folder and the exit code are the same. No reader had to change.

## Tests that can't stand company

Two tests with the same lock never run together. Budget tests run alone anyway and are left out here.

| Lock | Tests | Why |
| --- | --- | --- |
| `drive-letters` | `copy_safety`, `asset_group` (`tests/copy_safety_test_support.hpp:137`), `file_operation_service` (`tests/file_operation_service_tests.cpp:310`), `distinct_names` (`tests/distinct_names_tests.cpp:140`), `long_paths` (`tests/long_paths_tests.cpp:347`, `:742`) | Each takes the first free letter from Z: down. At the same moment, two take the same one: a test skips, or sees the other's folder |
| `drive-letters` | `operation_journal` (`tests/operation_journal_tests.cpp:956`, `:1000`) | Needs a letter that stays unused |
| `desktop` | `recovery_process` (`scripts/verify-recovery.py:337`), `reference_pin_native` (`cmake/ReferencePinTests.cmake:30`), `own_plugins` (`tests/own_plugins_tests.cpp:174`) | Windows on the real desktop; on Linux an X server of their own |
| `large-photos` | `decode_tier` (`tests/decode_tier_tests.cpp:911`, `:1193`), `failed_open_ui` (`tests/failed_open_ui_tests.cpp:417`, `:543`) | Photos of 48 to 67 megapixels, several copies at once: over 1 GB each |

These four are short, and a busy machine could miss their limits. They run alone (`ALONE`), which makes the calculated run about 15 s longer on Windows and 9 s on Linux:

| Test | Limit |
| --- | --- |
| `platform_integration` | 2 s for a helper program: `tests/platform_integration_test_adapter.cpp:11`, `tests/platform_integration_tests.cpp:158` |
| `recovery_startup` | 3 and 5 s for a helper program: `tests/recovery_startup_tests.cpp:167`, `:189` |
| `selection_export` | 5 s for one export: `tests/selection_export_tests.cpp:552` |
| `recovery` (17 s) | 3 s for writes to the disk: `tests/recovery_tests.cpp:1033` to `:1118`; 5 s for a helper program: `:79`, `:85` |

Looked at, and no lock needed:

- **Pipes, mutexes, single-instance names, ports:** no fixed names. The one server takes any free port (`tests/literal_text_ui_tests.cpp:425`). Transfer keys are UUIDs.
- **Shared memory of the whole machine:** `stack_confirm_ui` counts segments of 12,000,000 and 11,200,000 bytes (`tests/stack_confirm_ui_tests.cpp:141`). Nobody else makes one: a scaled photo's longer side is a power of two, and no other test decodes a whole photo of that many pixels.
- **Trash:** only `file_operation_service` uses the real one.
- **Clipboard:** Qt's offscreen platform keeps it inside the process. The existing lock stays.
- **Settings and folders:** each test has its own home, and temporary names are random.
- **File watcher limits:** `fs_watch` and `fs_watch_budget` are budget tests.
- **Drive list:** `folder_tree` (`tests/folder_tree_tests.cpp:637`) reads only the first drive, and the letters are taken from the end.

**Watch list.** These limits have no `budget` label. They stay in company, because the tests are long or the limits are wide. The five runs decide. If one of them fails, look here first:

- `stack_confirm_ui_tests.cpp:239` (3.5 s), `folder_tree_tests.cpp:346` (10 s) and `:366` (3.5 s)
- `operation_journal_service_tests.cpp:1443` (5 s), `diagnostics_tests.cpp:862`, `:1080` (20 s) and `:1087` (5 s)
- `failed_open_ui_tests.cpp:864` (8 s), `b1_followup_ui_tests.cpp:156` (4.5 to 9 s), `xmp_engine_tests.cpp:343`, `:351` (10 and 20 s)
- `step_without_listing_tests.cpp:188`, `:209`, `:755` (1.9 s, the best of four), `monitor_customization_tests.cpp:268` (3.5 s) and `:375` (4.5 s)
- `tabs_recovery_tests.cpp:340` to `:371` (3 s) and `:509` to `:843` (5 s). `ALONE` would make the calculated run 52 s longer on Windows and 38 s on Linux, so it is only watched
- `scripts/verify-recovery.py:285` (12 s, `recovery_process`)
- plain `QTRY_*`, 5 s each: `layout_presets_ui`, `monitor_customization_ui`, `monitor_customization`, `reference_pin` and `filter` have the most

No test source has to change for this packet.

## Time limits

Usual time over a third of the limit (the slower of batches 16 and 17, Windows):

| Test | Usual | Limit before | Now |
| --- | --- | --- | --- |
| `folder_grid` (alone) | 300 s | 400 | 1000 |
| `tabs_recovery` | 79 s | 120 | 300 |
| `fs_watch` (alone) | 99 s | 180 | 360 |
| `fs_watch_budget` (alone) | 98 s | 180 | 360 |
| `input_ui` (alone) | 105 s | 240 | 400 |
| `stack_confirm_ui` | 204 s | 600 | 900 |
| `format` | 23 s in the hosted Windows job | 60 | 120 |
| `b1_followup_opened_ui`, and its two neighbours in the same loop | 133 s | 400 | 600 |

Just below a third, and unchanged: `decode_tier`, `failed_open_ui` (32%), `asset_group_ui` (31%), `perf_enum_ui` (30%).

## Calculated saving

From the recorded times of each test, with the real locks and order. "+25%" assumes that each test takes a quarter longer in company. Only the tests are counted, not the build.

| Machine, batch | One at a time | Three at a time | +25% | Saves |
| --- | --- | --- | --- | --- |
| Windows, 18 | 3674 s | 1742 s | 1984 s | 28 to 32 min |
| Windows, 17 | 3645 s | 1737 s | 1976 s | 28 to 32 min |
| Windows, 16 | 3388 s | 1653 s | 1870 s | 25 to 29 min |
| Linux, 18 | 2139 s | 1012 s | 1153 s | 16 to 19 min |
| Linux, 17 | 2151 s | 1026 s | 1166 s | 16 to 19 min |
| Linux, 16 | 1978 s | 957 s | 1085 s | 15 to 17 min |

- The tests that run alone are 783 s (Windows) and 463 s (Linux) of batch 17. That is the floor: `folder_grid` alone is 293 s and 213 s.
- Without the order by length, the Windows run would take about 80 s longer.
- The hosted jobs stay at two at a time. One at a time, their suites took 2975 and 2576 s (`viewer`) and 1570 and 1581 s (`linux-viewer`) in batches 16 and 17, which is less than on the gate machines. By the review's numbers, two at a time save at most 17 to 19 and 10 minutes.

## Batch 18

It is on `main` and merged in, without a conflict. The times are from its gates: [Linux](https://github.com/dvortsis/glancelot/actions/runs/53074906990), 114 tests in 2139 s, and [Windows](https://github.com/dvortsis/glancelot/actions/runs/53083930805), 117 tests in 3674 s, one at a time. None of its new or changed programs needs a lock:

| Test | Labels and cost | Windows | Linux | Limit | Why no lock |
| --- | --- | --- | --- | --- | --- |
| `animation_stream` (new) | `fast`, `COST 62` | 64 s | 52 s | 240 s | Starts no process and opens no window. Its pictures have at most 1920 × 1080 pixels, and the test sets the memory limits. Its one time check has only a lower bound |
| `animation_visibility_ui` (new) | `ui process` | 9 s | 5 s | 120 s | Offscreen, one small GIF, waits with room |
| `open_in_file_manager_ui` (new) | `process` | 4 s | 1 s | 120 s | The file manager is a stand-in, and the one child process gets 10 and 20 s |
| `step_without_listing` (changed) | `native process`, cost 71 | 65 s | 69 s | 300 s | Only the direction of two steps changed |
| `platform_integration` (changed) | `native process`, `ALONE` | 4 s | 1 s | 30 s | Runs alone. The new rows use a stand-in shell and folders of their own |
| `platform_terminal_launch` (changed) | `fast` | 3 s | under 1 s | 30 s | Copies one program less |

I compared all 117 tests with the recorded times: each one of 20 s or more has a cost or runs alone, and none takes more than a third of its limit. The one cost that is well off is `own_plugins`, 48 for 38 s. Only the order counts, so it stays.

**D1B changes this.** There `animation_stream` starts decoder processes, and took 133 s beside two large tests in a targeted Linux run. That is 55% of its limit: with D1B the line should be at least `TIMEOUT 400 COST 133`. Its time on Windows is not known, so check it there. It still needs no lock.

## Measurement plan

Nothing of this has run. The lead decided on one build per machine and five suites in the same job, not five complete gates.

- It runs through the gate machines' runners, because `recovery_process` and `reference_pin_native` need the desktop session of the Windows runner.
- The change for it is a patch for the throw-away branch `gate/parallel-measure`, which only the lead pushes. It is not in this PR. Its jobs are called "not a gate", and pushing the branch starts nothing.
- Windows: the gate's own steps, one `scripts/build.ps1` without `-Test`, then five suites in the same process. Linux: the build stage of the image, where the test step runs the suite five times, and the results are copied out.
- The first red run ends the job. Its failed tests then run once more, one at a time. If they pass, company was the cause, and the test needs a lock, `ALONE` or more room.
- `ctest_report.py` empties the tests' settings and cache folders before each suite, so the later suites start as clean as the first. Only the system's file cache is warm.
- Each run keeps its log, `LastTest.log`, JUnit file, QTest files and free memory every 5 seconds.
- A script compares them with batch 18. It names a red run, a missing test, a skip that batch 18 didn't have (a lost drive letter shows only there), a test that is slower by half and by 5 s, one over a third of its limit, and less than 2 GB of free memory. It also checks that there are five runs, and that the job itself said green. For Linux, batch 18 kept no list of skips, so there the runs are compared with each other.

| | Linux | Windows |
| --- | --- | --- |
| One build and the rest, as in batch 18 | 31 min | 40 min |
| Five suites, calculated | 84 to 96 min | 145 to 165 min |
| Together | about 2 h | 3 h 5 min to 3 h 25 min |

Before that, the PR is marked ready, on a head without `[skip ci]`: the hosted `viewer` and `linux-viewer` jobs are the first to configure the CMake lines of the viewer's tests, and the only check of two at a time.

## Tests

`python scripts/ci/test_ctest_report.py` with the real ctest 4.4.4, on Windows:

```text
Ran 52 tests in 121.112s
OK (skipped=2)
```

The two skipped ones are about file modes on Linux, and were there before. Hosted, on `2e1a7638` ([run 53067378644](https://github.com/dvortsis/glancelot/actions/runs/53067378644)): `guard`, both `core` jobs and `fuzz-smoke` passed. The `core` jobs configure `cmake/TestLabels.cmake`. Nothing hosted has run on the commits after it. `ci-ok` is red on a draft by design.

`python scripts/ci/test_gate_scope.py`: 13 tests, OK. With the old list of paths, `test_new_places_and_names` fails.

**Fail-before evidence.** Without the number of skips in the report's first line, `test_the_first_line_counts_every_skipped_function_and_row` fails (new), and so do two older tests that check that line. Seven more tests are new. Each change below was made alone in a copy, and made these tests fail:

| Change | Fails |
| --- | --- |
| `--jobs` is not passed on | `test_three_run_at_a_time_...`, `test_the_long_ones_start_first_...`, `test_failures_of_both_kinds_...` |
| `CTestCostData.txt` of the last run stays | `test_the_long_ones_start_first_...` |
| Tests that never started are not counted | `test_a_run_that_ends_before_the_ones_alone_is_red` |
| The retry runs several at a time | `test_failures_of_both_kinds_...` |
| A `budget` test without `RUN_SERIAL` is accepted | `test_a_test_that_measures_time_must_be_set_to_run_alone` |
| `-j` after the `--` is accepted | `test_the_number_at_a_time_has_one_place` |
| `--jobs 0` is accepted | `test_the_number_at_a_time_has_one_place` |
| The left-out tests are not named | `test_a_selection_is_named` |
| No `RUN_SERIAL` in the test list | `test_three_run_at_a_time_...`, `test_a_run_that_ends_before_...` |
| No lowest `COST` for the ones alone | `test_three_run_at_a_time_...` |
| No `COST` for the long ones | `test_the_long_ones_start_first_...` |

One existing test now passes `--jobs 1`: it checks `--stop-on-failure`, and its two tests would start together.

**Cancellation and failure:** ctest ends early with exit code 0, ctest crashes, `--stop-on-failure`, failures of both kinds with a retry, a program that is missing.

## Unverified

- All times in company, memory use, and whether any test fails in company.
- The CMake lines of the viewer's tests: only hosted `viewer` and `linux-viewer`, or a gate, configure them.
- The patch for the measurement on the machines. Its script and the comparison were tried with small stand-ins.
- The test step of the Dockerfile, with the fix of B-1, and `-TestJobs` of `scripts/build.ps1`: written, not run. On the Linux gate machine, a small image ran that step on a stand-in build folder, and it passed there.

## Grant check

`git diff --name-only 34293cb9..<tip>`: `.github/workflows/build.yml`, `.github/workflows/windows-gate.yml`, `CMakeLists.txt`, `Dockerfile`, fourteen `cmake/*.cmake` files, `docs/CI-GATE-RUNNER.md`, `docs/TESTING.md`, `scripts/build.ps1`, `scripts/ci/ctest_report.py`, `scripts/ci/test_ctest_report.py`, `scripts/ci/gate_scope.py`, `scripts/ci/test_gate_scope.py` and this document. All are granted; the lead added `windows-gate.yml` and the `gate_scope.py` files later. In `CMakeLists.txt` and four of the `cmake` files, `TIMEOUT` changed too: the grant names only labels and locks, but point 3 of the task orders it.

## Decisions taken

- **One ctest run, not two.** `RUN_SERIAL` with the lowest `COST` gives the same two phases. Two runs would each overwrite `LastTest.log` and the JUnit file, which `windows-gate.yml` copies by name. And `red_runs.py` takes a log with "100% tests passed" as green, which the first phase alone would print. CTest 3.28 and 4.2 both start the tests in this order (read in their source), and the test above shows it on 4.4.4.
- **The budget tests start last, not first**, as the task says. A budget test that failed last time would start first, so the script deletes `CTestCostData.txt`.
- **Seconds in a table**, not in ctest's own file, because build folders are often new.
- **The retry runs one at a time**, so that it says whether company was the cause.

## After the review

The review (`docs/verification/PARALLEL-TESTS-REVIEW.md` on `claude/review-parallel-tests`) asked for changes at `91fb9c58` and approved `abecb903`. A small check on the Linux gate machine showed B-1 and its fix in the image build.

After `abecb903` there are the merge of `main`, `COST 62` for `animation_stream`, and this document. To see that without what `main` brought: `git diff 34293cb9..<tip>` beside `git diff d3abeefe..abecb903`, or `git show --remerge-diff` of the merge.

## Open questions for the lead

None that hold up the review. For later: on the branch of B2-SLIM-B3, `restart_report_ui` takes 134 s with a limit of 300 s, which is over a third. It should get 450 s and `COST 134`.
