# RED-RUNS-BUILT review: PR 180

**Verdict: APPROVED.** Nothing blocks. Seven notes, none needed before the merge.

- **Reviewer:** a fresh-context local Opus subagent. I wrote none of this change.
- **Reviewed:** `git diff bc77769a ad9d529135b3274cddf5595dd57887ff4d243d6f` on `lead/red-runs-built`, four files, CI tools only.
- **Environment:** detached worktree at `ad9d5291`, Windows 11, PowerShell 7, Python. Only the scripts' own tests, read-only `-Check` runs and probes on log text ran. Nothing was built, and nothing was merged.

## `scripts/ci/red_runs.py`: can it hide a real failure?

Each case was given to the old and the new script.

| Log | Result with the new script |
| --- | --- |
| Build failed (last exit 95, or a compiler error before exit 93) | Red, also when the log says "built in" and "no test matches" |
| Exit 93 without "built in", or without "no test matches" | Red |
| Exit 93 with both lines, but a failed test in the log | Red, with the test's name |
| Crash or timeout, with or without a numbered failure line before it | The crash or timeout is named as before. The failure line comes with it now |
| Program fails and prints no failure line and no summary | Red, by its program name, as before |
| Program names one failure, then ends without a summary | Red, but only the named failure shows (note 6) |
| No closing line and no failure line, run ends with an error | Red, to be read by a person, as before |
| Numbered failure line, and the log ends before the closing line | Red. The old script found nothing in that log |
| Numbered failure line, program skipped | Red |
| Numbered failure line, program passed | Quiet. The old script never read these lines, so nothing is lost |
| Failed, then passed when repeated | The first failure is named |
| Windows line ends, and GitHub's time in front of each line | Read correctly |
| A tool that isn't a QTest program (`directory_listing`) | Still shown by its program name |

I ran both scripts over all 533 logs of the test machines, without the tool's memory file: 96 red before, 86 now. The ten that went quiet are four-line logs of builds without tests, each with "built in", "no test matches" and exit 93. Seven Windows logs changed, and only by naming the functions, or the reason for `recovery_process`, instead of the program. I didn't see the code on the test machine that prints "no test matches", so what the line means rests on these logs and the comment in `red_runs.py`. All 112 numbered failure lines in these logs have the "Start" line that the script needs.

## `scripts/lead-merge.ps1`

| Question | Result |
| --- | --- |
| Does it still refuse what it refused before? | Yes. The change only adds 13 lines; no earlier check is changed or skipped |
| The query for the other pull requests fails | Refused: "Could not list the PRs that are based on ..." |
| The answer isn't JSON | Refused |
| No pull request is based on the branch | `gh` prints `[]`, and the merge goes on |
| More than one page | `gh` reads up to 100. With more, it still refuses; the rest shows up on the next run |
| Branch names | Passed to `gh` as one argument, never through a shell. Names with `$(...)`, a backtick and `;` were only printed |
| Can it stop a correct merge without a way out? | No. The message names the command that gives the other pull request a new base |
| Are the messages plain, with the next step? | Yes for the refusal (the exact `gh pr edit` command) and the warning (push a commit without the words). "Could not list the PRs ..." names no step; running it again is the obvious one |
| Missing `ci-ok` and "skip ci" | A warning only. It doesn't appear when `ci-ok` is there |

Read-only `-Check` runs: PR 180 is refused as a draft, PR 167 for its missing gate, PR 119 for its missing review. None has a pull request based on it at the moment. For `lead/integrate-21`, the same query lists PR 176, as it should.

## Tests

- All self-tests in `scripts/ci` pass at `ad9d5291`: 6, 44 (28 skipped here), 15, 15, 70 and 23.
- With the old scripts and the new tests, three tests fail in `test_red_runs.py` and two in `test_pr_guard.py`.
- Of eight changes that I made to the new lines, the tests catch seven. The eighth is note 3.

## Notes, not blocking

1. **`red_runs.py`, line 90.** A numbered failure line whose "Start" line is missing is given to the program of the last closing line. If that other program failed without naming a function, its own line disappears. This needs a log without its beginning, from a parallel run with `-V`; none of the 533 logs is like that. Smallest fix: for a numbered line, pass `None` instead of `current`.
2. **`red_runs.py`, line 92.** If CTest itself is stopped after a numbered failure line, and a later step in the same log runs the same program and it passes, the failure is dropped. The old script dropped it too, and the run stays red through its exit code unless the log names another failure. Smallest fix: when a program starts again, first add what is still held for it.
3. **`lead-merge.ps1`, line 101.** No test covers a failed query. I tried it by hand, and it refuses. An empty answer with exit code 0 counts as "none"; `gh` prints `[]` instead, so this is only theory.
4. **`lead-merge.ps1`, line 103.** With `-Auto` the script doesn't delete the branch, and the repository doesn't do it on its own either. So the reason in the message isn't true there, though the refusal does no harm.
5. **Already named in the pull request, and confirmed.** A pattern that matches no test by mistake is now as quiet as a build without tests, so whoever starts a targeted run must look for its test count. A `recovery_process` failure on the Windows machine shows as NEW until PR 178 brings its pattern; that errs on the safe side.
6. **`red_runs.py`, numbered lines.** A program that names one failure and then ends early, with an ordinary error code and no summary, shows only the named failure. Logs without numbers have always been read that way; on Windows logs the program's own line used to show. If the named failure is a listed cause, the early end goes unseen. A crash or a timeout still shows. A later change could add the program when its "Totals" line is missing.
7. **`red_runs.py`, line 260.** Only the last exit code of a log counts. A log with exit 95 and then a build without tests is quiet now, as one that ends with 0 already was. `tt.sh` writes one exit code to a log, and no such log is among the 533.
