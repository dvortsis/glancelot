# PARALLEL-TESTS review: PR 140

**Verdict: APPROVED at `abecb90377b7783d7a2e2bb7cc59166a9e03d565`.** The blocking finding is fixed, and so are the notes that needed a change. The measurement on both gate machines, the first hosted runs and the full gate are still open. See "Confirmation of the fixes".

**First round, at `91fb9c587389a338563967cbc163a65c06d1a524`: CHANGES REQUIRED.** One finding blocked: the new test line of the Dockerfile should stop every image build before the first test. That is red, not falsely green. I found no way in which a red, missing, crashed or timed-out test now reads as green. Everything else is a note.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this packet.
- **Reviewed:** `git diff d3abeefe 91fb9c58`, the handoff, and the lead's files for the measurement (`measure.patch`, `compare.py` and its test, `batch18-cost.patch`).
- **Run by me:** `test_ctest_report.py` with ctest 4.4.4 on Windows (51 tests, OK, 2 skipped), `test_gate_scope.py` (13, OK), `test_compare.py` (10 of 10). Nothing was built, and no test of the app ran. The rest is from reading the code, CTest's source and earlier logs.
- **Open for the lead:** the measurement. It is not a reason against the code.

## Confirmation of the fixes

Reviewed: `git diff 91fb9c58 abecb903`, by reading, the same reviewer, and the lead's changed files for the measurement.

| Point | Fix | Confirmed |
| --- | --- | --- |
| B-1, `test-home` in the image build | The test step makes `test-home` and `Testing` anew in the same `RUN`. `set -eu` stops the build if a copy fails, and the script is still the last command, so its exit code decides | Yes. The lead ran a small image on the Linux gate machine at `abecb903`: renaming a folder of an earlier layer fails with `EXDEV`, the old step refuses, and the new step runs both stand-in tests ("2 tests, 0 failed") |
| `measure.patch` | Made again with the same copies. Only the measuring script may fail without stopping the step; a failing copy still stops the build | Yes, and it applies to this head |
| Note 1, skips | The report's first line gives their number, and `docs/CI-GATE-RUNNER.md` tells each gate's evidence to compare it | Yes. The separate call that the workflows make gives the same number, and doesn't count old files of tests that weren't selected. On batch 17's files it counts 158, as its evidence says. Nothing reads the old wording of that line |
| Note 2, short limits | `recovery` runs alone. The others, `tabs_recovery` included, are on the watch list, with what `ALONE` would cost | Yes |
| Note 3, `format` | `TIMEOUT 120` | Yes |
| Note 4, hosted machines | The handoff has the real times | Yes |
| Note 5, `compare.py` | It wants runs 1 to 5 and a `result.txt` that starts with GREEN. Three new cases test it | Yes |

Run by me at `abecb903`: `test_ctest_report.py` (52 tests, OK, 2 skipped), `test_gate_scope.py` (13, OK), `test_compare.py` (13 of 13).

The approval covers this head. Of batch 18 I checked only the line for `animation_stream` (note 6), not the merge. A lock, limit or other code that the measurement asks for needs a look at its diff.

## Blocking in the first round

### B-1. `test-home` can't be renamed in the image build

`Dockerfile:48` runs `ctest_report.py run` in a `RUN` step of its own. Configure made `/build/test-home` in an earlier step (`Dockerfile:41`, `cmake/TestLabels.cmake:152`), so the folder is in a lower layer of the image.

The script always renames that folder before it empties it: `clear` at `scripts/ci/ctest_report.py:550`, `set_aside` at `:495`, `os.rename` at `:464`. Docker's [page about OverlayFS](https://docs.docker.com/engine/storage/drivers/overlayfs-driver/) says that renaming a folder works only if both paths are in the top layer, and otherwise gives `EXDEV`. The script then tries for 5 seconds, refuses, and ends with exit code 1. No test starts.

This comes from the code and Docker's documentation. I didn't run it. It would work only on a kernel with overlay's `redirect_dir` on, which is not something the image build may depend on. The hosted `linux-viewer` job can't show the fault, because it builds outside an image. The handoff lists this line as not run.

It blocks because this PR itself needs the Docker part of the gate (`gate_scope.py` says `docker=true`). The Linux measurement would also end at its first run, after a whole build.

**Smallest fix:** in the same `RUN` step, before the script, put a fresh copy in place of the folder:

```dockerfile
RUN set -eu; for d in test-home Testing; do if [ -e "/build/$d" ]; then cp -a "/build/$d" "/build/$d.new"; rm -rf "/build/$d"; mv "/build/$d.new" "/build/$d"; fi; done; \
    QT_QPA_PLATFORM=offscreen python3 scripts/ci/ctest_report.py run --build-dir /build -- --output-on-failure
```

- It must be the same step: a step of its own only makes another lower layer.
- Don't only delete `test-home`. The script recreates just the folders that it finds.
- Don't loosen `rename` in the script. It is part of the protection against links.
- `measure.patch` replaces this line, so it needs the same addition and has to be made again.

**Check before the long run:** a tiny image with `RUN mkdir /a` and then, as a second step, `RUN python3 -c "import os; os.rename('/a', '/b')"` shows the fault in seconds. `mv` doesn't, because it copies instead.

## Can something red read as green?

| Case | Result |
| --- | --- |
| A test that never started, or a run that ends early with exit code 0 | Red. `run_problems` compares the selected tests with those that started in the first attempt. In parallel, CTest writes a test's block to `LastTest.log` only when it ends, so a test that was still running counts as not started |
| CTest crashes | Red, and not retried: only exit code 8 is |
| Timeout, crash of a test, missing program | Red, as before |
| A test that passed without a complete QTest file | Red. The image build now has this check too, which plain `ctest` didn't |
| Retry | One at a time (`-j1`), and reported as "passed only on a retry". The gate doesn't retry |
| A `budget` test without `RUN_SERIAL`, for example in an old build folder | The script refuses to run |
| `-j` among the ctest arguments | Refused. `CTEST_PARALLEL_LEVEL` is overruled |
| Exit code | Reaches `build.ps1` through `$LASTEXITCODE`, which then throws, also with `Tee-Object`. In the Dockerfile the script is the last command of the step |
| Names and places that the workflows read | Unchanged: one `LastTest.log`, one JUnit file, the same result files |
| Skips | **Green, as before, and only named in the report.** See note 1 |

Each test has its own result file, settings and cache folder. Programs that several tests share (`b1_followup_opened_*`) have one per test name. The shared TEMP folder is safe: every name in it is random, and no test lists it.

## Order

Read in CTest 3.28.3 (the image's Ubuntu package), 3.31.6 and 4.4.4:

- The list is sorted by falling `COST`.
- A `RUN_SERIAL` test starts only if nothing else runs, and nothing starts beside it.
- Old cost data never replaces a `COST` that is set.

When nothing runs, no lock is held, so an ordinary test that is left always goes before one with cost -1. The script deletes `CTestCostData.txt`, so a fresh and a used build folder give the same order. The new tests of this order passed here on 4.4.4 and, without a skip, in the hosted `guard` job on Ubuntu 24.04.

## Locks

I searched all tests for shared names. The packet has every user of a free drive letter, and the one that needs a letter to stay free. I found no fixed pipe, port, mutex or single-instance name, and only `file_operation_service` uses the real Recycle Bin. `thumbnails` has a picture of 2000 × 1500 pixels (`tests/thumbnail_tests.cpp:296`), which looks like a clash with the segments that `stack_confirm_ui` counts. It isn't one: thumbnails come through a pipe, not through shared memory.

- **Foreground and focus:** nothing on the real desktop needs them. `reference_pin_native` waits only until its window is exposed (`tests/reference_pin_tests.cpp:640`, `:648`, `:676`), and `scripts/verify-recovery.py` looks at no window. All other UI tests are off screen, where each process has its own focus.
- **Shell windows:** `platform_terminal_launch` starts PowerShell without the lock `desktop` (`tests/terminal_launch_tests.cpp:161`), but talks to it through pipes and waits 30 and 60 s. No lock needed.
- **Memory:** on Windows the decoder's allowance depends on the PC's free memory (`src/app/decode_client.cpp:56` to `:71`). A photo that the user opened has a floor, so company mainly reduces reading ahead. Three tests on 16 GB are unmeasured; `compare.py` names a run with less than 2 GB free.
- **Watcher limits:** `fs_watch` and `fs_watch_budget` run alone. I didn't count the watchers of the other tests.

No lock costs noticeable time. `large-photos` holds 411 s in a row, and the tests in company take about 960 s. Two are wider than needed, and may stay: `desktop` for `own_plugins` on Windows, where it runs off screen, and `clipboard`, which the off-screen platform keeps inside each process.

## Time limits

None lets a hang cost hours. The highest limit that is set is 1000 s (`folder_grid`). `perf_trace`, `navigation`, `directory_listing`, `file_operations` and `pane_layout` set none, as before this PR, so CTest's 1500 s apply: 25 minutes at worst. The calculated run stays far below the 240 and 180 minutes of the gate jobs. The two hosted viewer jobs set no limit of their own, so GitHub's 360 minutes apply.

## Hosted jobs: keep two at a time

Recommendation: two, not one. The handoff says that these machines are slower and have no record. Their logs say otherwise:

| Job | Whole suite, one at a time | Of that in company | Two at a time saves at most |
| --- | --- | --- | --- |
| `viewer`, batches 16 and 17 | 2975 s, 2576 s | 2276 s, 2036 s | 17 to 19 min |
| `linux-viewer`, batches 16 and 17 | 1570 s, 1581 s | 1242 s, 1245 s | 10 min |

The Windows gate machine took 3388 s and 3645 s. Budgets only warn in the hosted jobs, and a failed test runs again alone. So a failure that only company causes becomes a visible warning, not a red check. If "passed only on a retry" becomes regular there, go back to `--jobs 1`.

## Measurement

- **Taken for a gate:** unlikely. The run and both jobs are named "not a gate", and the commit is another one than the PR's head. But `scripts/lead-merge.ps1` accepts any run URL in `local-gate`, so the protection is the name alone. Fine for a branch that is thrown away.
- **By accident:** pushing the branch starts nothing. Only a manual start on that branch does.
- **Cleaning up:** as the gate does. The Linux part makes no image.
- **A failure of the script itself** leaves no `result.txt`, and the job is red.
- **What five green runs mean:** they find tests that fail often. A test that fails in one of five runs passes all five with a chance of 33%, and one that fails in one of ten with 59%. So watch the first weeks of gates too.
- **`compare.py`** notices a test of batch 17 that vanished, and one that is missing from some runs. See note 5 for the gaps.

## Notes, not blocking

1. **A new skip stays green in every later gate.** The locks prevent the known cause, a drive letter that is taken. Compare the number of skips with the last gate in each evidence document (158 in batch 17).
2. **The watch list lacks short limits that now run in company:**
   - `tests/recovery_tests.cpp:79`, `:85` (5 s for a helper program) and `:1033` to `:1118` (3 s for writes to the disk). `recovery_startup` runs alone for the same kind of limit. `recovery` takes 17 s, so `ALONE` is cheap if it fails once.
   - `tests/tabs_recovery_tests.cpp:340` to `:371` (3 s) and `:509` to `:843` (5 s).
   - `scripts/verify-recovery.py:285` (12 s).
   - Plain `QTRY_*` waits 5 s: 59 places in `layout_presets_ui`, 32 in `monitor_customization_ui`, 31 in `monitor_customization`, 27 in `reference_pin`, 22 in `filter`.
3. **`format` breaks the new rule of a third.** It took 23 s of 60 s in the hosted Windows job (38%). `CMakeLists.txt:328`: `TIMEOUT 120`.
4. **The handoff's sentence about the hosted machines** should be corrected, see above.
5. **`compare.py` doesn't check that there are five runs,** and doesn't read `result.txt`. It also doesn't notice a test newer than batch 17 that is missing from all runs; `ctest_report.py` covers that one unless the test isn't registered.
6. **The line for batch 18** (`TIMEOUT 240 COST 62`) is right: 62 s is 26% of the limit. The note about D1B in the handoff is right too.
7. **The rule for new tests** in `docs/TESTING.md` is clear and short enough.

## Unverified

- The fix of B-1 in the complete image build. The small image showed it.
- All times, memory use and failures in company, on both gate machines and in the hosted jobs.
- How many folder watchers the tests in company hold together, against the limit for one account on Linux.
- The CMake lines of the viewer's tests. No job has configured them yet.
