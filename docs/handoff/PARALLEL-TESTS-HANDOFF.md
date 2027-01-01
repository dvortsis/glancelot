# PARALLEL-TESTS handoff

Written for: the lead and the fresh-context reviewer. Implementer: a Claude Code (Opus) subagent of the lead. It did not review this packet.

**Nothing has been measured yet.** No test of the app has run with this change. Every saving below is calculated from earlier runs.

| | |
| --- | --- |
| Branch | `lead/parallel-tests`, PR 140 (draft) |
| Base | `d3abeefe` (`origin/main`), nothing merged in |
| Code tip | `72a26b0a`; after it only this document |
| Review diff | `git diff d3abeefe..<tip>` |

## What changed

The full suite runs up to three tests at a time, the long ones first. Then the tests that measure time run alone, one by one.

- **The number** is in `scripts/ci/ctest_report.py run`: `--jobs`, by default 3. `scripts/build.ps1 -Test` takes the default, and `-TestJobs N` changes it. The Dockerfile now calls the same script, because Python and `scripts` are in that stage. The script refuses `-j` and `--parallel` among the ctest arguments.
- **The hosted viewer jobs use 2.** They have 4 vCPUs, half of what a gate machine has.
- **The order** is in `cmake/TestLabels.cmake`. Tests with the label `budget` or the new option `ALONE` get `RUN_SERIAL` and the lowest `COST`. A table gives each test of 20 s or more its seconds as `COST`. A new long test sets its own `COST` next to `add_test`.
- **A run that ends early is red.** Every selected test must have started, as before. The report now also says how many registered tests the arguments left out. The script refuses to run if a `budget` test lacks `RUN_SERIAL`.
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

These three are short, and a busy machine could miss their limits. They run alone (`ALONE`), which costs 4.5 s on Windows:

| Test | Limit |
| --- | --- |
| `platform_integration` | 2 s for a helper program: `tests/platform_integration_test_adapter.cpp:11`, `tests/platform_integration_tests.cpp:158` |
| `recovery_startup` | 3 and 5 s for a helper program: `tests/recovery_startup_tests.cpp:167`, `:189` |
| `selection_export` | 5 s for one export: `tests/selection_export_tests.cpp:552` |

Looked at, and no lock needed:

- **Pipes, mutexes, single-instance names, ports:** no fixed names. The one server takes any free port (`tests/literal_text_ui_tests.cpp:425`). Transfer keys are UUIDs.
- **Shared memory of the whole machine:** `stack_confirm_ui` counts segments of 12,000,000 and 11,200,000 bytes (`tests/stack_confirm_ui_tests.cpp:141`). Nobody else makes one: a scaled photo's longer side is a power of two, and no other test decodes a whole photo of that many pixels.
- **Trash:** only `file_operation_service` uses the real one.
- **Clipboard:** Qt's offscreen platform keeps it inside the process. The existing lock stays.
- **Settings and folders:** each test has its own home, and temporary names are random.
- **File watcher limits:** `fs_watch` and `fs_watch_budget` are budget tests.
- **Drive list:** `folder_tree` (`tests/folder_tree_tests.cpp:637`) reads only the first drive, and the letters are taken from the end.

**Watch list.** These limits have no `budget` label. They stay in company, because the tests are long or the limits are wide. The five runs decide:

- `stack_confirm_ui_tests.cpp:239` (3.5 s), `folder_tree_tests.cpp:346` (10 s) and `:366` (3.5 s)
- `operation_journal_service_tests.cpp:1443` (5 s), `diagnostics_tests.cpp:862`, `:1080` (20 s) and `:1087` (5 s)
- `failed_open_ui_tests.cpp:864` (8 s), `b1_followup_ui_tests.cpp:156` (4.5 to 9 s), `xmp_engine_tests.cpp:343`, `:351` (10 and 20 s)
- `step_without_listing_tests.cpp:188`, `:209`, `:755` (1.9 s, the best of four), `monitor_customization_tests.cpp:268` (3.5 s) and `:375` (4.5 s)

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
| `b1_followup_opened_ui`, and its two neighbours in the same loop | 133 s | 400 | 600 |

Just below a third, and unchanged: `format`, `decode_tier`, `failed_open_ui` (32%), `asset_group_ui` (31%), `perf_enum_ui` (30%).

## Calculated saving

From the recorded times of each test, with the real locks and order. "+25%" assumes that each test takes a quarter longer in company. Only the tests are counted, not the build.

| Machine, batch | One at a time | Three at a time | +25% | Saves |
| --- | --- | --- | --- | --- |
| Windows, 17 | 3645 s | 1726 s | 1966 s | 28 to 32 min |
| Windows, 16 | 3388 s | 1642 s | 1861 s | 25 to 29 min |
| Linux, 17 | 2151 s | 1018 s | 1159 s | 17 to 19 min |
| Linux, 16 | 1978 s | 949 s | 1078 s | 15 to 17 min |

- The tests that run alone are 766 s (Windows) and 451 s (Linux) of batch 17. That is the floor: `folder_grid` alone is 293 s and 213 s.
- Without the order by length, the Windows run would take about 80 s longer.
- Two at a time would take 60% of the time with the gate machines' numbers. The hosted machines are slower, and have no record here.

## Measurement plan

Nothing of this has run. It uses the real gate, because `recovery_process` and `reference_pin_native` need the desktop session of the Windows runner, which a remote session doesn't have.

1. Mark the PR ready. `viewer` and `linux-viewer` are the first to configure the CMake lines of the viewer's tests, and the only check of two at a time. Go on only if both are green without a retry, or the retry is a known flake.
2. Push the same commit to a `gate/` branch.
3. Linux: five times in a row `gh workflow run windows-gate.yml --ref gate/<name> -f part=linux`, each after the one before. About 20 minutes of tests each, plus the image build.
4. Windows, when the user has started the machine: the same with `-f part=windows`. About 30 to 35 minutes of tests each, plus the build.
5. Meanwhile, a sample of free memory every 10 seconds.
6. Stop at the first red run. Run its failed tests alone on the same commit. If they fail there too, company isn't the cause.

The lead has a script for one machine's five runs that stops at a red one, and one that compares:

- the tests that ran in each run against batch 17: none missing, all passed;
- each test's time against batch 17 and its limit: slower by half, or over a third of the limit, is listed;
- the skipped functions against batch 17 (Windows) and between the five runs. A lost drive letter shows only there;
- the total against the calculation, and the least free memory, which should stay above 2 GB.

If a test fails only in company, it gets a lock if it shares something, or `ALONE` or more room if a limit was missed.

## Tests

`python scripts/ci/test_ctest_report.py` with the real ctest 4.4.4, on Windows:

```text
Ran 51 tests in 109.056s
OK (skipped=2)
```

The two skipped ones are about file modes on Linux, and were there before. Hosted, on `1a36ac6f` ([run 53066517461](https://github.com/dvortsis/glancelot/actions/runs/53066517461)): `guard` on Linux 51 tests, OK; `core (windows-2022)` 51 tests, OK (skipped=2). Both `core` jobs also configured `cmake/TestLabels.cmake` and passed their 5 tests. `ci-ok` is red on a draft by design.

**Fail-before evidence.** Seven tests are new. Each change below was made alone in a copy, and made these tests fail:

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
- The Dockerfile line and `-TestJobs` of `scripts/build.ps1`: written, not run.

## Grant check

`git diff --name-only d3abeefe..<tip>`: `.github/workflows/build.yml`, `CMakeLists.txt`, `Dockerfile`, thirteen `cmake/*.cmake` files, `docs/CI-GATE-RUNNER.md`, `docs/TESTING.md`, `scripts/build.ps1`, `scripts/ci/ctest_report.py`, `scripts/ci/test_ctest_report.py` and this document. All are granted. In `CMakeLists.txt` and four of the `cmake` files, `TIMEOUT` changed too: the grant names only labels and locks, but point 3 of the task orders it.

## Decisions taken

- **One ctest run, not two.** `RUN_SERIAL` with the lowest `COST` gives the same two phases. Two runs would each overwrite `LastTest.log` and the JUnit file, which `windows-gate.yml` copies by name. And `red_runs.py` takes a log with "100% tests passed" as green, which the first phase alone would print. CTest 3.28 and 4.2 both start the tests in this order (read in their source), and the test above shows it on 4.4.4.
- **The budget tests start last, not first**, as the task says. A budget test that failed last time would start first, so the script deletes `CTestCostData.txt`.
- **Seconds in a table**, not in ctest's own file, because build folders are often new.
- **The retry runs one at a time**, so that it says whether company was the cause.

## Open questions for the lead

1. The on-request hosted job in `windows-gate.yml` calls `scripts/build.ps1` without a number, so it runs three at a time on 4 vCPUs. `-TestJobs 2` there fixes it.
2. The image build now needs `scripts/ci/ctest_report.py`, but `scripts/ci/gate_scope.py` doesn't list it. A change to only that file would not ask for Docker. It belongs in `IMAGE_PATHS`.
3. The queue wants the measured times in this handoff. A commit for them would change the gated head. The evidence PR can carry them.
