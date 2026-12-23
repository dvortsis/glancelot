# GATE-HERMETIC review, round 2 (PR 73)

- **Verdict: CHANGES REQUIRED.** Three blocking findings, all in `scripts/ci/ctest_report.py` and its tests. Each fix is small.
- **Reviewed:** `9c21d70407855549fdf820d7cbf65bf268fceffc..c3544b8a096307ef80f61c5dd983e43e9a3e6466` without `main`'s own content. The head had not moved when this was written.
- **Reviewer:** fresh context, wrote none of it.
- **Environment:** Windows 11, Python 3.14, the project's own ctest, PowerShell 7.6 and 5.1. Every delete ran in a throwaway folder, behind a guard that refuses any other path. No gate, Docker, Recycle Bin or full `build.ps1 -Test`.

## Blocking

### 1. If the build folder itself is swapped for a junction, files outside it are deleted

`check_inside` (lines 303-323) looks at every step below the build folder, but never at the build folder. Its second check resolves both sides again, so both follow the swap and agree. The new random name doesn't help, because `test-home` is then renamed inside the other folder.

I swapped the build folder, or the folder above it, for a junction to a look-alike, once right before the named step:

```
swapped   before         exit  deleted outside
build     set_aside      8     Testing/run/keep.txt, good-results.txt, test-home/good/keep.txt
build     check_inside   8     Testing/run/keep.txt
build     remove_tree    error nothing
build     last unlink    error good-results.txt
parent    set_aside      8     Testing/run/keep.txt, good-results.txt, test-home/good/keep.txt
parent    check_inside   8     Testing/run/keep.txt
parent    remove_tree    error nothing
parent    last unlink    error good-results.txt
```

**How likely:** unlikely. Another program has to swap the folder within about a second. The folders deleted in the target need the marker, so in practice the target is another build folder of this project. The result files (line 502-504) need no marker. I block because the packet promises safety against such a swap, the review brief asks for it at every level, and these names are all known in advance.

**Suggested fix, tried on Windows:** make the build folder the working directory while deleting, then check once that it still resolves to the path from the start. Windows then refuses to rename it or any folder above it:

```
build   swap refused, WinError 32   exit 0   nothing lost outside
parent  swap refused, WinError 5    exit 0   nothing lost outside
```

On Linux a working directory doesn't prevent the swap. There, delete by paths relative to it, or compare the folder's device and inode numbers again before each round. Add the swap of the build folder to `test_a_folder_swapped_for_a_link_after_the_check_is_not_followed`.

### 2. A test program that stops halfway with exit code 0 counts as passed

`run_problems` (line 183) only asks whether the result file is blank. I ended the real `pathbar_ui_tests` with exit code 0 after 9 seconds. `completionListsTypedScopeAndTabAccepts` never ran, and the file has no `Totals:` line:

```
1/1 Test #14: pathbar_ui .......................   Passed    9.73 sec
1 tests, 0 failed, 0 passed only on a retry.
runner exit 0
```

The same with a stub, with and without `--retry-failed`: a file cut off in the middle of a line, 500 NUL bytes, and a file with a `FAIL!` line all give exit 0. Through `build.ps1 -Test -Package`, the cut-off file reaches packaging in both PowerShell versions. `main` has this gap too, but this packet adds the rule "a run fails if it proves less than it seems to", and the brief names damaged files.

**How likely:** unlikely today. I forced the exit from outside, and found no `exit(0)` in `src`, `app` or `tests`. It takes a bug or a library that ends the program that way. I block because the brief names damaged result files and any wrong pass.

**Fix:** for a passed test with a result file, require a line that starts with `Totals:`. QTest writes it last. The four real tests I ran have it, both budget self-tests included, and so do the 13 result files in another worktree. I didn't check the others, so please confirm it for every test with `-o`. A `FAIL!` line alone must not fail the run, because `budget_selftest_strict` is expected to fail.

**Fix together with it:** the runner can print "1 failed" and still return 0. I could cause that only with a stand-in for ctest that returns 0 without doing anything (as the retry, or after a failed test). Returning at least 1 whenever the report counts a failed test closes it:

```
retry does nothing, returns 0:  exit 0   "1 tests, 1 failed"   flaky (Failed then Failed)
```

### 3. Two protections have no working test

With each removed, all 36 unit tests still pass:

| Removed | What then happens |
| --- | --- |
| Line 481: result files must lie directly in the build folder | An old file in `<build>/sub` is deleted and the run returns 0. Unchanged, it is refused and the file stays |
| Line 547: retry only after exit code 8 | ctest dies after its last test, the retry passes: exit 0 instead of -1. Round 1 reported this case |

Both work today. Each needs one test.

## Not blocking

1. **A gap of an instant remains, and no path-based delete can close it.** If a folder is swapped between `lstat` and `listdir` inside `remove_tree`, or `test-home.deleting-<random>` right after its check, files outside are lost; my hooks showed both. It takes a program that finds the random name within that moment. The lead may see this differently.
2. **After a crash, `<folder>.deleting-<random>` stays for good.** Nothing outside is touched. But a run without a new configure then has no `test-home`. A test that expects its settings folder fails (exit 8 with a stub), and if a test makes the folder itself, the next run is refused until someone deletes it or configures again. `build.ps1` always configures, so the gate isn't affected. The document mentions leftovers only for a failed check.
3. **A refusal can come after some deletes.** If a file in `Testing` is open, `test-home` has already been emptied. Only the run's own files are affected, but "nothing has been deleted" (line 300) isn't always true.
4. **An open file or a shell inside `Testing` or `test-home` now stops the run,** loudly, after a wait of 5 seconds. With `--retry-failed`, a leftover program that holds a file of any test stops the retry, not only one that holds a file of the failed test.
5. **Other errors show a Python traceback** instead of the "refused" message, for example a result file that is open elsewhere. The exit code is still 1.
6. **A build path that starts with `\\?\` is refused** if the test list has the normal spelling. Nothing is deleted.
7. **Two or three runs at once in one build folder** sometimes stop each other and leave a renamed folder behind. In 12 runs nothing outside was deleted and no temporary folder stayed.

## Code that could go

- **Marker deleted last** (line 357-358): an interrupted delete is now never repeated, because it is under a random name. No test notices its removal.
- **`check_inside(build_dir, aside)`** (line 488): the next two loops check the same step.
- **Not `--no-tests=error`** (line 542), although the unit tests pass without it. For the first attempt, the check for an empty selection covers it. For a retry that selects nothing, it is the only protection until the runner returns at least 1 for every failed test it reports (blocking finding 2). I couldn't make the real ctest select nothing on a retry: with the failed list gone, empty or damaged it ran the test again.
- **The `realpath` comparison** (line 321-323): no test covers it, and I found no case that only it catches. So removing it loses no protection I could show, and it doesn't block.

## What was checked

**Deleting.** A junction in place of `test-home`, `test-home/<test>`, `Testing`, `Testing/run`, `Testing/Temporary` or a result file is refused, and nothing outside is lost. A junction inside a test's folder is removed, never followed. Swaps of `test-home` and `Testing` themselves: covered by the PR's own test, which fails without the second check and without the rename. A folder with its own `Testing` and `test-home`, like a checkout given as build folder, is refused and keeps every file. Relative, `..`, upper-case, short (8.3), empty (the current folder) and trailing-separator paths work. Test names `..`, `.` and `../../outside/...` are refused. Build paths of 150 to 235 characters work; this PC allows long paths. Read-only files go. A build folder that is a junction all the time works. For a drive root I called only the check functions.

**Crashes.** Six points, each followed by two runs: five leave a renamed folder and the next runs pass. A crash between making `Testing/run` and writing its marker leads to a refusal that says what to delete.

**Passes and failures,** each with and without `--retry-failed`:

| Case | Exit code |
| --- | --- |
| Blank result file, a folder in its place | 1 |
| No match for `-R` or `-L`, crash, timeout, unexpected pass | 8 |
| Test never started (`--stop-on-failure`) | 8, with retry 1 |
| `-N` passed on | 1 |
| ctest stopped by its process id during a test (tried with retry only) | 1 |
| Failed list gone, empty or damaged before the retry (retry only) | 8 |
| Skipped test, expected failure, `-R` twice, `-LE` | 0 |
| Flaky test with `-j4` or `--repeat` | 8, with retry 0 |

`--rerun-failed` works, also when nothing failed before.

**`build.ps1 -Test -Package`** on a copy without configure, build and packaging commands, in PowerShell 7 and 5.1: good runs, `-CoreOnly` and `-R` return. A failing test, no tests, a typo in `-R` (the first two also with `-RetryFailed`), an empty result file and missing opt-in tests stop it before packaging. The gate workflow turns that error into a failed job; I checked both workflows by reading.

**The real build:** `pathbar_ui`, `filter` and both budget self-tests passed twice in a row through the runner.

**`pathbar_ui`.** The click goes to the middle of the part of the breadcrumb that lies inside the bar. With the breadcrumbs' click handler emptied, all three rows fail, and the other test in the file passes.

**Deliberate errors.** 21 single or combined changes to the runner; 36 of 36 unit tests pass without them, none skipped.

| Caught (11) | Survived (10) |
| --- | --- |
| all second checks off; no rename; junctions not seen as links; `config` not made again; never-started check off; empty-result check off; problems don't set the exit code; `Testing/run` needs no marker; no check before the first ctest; both empty-selection checks off; identity of the temporary folder ignored | **blocking 3:** result files in subfolders, retry after any exit code. **Covered by another check:** second check of folders, of files, of the renamed folder (each alone), and `--no-tests=error` for the first attempt. **No protection against a wrong delete or a wrong pass that I could show:** `realpath` comparison, marker last, rename not retried (it only makes a run stop sooner), marker may be a folder (someone would have to make one with that name) |

**The merge.** `git show --remerge-diff` shows one conflict in `CMakeLists.txt`; both include lines are kept.

**Rules.** All changed files are granted or named in the brief. No fixed sleeps in tests, no machine paths or user names. The runner's documentation matches its behaviour except for non-blocking points 2 and 3 and blocking finding 1.

## Unverified

- Hosted `viewer`, `linux-viewer` and `core (ubuntu-24.04)` on `c3544b8`: still pending. `guard`, `core (windows-2022)` and `fuzz-smoke` passed.
- Everything on Linux, including the suggested fix there. I tested on Windows only.
- A PC without long-path support, and a real `-CoreOnly` build.
- The gate lock around `build.ps1 -Test`: my runs on the copy skipped it, to leave the shared lock folder alone.
- The full suite and the two consecutive gates.

## Confirmation

- **Result: APPROVED on content.** All three blocking findings are fixed and I found nothing new that blocks. Reviewed: `c3544b8..ff6e90912ae6b5f45c12d0aa7f323397a9795b17`, one commit, four files
- **`fresh-review` is not posted: one part is not mechanical.** The commit also replaces the script's own delete loop with `shutil.rmtree` and a new handler for read-only files. I had not described that, and it is the code that deletes. AGENTS.md asks for a new fresh reviewer for such a part. The rest is what I described, or what the lead's request names (`NO_QTEST`, counts that must fit)

**1. Deleting.** I ran my swap through the whole runner, in the first round of deletes and in the one before the retry: build folder or its parent, right before `check_owned`, `set_aside`, `remove_tree`, `make_owned` and the last `unlink`. That is 20 cases per version:

```
c3544b8   swapped in 20 of 20              files outside lost in 12
ff6e909   Windows refuses the swap, 20/20  nothing lost, exit 0 (the flaky test passed on its retry)
```

The new delete also refused a junction in place of `test-home`, `test-home/<test>`, `Testing`, `Testing/run`, `Testing/Temporary` and a result file. It removed a junction inside a test's folder without touching the target, whose read-only file kept its flag, and it deleted read-only files. Swaps that need the random name were not tried again: by the lead's decision, the script does not protect against a program that attacks on purpose. The script and `docs/CI-GATE-RUNNER.md` say so.

**2. Proof.** No `Totals:` line, a count that doesn't fit, and an unknown program without a result file each fail; the PR's tests cover them. The 12 names in `NO_QTEST` are exactly the registered tests without a result file, by reading the CMake files. Normal runs still pass: twice in a row, `-R`, `-E`, `-I`, `-j4`, `--rerun-failed`, a flaky test with retry, relative, upper-case and short paths, a build folder that is a junction, and build paths up to 233 characters.

**3. Tests.** 40 of 40 pass, none skipped. Seven deliberate errors, all caught: subfolder rule off, retry after any exit code, not working in the build folder, `Totals:` not needed, count ignored, unknown program accepted, reported failure not counted.

**Not blocking:** the exit code looks only at the last ctest's logs, the report at both. A stand-in for ctest that returns 0 on the retry, empties its log and removes the list of failures still gives exit 0 with "1 failed". The real ctest with an emptied test list gives 1, so I know of no real case.

**Unverified:** Linux, the hosted jobs on this head, and that every QTest program in the suite writes `Totals:`; the hosted viewer jobs will show that. The full gates.
