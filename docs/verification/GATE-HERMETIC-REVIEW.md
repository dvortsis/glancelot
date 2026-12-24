# GATE-HERMETIC review (PR 73)

- **Verdict: CHANGES REQUIRED**, two blocking findings, both in `scripts/ci/ctest_report.py`
- **Reviewed:** `git diff 55f646d..9c21d70407855549fdf820d7cbf65bf268fceffc` (15 files). Head checked again before posting: unchanged
- **Reviewer:** fresh context, wrote none of it
- **Environment:** Windows 11, CTest 4.4.4, Python 3.14, PowerShell 7.6 and 5.1. All deletes were tried on throwaway folders, with a copy of the script. No gate, Docker or Recycle Bin was used

## Blocking

### 1. A junction above the cleared folder lets the runner delete someone else's files

`ctest_report.py:359-366` (`clear_test_homes`), `:383` (`Testing/run`), `:289` (the only check).

`remove_tree` refuses a link only if the folder itself is one. Nobody checks the folder above it. With `<build>/test-home` or `<build>/Testing` as a junction, files outside the build directory are deleted and the run reports success:

```
A test-home is junction:    exit 0  outside file survives: False
B Testing is junction:      exit 0  outside file survives: False
C test-home/t is junction:  exit 1  outside file survives: True
D Testing/run is junction:  exit 1  outside file survives: True
```

This needs an unusual setup: someone redirected a folder of the build directory. Nothing in the repository does that. But the files are lost silently, on the user's PC.

The check that saves C and D has no test either: with lines 289-290 removed, all 24 unit tests still pass.

**Fix:** refuse if `test-home`, `Testing` or any other step between the build directory and the folder to delete is a link. Add tests for A to D.

### 2. Tests that never ran end as a pass

`ctest_report.py:369-430` (`run`). It knows which tests were selected and which have an outcome, but never compares them.

**No tests at all.** `ctest` returns 0 for this, and so does the runner. `build.ps1 -Test`, the gate's own command, then succeeds and goes on to package (stub project; configure and build removed; the same in both PowerShell versions):

```
empty test list        -> exit 0  "No tests were found!!!"  "0 tests, 0 failed"
no CTestTestfile.cmake -> exit 0
-R typo                -> exit 0
[PS 7] zero tests           => returned
[PS 7] zero tests -Package  => returned; package reached: True
[PS 7] zero tests, -OptIn require => threw: Tests failed.
```

`main` has the same gap, because it called `ctest` directly. It is blocking because this runner now decides the gate's exit code, and this packet is about not passing wrongly. The hosted Windows job is safe through `--opt-in require`; the gate and the Linux job are not.

**A retry hides tests that never started.** Only with `--retry-failed`, so never in the gate. Test `a` fails once, `b` always fails, and `ctest` stops after `a`; the retry of `a` passes and `b` is never mentioned:

```
--retry-failed -- --stop-on-failure  -> exit 0  "1 tests, 0 failed, 1 passed only on a retry."
ctest dies (0xFFFFFFFF) after writing its list of failures, retry passes -> exit 0
```

**Fix:** pass `--no-tests=error`, and exit non-zero, naming the tests, when a selected test has no outcome in the merged logs. Leave out disabled tests; there are none today. Add tests for both cases.

## Not blocking

1. **The `pathbar_ui` flake depends on the name of the TEMP folder, so this change can cause it. Please fix it before the two gates, because the gate has no retry.** The test clicks the parent folder in the breadcrumbs, and that is now `glt-<8 hex digits>` instead of `tmp`. On this PC the result depended on the length of that name and of the test's own folder, not on the path above them:

   | Parent folder | Characters | Result |
   | --- | --- | --- |
   | `t`, `Temp` | 1, 4 | passes |
   | `glt-f909684e`, `glt-0a1b2c3d` | 12 | passes (4 of 4, and 14 of 14 through the runner) |
   | `glt-f909684e-0123` | 17 | fails (2 of 2) |
   | longer names | 23 to 51 | fails (6 of 6) |
   | `pathbar_ui`, with a test folder name 10 characters longer than normal | 10 | fails (2 of 2) |

   A probe in the test showed that the click never reached the breadcrumb: no navigation started, and waiting 60 s changed nothing. So it isn't a cold cache or slow disk. The failures look like the one on Linux: same line, about 30 s of extra time. None of 64 Linux runs without this change failed there. Of the two with it, `e3c502a` failed and `9c21d70` passed at the first attempt (run 51381791309). The test's own folder ends in six random characters, so its width changes from run to run.
   **Not proven:** that 12 characters are enough to fail on Linux, where fonts differ. I also didn't find what takes the click; the PC was needed for a gate. A test that uses its own short parent folder would remove the dependence. If a user can also miss a long breadcrumb, that is a product bug worth its own row.
2. **The delete tests never run on Windows in CI.** `build.yml:34` runs them only in `guard`, on Linux. Ignoring junctions is caught on Windows only. One more step in a Windows job is enough.
3. **A read-only file outside loses its read-only flag** if a test makes a hard link to it in TEMP (`:271`). The file itself survives.
4. **`-CoreOnly -Test` with `GLANCELOT_CROSS_VOLUME_DIR` set fails** with "copy_move is not in this build" (`:169`). It fails safely, but the message suggests a removed test.
5. **Copying the first results instead of moving them survives the unit tests** (`:415`). The comment there explains why it matters.
6. **A disabled test is counted as failed in the report, with exit code 0.** There are none today.
7. **The handoff's description of the flake is out of date** after point 1.

## What was checked

**Deleting.** Besides blocking finding 1:

- `file(REMOVE_RECURSE)` in CMake removes a junction itself, both in place of `test-home` and inside it. The target survived.
- An inner junction is removed, its target kept.
- TEMP with spaces, brackets and a trailing separator, or as a junction: only the run's own folder went.
- Empty, blank or missing TEMP: Python falls back to the account's temporary folder. TEMP inside the checkout is refused.
- Folder swapped for a junction during the run: left alone, with a warning.
- Two runs at once: each deleted only its own folder. A file held open: warning with the path, folder stays.
- A name that already exists is never taken over (unit test). A killed run was not tried; by the code its folder simply stays.
- The deletes under `-Package` are unchanged by this PR.

**Exit codes.** A failure, crash, timeout and missing program all give a non-zero exit, with and without retry, also for a test marked as expected to fail. So do a bad `ctest` argument and a missing build directory. Through `build.ps1`, the gate lock and `performance-cores.ps1`, a failure stopped the script before packaging in both PowerShell versions. A program that returns 0 but writes no result file passes; for the required opt-in tests that is caught.

**Isolation.** All 78 registered tests have the three variables. Plain `ctest -R` on seven tests passed twice without configuring again, then twice through the runner. 16 programs were run under a unique name with CTest's environment, and none left a folder in the account's application data. Without the variables, 6 of the same 16 did, so the check works.

**Workflows.** `windows-gate.yml` still has only `push` to `gate/**` and manual start. No action, permission or trigger changed. The new steps put only `GITHUB_RUN_ID` and runner paths into commands.

**Budget self-test.** Four deliberate errors in `budget_assert.hpp`, each caught:

| Error | strict | advisory |
| --- | --- | --- |
| none | passed | passed |
| a miss never fails | FAILED | passed |
| always advisory | FAILED | passed |
| advisory ignored | passed | FAILED |
| condition inverted | FAILED | FAILED |

**Unit tests.** 24 passed, none skipped. Of 16 deliberate errors in the runner, 14 were caught. The two that survived are the link check (blocking finding 1) and the moved results (point 5).

**Time.** No measurable cost on hosted runners. Same tests, `e3c502a` against six earlier runs:

| Job | This change | Earlier: lowest, median, highest |
| --- | --- | --- |
| Linux | 848 s, 30 s of it the flake | 820, 845, 976 s |
| Windows | 1455 s | 1394, 1592, 1726 s |

The whole Linux suite on `9c21d70` took 937 s, also within the range. This agrees with the handoff's estimate of 10 to 25 s, which is smaller than the spread between runs.

**Notes of INTEGRATE-2-REVIEW.** All four are taken. No machine paths or user names in the changed files.

## Unverified

- The hosted Windows job on `9c21d70`, still running when this was written. It contains the changed second-volume step.
- The full suite and the two consecutive gates, which the lead runs after this review.
- Isolation of the tests I didn't build, and of Linux, which I checked only by reading.

## Confirmation

- **Result: both blocking findings are fixed, and I found nothing new that blocks.** Reviewed: `ff8b452766c177547e9ef94037855edbad38627b`, as `9c21d70..ff8b452` without `main`'s own content
- **`fresh-review` is not posted, because the fix is not mechanical.** The runner gained new rules: a marker file decides what may be deleted, and a completeness check decides whether a run passes. AGENTS.md asks for a new fresh reviewer in that case. The `pathbar_ui` test and the merge are mechanical
- **The merge:** `git show --remerge-diff` shows only the two include lines, both kept, and the matching lines in the handoff

### Deleting

A junction in place of `test-home`, `test-home/<test>`, `Testing`, `Testing/run` or `Testing/Temporary` is refused: exit 1, outside file intact, no test started. The same holds for `test-home` with a relative, `..` or `\\?\` build path, and for `Testing` with a `\\?\` path. A folder without the marker and a test named `..` are refused too. A marker copied into a folder that belongs to no test does nothing. A junction inside a test's folder is removed, not followed. Relative and `\\?\` paths, and a build directory reached through a junction, still work when nothing is wrong.

**One gap remains, not blocking.** `clear` checks all folders first and then deletes them all, without looking again at the folders above. I forced a swap in between:

```
test-home/t swapped after the check: OSError, outside file survives: True
test-home swapped after the check:   exit 0,  outside file survives: False
Testing swapped after the check:     exit 0,  outside file survives: False
```

This takes another program that replaces a folder of the build directory with a junction during those moments, and that holds a folder of the same name. Nothing here does that, and such a program could delete the files itself. So I don't block on it, but the lead may see it differently. Calling `check_owned` again right before each `remove_tree` would shrink the gap to almost nothing. The handoff's "again before each delete" is not accurate: it is once per batch.

### Tests that never ran

| Case | Without retry | With `--retry-failed` |
| --- | --- | --- |
| No tests, `-R` without a match, only disabled tests | 8 | 8 |
| Result file missing or empty | 1 | 1 |
| One test fails, the next is never started | 8 | 1 |
| Crash, timeout | 8 | 8 |
| `ctest` dies, with or without a list of failures | not 0 | not 0 |
| `ctest` returns 0 but left no log | 1 | 1 |
| Disabled test, expected failure, `-R`, `-E`, `-L`, `-I`, `-j` | 0 | 0 |
| Flaky tests, also with `-E`, `-I`, `-j` | 8 | 0 |

`build.ps1 -Test -Package` with a stub project, in PowerShell 7 and 5.1: a good list packages, also with `-CoreOnly`. A failing test, no tests (also with `-RetryFailed`) and a missing result file stop it before packaging.

A retry whose `ctest` returns 0 without doing anything would still pass. I could only cause that with a stand-in, because `--no-tests=error` covers the real case.

### `pathbar_ui`

The author is right, and I correct my first review: my probe measured before the bar was laid out, so its "inside" was wrong. With my own widths and the bar scrolled to its end, the middle of a 12-character parent is about 6 px inside the bar, and that of a 17-character parent about 16 px outside it.

By the code, a user can click any visible part of a breadcrumb. The bar clips at its edges, nothing in the panel lies over it, and the resize strip at the panel's edge ends before the bar and is off in the main window. A breadcrumb that is scrolled out comes back by dragging. The click in the middle of the visible part was tested; every single pixel was not.

The new test passed 5 of 5 times on this PC, three of them with TEMP folder names of 1, 17 and 39 characters, which decided the result before.

### Deliberate errors

35 unit tests pass, none skipped. Both errors that survived before are now caught, and so are three new ones: no path check, no check for tests that never started, no check for an empty selection.

### Unverified

- Hosted CI on `ff8b452`, still queued. `068b29a`, the runner fix, passed all hosted jobs.
- The full suite and the two gates.
