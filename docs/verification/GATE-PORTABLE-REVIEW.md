# GATE-PORTABLE review (PR 31)

**Current verdict: APPROVED** at `e217834` (see Round 2). Round 1, below, was CHANGES REQUIRED at `57fc5ea`, with one blocking finding in the gate job's Qt install step.

- Reviewed: `git diff 15a8fe8 57fc5ea`, head `57fc5ea98464b6a3e3109dccb676bc3a39f455c2`, branch `lead/gate-portable`.
- Reviewer: fresh context, did not write any of this PR.

## Blocking

### 1. A failed Qt install is accepted, and stays accepted on every later run

`.github/workflows/windows-gate.yml:109-130`.

- After the mirror loop, line 129 checks only `$complete`, not whether any `aqt` call exited 0. `$complete` tests four files, and none of them comes from `qtbase`, the archive that this machine has received corrupted.
- If both installs exit non-zero after the other archives were extracted, the step succeeds and exports `GATE_QT`. The next run sees `$complete` and skips the install, so the broken tree stays until someone deletes it by hand. A job killed during extraction can leave the same state.
- The virtual environment has the same fault (lines 113-118). `python.exe` exists as soon as `venv` finishes, so if `pip install` fails once, later runs skip pip and every `aqt` call fails.

Reproduced by running the step's own script with `aqt`, `venv` and `pip` stubbed:

```
--- both aqt attempts exit 1 but proof files extracted
WARNING: Qt install from 'download.qt.io' failed
WARNING: Qt install from 'https://qt.mirror.constant.com/' failed
STEP SUCCEEDED
--- next run
STEP SUCCEEDED
--- pip fails, run 1:  aqtinstall install failed
--- pip fails, run 2:  (pip not attempted again)
```

A missing `qtbase` would then fail at configure, so I don't expect a false green. The cost is an authoritative gate that stays red until someone cleans the tool cache by hand.

**Fix:**
- Install into a new temporary root, and move it to `glancelot-qt` only after `aqt` exits 0 and `$complete` holds. Alternatively, write a marker file after exit 0 and make `$complete` require it.
- Throw when no attempt succeeded, whatever files exist.
- Add `lib\cmake\Qt6\Qt6Config.cmake` and `bin\Qt6Core.dll` to `$proof`.
- Reuse the venv only if `importlib.metadata.version("aqtinstall")` is `3.3.0`, as `aqt_venv_ok` in `scripts/linux-bootstrap.sh` does. Otherwise recreate it or rerun pip.

## Non-blocking

2. **Missed budgets on hosted runners are invisible.** `scripts/ci/ctest_report.py`. A `BUDGET-ADVISORY` line from a passing test reaches only the uploaded files: `ctest --output-on-failure` hides it and the report ignores it. Fix: collect those lines from `*-results.txt` and emit `::warning::` annotations.
3. **A test that ctest could not start is not reported as failed.** `ctest_report.py:43-68`. With a missing executable, ctest 4.4.4 said "4 tests failed" and the report said 3, leaving that test out. The job still fails, because ctest's exit code decides. Fix: also read `ctest-junit.xml` or `LastTestsFailed.log`, and add a test case.
4. **A retried pass doesn't name the function that failed.** `ctest_report.py:77-81`. The retry overwrites the results file, so the summary shows only "Failed then Passed". Fix: if the first attempt's `FAIL!` lines are in `LastTest.log`, parse them per attempt; otherwise document the limit.
5. **The summary can say "cross-volume on" when the test skipped.** `windows-gate.yml:162`. It reflects the variable, but `copy_move_tests.cpp:755-758` also skips when the folder can't be created or is on the same volume. Fix: read the outcome from `copy_move-results.txt`, and likewise for the Recycle Bin cases.
6. **A second Windows account can block the lock.** `scripts/lock-common.ps1:16`, `98-107`. The inherited ProgramData ACL lets Users create files but not delete another account's. A leftover from a crashed holder under account A can't be removed by account B, so B counts it as live and waits until its timeout. This follows from the ACL and the code; I didn't test it with a second account. The runbook runs the runner as the same user, so it doesn't arise today. Fix: document "same account" in `docs/CI-GATE-RUNNER.md`, or grant Users Modify on the lock directory when creating it.
7. **Two similar timing checks are classified differently.** `tests/fs_watch_tests.cpp:271` stays strict at 2000 ms, while the equivalent shutdown check at line 297 is advisory. The PR body doesn't list line 271 among the bounds kept strict. Fix: convert it, or say why it stays.
8. **The gate needs `python` on the runner's PATH, and the setup steps don't say so.** `windows-gate.yml:115,167`; `docs/CI-GATE-RUNNER.md`, "One-time setup". Fix: add it as a prerequisite.

## Checked and found correct

- **Workflow security.** `windows-gate.yml` runs only on `gate/**` pushes and `workflow_dispatch`. `build.yml` has the only `pull_request` trigger and uses hosted runners only; there is no `pull_request_target`. Tokens are read-only.
- **Pins.** All five action SHAs match their tags in `git ls-remote`.
- **Lock.**
  - Six concurrent `gate-lock.ps1 -Run` calls in a scratch lock directory never overlapped, and left no files behind.
  - A nested gate call and a build slot inside a gate both ran without deadlock.
  - The stale-lock logic is unchanged apart from the directory.
  - The gate job and local builds from any checkout with these scripts resolve to `C:\ProgramData\Glancelot\locks`. Checkouts with the older scripts still use their git directory and don't share it, as the runbook says.
- **Checkout paths.** No `C:\src` path remains in workflows or scripts. `build.ps1:25` still uses the git common directory, but only to find `.tools`, and the gate passes `-QtRoot`.
- **Mirror trust.** aqt 3.3.0 reads checksums from its `trusted_mirrors` setting (`helper.py:331`), not from `--base`.
- **Budget macro.** A probe project using the real header failed with `GLANCELOT_BUDGET_ADVISORY` unset or `0`, and passed with a warning at `1`. A `QVERIFY` failure still failed at `1`. The converted assertions are all wall-clock comparisons, and the functional halves stay strict.
- **Hosted jobs.** `viewer` and `linux-viewer` have no `continue-on-error`, and `ci-ok` requires both. Run 50123883730 passed 55 of 55 on Windows and 54 of 54 on Linux, with no retries and no `BUDGET-ADVISORY` lines.
- **Report script.** Its 4 unit tests pass. Against real ctest 4.4.4 output it detected the retry, the timeout and the failing functions. A missing log is handled.

## Not verified

- The self-hosted gate job has not run at this head, so its checkout, real Qt download, Recycle Bin and cross-volume cases are unproven. F-001 also asks for one green gate on `main`.
- I did not build Glancelot or run its suites on this PC. The Windows evidence is the hosted run and the probe project.

## Round 2

**Verdict: APPROVED** at `e217834b237e3d4a362d5f351c650f7e9e5cb97c`. Scope: `git diff 57fc5ea e217834` only, confirmed by the same reviewer.

| Finding | Result |
|---|---|
| 1 (blocking) | **Fixed.** The tree is reused only with a marker written after `aqt` exits 0 and the file check passes. The step throws when every source fails, and the venv is rebuilt unless `aqtinstall` 3.3.0 is present. |
| 2 | Fixed. Missed budgets become warnings. |
| 3 | **Not fixed with real ctest output**; still non-blocking (below). |
| 4, 6, 8 | Documented in the runbook. |
| 5 | Resolved by wording: "requested", with a pointer to the results file. |
| 7 | Fixed. `fs_watch_tests.cpp:271` uses the budget macro and stays strict on the gate. |

**Finding 1 evidence.** I ran the step's own script with `venv`, `pip` and `aqt` stubbed, reusing one tool cache:

```
pip fails                           exit 1
both aqt fail, files present        exit 1  (venv rebuilt, pip retried)
fails again                         exit 1  (both sources tried again)
first source fails, mirror works    exit 0
cached                              exit 0  (no install)
```

**Finding 3, still open, non-blocking.** `ctest_report.py`, `not_started`. It adds only names missing from `LastTest.log`, but ctest 4.4.4 does write an entry there for a missing executable, and that entry says `Test Passed.`. A real run with one failed and one missing test listed both in `LastTestsFailed.log`, while the report still said "1 failed" and omitted the missing one. My round 1 text said the report left the test out and didn't mention this entry. The new unit test passes because its fixture has no such entry. The job still fails on ctest's exit code, so only the summary is wrong.

Fix, in any later change: treat every name in `LastTestsFailed.log` as failed, whatever `LastTest.log` says, and add the `Test Passed.` entry to the fixture.

**Checks.** `test_ctest_report.py`: 6 of 6 pass. `guard` passed at this head; the build and viewer jobs were still queued when I wrote this, so the `fs_watch_tests.cpp` change is reviewed by reading only. `ci-ok` and the full gate are still required before merge. The self-hosted gate job, including a real Qt download, has still not run.
