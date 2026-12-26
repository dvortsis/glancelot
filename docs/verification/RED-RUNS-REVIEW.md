# Review of PR 132: sort red runs by cause

**Verdict: CHANGES REQUIRED**

- Reviewed: `git diff aa60bcec f976786d` (tip `f976786defe5f0a9fcece15979105ba07d2915ce`), one round, by a fresh reviewer who didn't write it.
- The change to `build.yml` is right. The tool can still lose a new failure and remember its run as sorted, and some entries of the list aren't true.

## Blocking findings

### 1. Only the first failure of a kind survives, so a new one hides behind a known one

`scripts/ci/red_runs.py:57-61`. `add()` keeps one message for each (kind, where).

- Every rule error has the same key, `rule check`. Only the first error of a `guard` or report log is kept.
- The same goes for two rows of one test with different messages, two compile errors in one file, and all link errors.
- Real case: run 50970393246 (`guard`) also failed with "4701 changed lines is over 3000". The tool shows only the lead-owned error, calls it known and remembers the run as settled. Run 51143399194 loses its size error the same way.

Fix: put the message (numbers removed, as in `same()`) into the key, and drop a bare name from the report only when the same function already has a message. Add a test with a known and an unknown error in one log, for `rule`, `test` and `compile`.

### 2. A program that fails without naming a function is dropped when any other program names one

`red_runs.py:85-88` and `:37`.

- `functions` counts the whole log, not the program. With `DiagnosticsTests::crashesAreRecorded` red, a failed `docker_start` in the same log disappears.
- `CTEST` doesn't match `Subprocess aborted***Exception`, a wording that is in the real logs (`asset_group_ui`). Such a crash disappears beside another failure.

Both were shown with made-up logs. No real run lost a program this way in the logs I read.

Fix: count named functions for each program, from the CTest line that precedes them and from the report's `##[error]<program>: Suite::function` lines (the hosted Windows logs have no `FAIL!` lines). Let `CTEST` accept text before `***`.

### 3. Failures in cancelled runs and in earlier attempts are never read

`red_runs.py:147` (conclusion) and `:132` (jobs of the latest attempt only).

- A push to a ready pull request cancels its running jobs, and the run then counts as cancelled, also when a job had already failed. From December 22 to 26, 27 cancelled runs had a red job other than `guard` and `ci-ok`. The tool reads none of them. At least one failed for a listed cause (51429874577), but most did not. Examples that aren't on the list:
  - 51485730109, `lead/integrate-10`, linux-viewer: `B1FollowupOpenedUiTests::theChangedMessageTakesTheKeysFromADetachedGrid`
  - 51777975439, linux-viewer: `asset_group_ui` crashed
  - 51780296022, linux-viewer: several `MetaRolesTests`
- AGENTS.md says to rerun failed jobs first (`gh run rerun <id> --failed`). If attempt 2 passes, the run is a success and the flake is never seen. That is the kind of failure this list is for. In the period I read, no rerun had turned a red run green, so this half has no real case yet.

Fix: also read cancelled runs, and `/attempts/<n>/jobs` for every attempt. In a cancelled run, ignore a red `ci-ok` that stands alone (194 cancelled runs have a red job, 144 of them only `ci-ok`).

### 4. CAME BACK looks at the wrong commit, and an unknown commit counts as known

`red_runs.py:125-128`, `:182`.

- For a pull request GitHub tests the head merged into `main`. The tool asks whether the head has the fix. A branch cut before the fix, tested together with a `main` that has it, is called known and is settled for good.
- `contains()` gives `None` when the clone lacks a commit. The tool doesn't fetch, so that is also called known and settled.

Shown with real commits and an invented failure (see "What I ran"). No real run was mislabelled so far.

Fix: read the tested base from the checkout line in the job log (`HEAD is now at <sha> Merge <head> into <base>`) and ask for either commit. Fetch first, and don't settle a run while the answer is `None`. Test `contains()` against a small real repository: the self-tests replace it, so an inverted answer passes them.

### 5. Four entries take failures that have another cause, and never report them again

`docs/RED-RUNS.yaml`. The header says "Match the cause, not only the test". These have no `fixed_in`, so nothing that fits them can come back:

- `guard-compared-with-old-main` fits every lead-owned error. With this pull request the old cause is gone, so from now on each hit is a real violation or a new fault, and it is settled silently.
- `wrong-key-for-ticking` and `counted-before-given-back` fit any failure of their test. Their fixes are on `main`.
- `watcher-found-the-file-first` fits any failure of its test too. Its fix is on PR 123.

Fix: give each its `fixed_in`. For the guard entry that is this pull request's commit, or limit `match` to the runs it explains.

### 6. Entries that aren't true

- `strip-jumps-while-dragged` states a fault in the app as the cause, and builds its lesson on it ("often a race in the app that speed hides"). The handoff on `claude/tab-file-name` ("After batch 12's gate") says otherwise. The likely cause was the test: the window joins the finger moves of one frame, and 12 moves were not enough on slow frames. Of the app's fault it says "it is not shown to be what the gate met". The failure was not reproduced on Linux.
  - Proposed cause: "The test sent a fixed number of finger moves. The window joins the moves of one frame, so on slow frames the strip never followed. A fault in the app was found on the way; it isn't shown to be the cause."
  - Proposed lesson: "In a drag test, go on until the item follows, then wait for the last position. Don't count moves or frames."
- `names-and-widths-of-one-system` says the widths hold two tabs "only with Windows' fonts". `twoTabsStayInViewBesideTheName` failed on hosted Windows too (run 51427835372, job 158921520874). The fix `125b0793` widened only the frameless windows. The part about names is right.
- Wrong pull request numbers: `changed-while-read` is PR 85 (not 75), `fresh-window-has-no-tabs` is PR 94 (not 93), `labels-differ-from-menus` is PR 95 (not 94).

## Notes that don't block

1. `github_runs` and `main` have no tests. These changes survived the self-tests: exit code always 0, `seen` ignored, the attempt left out of the key, `timed_out` or `startup_failure` left out, a job with an empty log skipped. The exit code and the key are worth a test.
2. `job_log` ignores a failed download. An empty answer shows up as NEW, which is right, but a log that breaks off could settle a run. Treat a non-zero exit code as unexplained.
3. The report's line `##[error]folder_grid`, for a program that ran out of time, becomes `rule check: folder_grid` beside `test folder_grid: Timeout`: one failure, two causes.
4. A log given with `--log` that ends without an `EXIT` line and without a failure is taken for a running one and never shown. A machine that dies in the middle looks the same.
5. Eleven entries match only a function name. Those with `fixed_in` show up as CAME BACK for any new reason, which is visible but misleading.
6. `machine-stopped` points to `docs/CI-GATE-LINUX-VM.md`, which is only on `lead/linux-gate` (PR 120). Land that first, or leave the reference out.
7. AGENTS.md: the change to three hours is a user decision without a file under `docs/decisions/`, and `2026-11-04-keep-slots-busy.md` still says one hour.
8. AGENTS.md: a cause with a security or data-loss side stays off the public list, but handoffs are public too and must name every failure that isn't on the list. Say that such a cause goes to the lead directly.
9. The default of two days misses runs after a longer pause of the lead's session. Say in AGENTS.md to use `--days` after one.

## What holds

**`build.yml`**

- For a pull request the checkout is GitHub's merge commit, so `HEAD^1` is the tip of the base branch that was tested, also for a stacked pull request, a fork and a rerun. The `fuzz` step already relies on it.
- With PR 105's head, guard gives 5 errors against an older base and 0 against the one GitHub merged into. The heads of PR 78 and of `claude/b1-followup` are still refused for lead-owned files and size.
- The check of queue rows still works: under a branch name that doesn't own the row, the same head is refused.
- For `push`, `schedule` and `workflow_dispatch`, `PR` is empty and guard gets no arguments, as before. The workflow has no `merge_group` trigger.
- `HEAD^1` is a fixed text and `"$@"` is quoted, so nothing from a pull request reaches the shell.
- Not seen: this step in a finished hosted run (51906825082 was cancelled).

**Lessons.** These agree with their commits and logs: `coarse-timer-ends-early` (2868, 2898 and 2899 ms), `large-photo-refused-for-memory`, `modal-question-has-no-window`, `test-assumes-font-width`, `tab-name-and-focus`, `crash-code-differs`, `copy-race-with-failed-full-detail`, `counted-before-given-back`, `not-in-no-qtest`, `ready-without-compiling`, `semaphore-without-count`, and the causes (not the numbers) of `changed-while-read`, `fresh-window-has-no-tabs` and `labels-differ-from-menus`. I couldn't check why the runner's window closed (`machine-stopped`); the shutdown signal is in both logs.

**Private details.** A search of the diff for user names, LAN addresses and machine paths found nothing.

## What I ran

Only Python, git and `gh`; nothing was built. `red_runs.py` itself was not started, because it writes its memory into the shared git folder. My scripts called its functions on 335 downloaded job logs (December 22 to 26).

```text
$ python scripts/ci/test_red_runs.py
Ran 13 tests in 0.060s
OK
$ python scripts/ci/test_pr_guard.py
Ran 47 tests in 5.917s
OK
```

Findings 1 and 2, `failures()` and `known()` on made-up logs:

```text
## guard log: known rule error + size + sleep
    guard-compared-with-old-main | rule check: scripts/ci/x.py: lead-owned; a packet needs the lead's lead-grant label to change it
## same function, two rows, two reasons
    large-photo-refused-for-memory | test FailedOpenUiTests::largePhotosOpenReloadAndFollowEachOther: (67 MP) Compared lists have different sizes.
## program A names a function, program B fails without one
    crash-code-differs | test DiagnosticsTests::crashesAreRecorded: x
## aborted program (ctest wording)
    crash-code-differs | test DiagnosticsTests::crashesAreRecorded: x
## two compile errors in one file
    ready-without-compiling | compile operation_journal_tests.cpp: cannot convert 'QString' to 'const char*'
```

Finding 1, `sort_runs()` on the real logs of run 50970393246:

```text
50970393246 [(('known', 'guard-compared-with-old-main'), ["rule check: scripts/ci/commit_lint.py: lead-owned; ..."])] settled: ['50970393246']
the same log: ##[error]4701 changed lines is over 3000: split it, or add a 'Large PR: <reason>' line to the body
```

Finding 3:

```text
cancelled runs with a red job: 194 with one other than ci-ok: 50 of which not only guard: 27
{51780296022: 'cancelled', 51777975439: 'cancelled', 51485730109: 'cancelled'}
```

Finding 4, one invented failure of `large-photo-refused-for-memory` with real commits:

```text
head = a branch cut before the fix (036e6c63); GitHub tests it merged into main, which has the fix: ['known']
head = the merge itself / main: ['CAME BACK']
head = a commit this clone doesn't have: ['known']
```

Guard on real heads:

```text
PR 105 (2c76f897), base ff53ece5: pr_guard: code=True, 5 error(s)
PR 105 (2c76f897), base 0b60bfa4: pr_guard: code=True, 0 error(s)
PR 78 (791c7420), base 98fa2dcc:  pr_guard: code=True, 6 error(s)   (5 lead-owned files, 4231 lines)
27158aa9, base 98455c1d:          pr_guard: code=True, 2 error(s)   (build.yml, 12316 lines)
step without PR: []      with PR: [--base][HEAD^1]
```

Changes to the code against the self-tests (file restored afterwards):

```text
caught   drop MSVC errors
SURVIVED contains always unknown
SURVIVED contains inverted
SURVIVED cancelled jobs' red ignored (timed_out)
SURVIVED startup_failure not listed
SURVIVED seen not honoured on GitHub
SURVIVED key without attempt
caught   settled although open
SURVIVED log error hidden: empty log = no job
caught   unlink error ignored
SURVIVED exit code always 0
caught   known ignores message
caught   program failure dropped
```
