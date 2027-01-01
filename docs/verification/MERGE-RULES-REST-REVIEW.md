# MERGE-RULES-REST review

| | |
| --- | --- |
| Verdict | **APPROVED** for `d9f3e341856c7b7c32a0af0eeab0d338c09e7002` (second round, at the end) |
| First round | CHANGES REQUIRED for `63c000fc` (one blocking finding) |
| Pull request | 146, `lead/merge-rules` |
| First head | `63c000fc24bbca46ebe10ee2f2047b250f4b350d` |
| First diff | `git diff d3abeefe..63c000fc` |
| Reviewer | Fresh session that never worked on this packet |

The new rule itself is right, and it is stricter than the old one for every path in the repository. The blocking finding is about how the merge script asks for it: no answer counts as "only documents".

## Blocking

**1. `scripts/lead-merge.ps1:21-27`: an empty answer from Python passes as "only documents".** `Select-Code` checks only the exit code. If Python ends with 0 but never received the list, it prints nothing. The script then finds no code, and skips every `local-gate`, Docker, `linux-viewer` and "main has code this head lacks" check. The old rule was in PowerShell and couldn't fail this way.

Shown with the self-test's stand-ins for `gh` and `git`, and a PR that changes `src/a.cpp` and has no `local-gate`. `python` was a two-line `python.ps1` wrapper first in `PATH`, which calls the real Python but doesn't pass on its input:

| Script | Result of `-Check` |
| --- | --- |
| `d3abeefe` | `No local-gate status on 1111...` |
| `63c000fc` | `PR 1 meets the merge gate at 1111... Nothing was merged.` |

A `python.bat` wrapper, a missing Python, a Python that crashes and one that ends with 1 are all refused correctly. Branch protection still asks for some `local-gate` status, but the script's checks of what it says are gone.

Smallest fix: `gate_scope.py --code` (line 250) first prints `judged=<number of lines it read>`. `Select-Code` stops unless the exit code is 0 and that line equals `judged=$($Lines.Count)`, and then drops the line. I tried this: the wrapper is refused, a PR with only documents still passes, and all 65 self-tests pass.

Add a self-test for it. No test covers a failing rule now: with the `$LASTEXITCODE` check in `Select-Code` removed, all tests still pass.

## Not blocking

**2. `scripts/ci/packet_commits.py:51-58,79`: with `--prs`, exit code 0 when GitHub doesn't answer.** The script says "GitHub didn't list the pull requests" and then "only its own task". The header says both that 2 means "it could not tell" and that this case looks like one task. `AGENTS.md` relies on the exit code. Smallest fix: return 2 where it would return 0 and `pulls` is `None`.

**3. `scripts/ci/packet_commits.py:45-48`: the own task can be another packet's.** If a branch has only commits of a lower packet whose ID begins the branch name, that packet counts as its own. `claude/a1-followup` with only `Task: A1` commits gives 0, and so does `claude/a10`. Smallest fix: when a queue row names the branch, use that row's ID even if no commit has it. The output shows the ID, so a reader can notice.

**4. `scripts/ci/packet_commits.py:26`: only the first ID of a `Task:` line counts.** `Task: C2, C1B` gives 0 for C2. No commit in the repository's history has such a line, so a sentence in the header is enough.

**5. `AGENTS.md`, "Merging": the sentence about a waived `fresh-review` is true but no longer complete,** because skills are refused too. The handoff proposes the right sentence; take it.

One finding was sent to the lead.

## Answers to the questions of the brief

| Question | Answer |
| --- | --- |
| Did a file that counted as code stop counting? | No. I compared the old and the new rules on all 8,212 paths that were ever in Git, for five statuses. The guard, the merge script and the Docker scope differ only for `LICENSE` and `THIRD_PARTY_NOTICES.md`, and only towards stricter. |
| Odd names, renames, deletions | A rename counts as a deletion too. Names with a tab, a line feed or non-ASCII letters keep their class. |
| Whose rule does `lead-merge.ps1` use? | The one beside the script (`$PSScriptRoot`), never the pull request's. A hostile `gate_scope.py`, `re.py` and `argparse.py` in the current folder changed nothing. As before, the script doesn't check that its checkout is an up-to-date `main` |
| Is `guard` still only best effort? | Yes. It imports the rule from the pull request's own checkout, as it did with its own copy. No merge check relies on it |
| Size limit | Unchanged for every path |
| Does a build read the skills folders? | No. I read every `COPY` line of both Dockerfiles, every file search in CMake, the tests and tools that walk folders, and every mention of `.claude` and `.agents`. The images copy only named folders |
| Is `packet_commits.py` read-only, and without a shell? | Yes. It runs `git log`, `git rev-list`, `git show` and `gh pr list` with argument lists. Names with `;`, `$(...)` or `..` end with 2 |
| Merges, missing lines, a branch behind `main` | Right: behind `main` 0, `main` merged in 0, another packet's branch merged in 1 and named, no `Task:` line 1 |
| Wording of the decision and of the two sentences in `AGENTS.md` | True. `cmake/AboutPageTests.cmake` builds both texts into the program |

## What I ran

```text
$ python scripts/ci/test_pr_guard.py      Ran 65 tests in 20.602s   OK
$ python scripts/ci/test_gate_scope.py    Ran 13 tests in 4.422s    OK
$ python scripts/ci/gate_scope.py --base d3abeefe --head 63c000fc    docker=true
```

The hosted `guard` job of this head also ran the 65 and 13 tests and passed.

Each change taken back in my own worktree:

| Taken back | Self-tests that fail |
| --- | --- |
| `.dockerignore` | `test_the_shared_skills_stay_out` |
| `lead-merge.ps1` | 3, among them `test_skills_and_code_need_a_real_review` |
| `THIRD_PARTY_NOTICES.md` as part of the program | 3 in `test_pr_guard.py`, 1 in `test_gate_scope.py` |
| A contained pull request in `packet_commits.py` | `test_a_pull_request_below_it_within_the_same_task_is_named` |
| The exit-code check in `Select-Code` | **None** (see finding 1) |

`lead-merge.ps1 -Check` ran only with the stand-ins, in PowerShell 7 and for four cases in Windows PowerShell 5.1.

## Not verified

- A Docker build with the new `.dockerignore`. This head needs the full gate with Docker.
- `lead-merge.ps1` against a real pull request.

## Second round: APPROVED

Head `d9f3e341856c7b7c32a0af0eeab0d338c09e7002`. I read the fixes, `git diff 63c000fc 4a791330`, and what came after them. Nothing is open.

| Point | Result |
| --- | --- |
| 1, empty answer | Closed. `Select-Code` stops unless the exit code is 0 and the first line is `judged=` with the right number. The wrapper of the first round is refused now. The new self-test fails without the check of the number, and without the check of the exit code |
| 2, GitHub doesn't answer | Closed. Exit code 2 |
| 3, own task | Closed. The ID of the queue row that names the branch counts, also when no commit has it |
| 4, several IDs in one line | Closed. Every ID counts. All `Task:` lines in the history are still read |
| 5, `AGENTS.md` | Closed. The two changed sentences are true |
| The finding sent to the lead | Closed |
| The two merges of `main` | They change none of this packet's scripts, tests, `.dockerignore` or `AGENTS.md`. The conflict under `slot_holds` is resolved correctly: the lines of `main` stay, without this packet's own hold |

The old rule (`d3abeefe`) and the new one, compared on all 8,319 paths that were ever in Git, for five statuses: nothing became looser in the guard, the merge script or the Docker scope. Stricter are only `LICENSE`, `THIRD_PARTY_NOTICES.md`, `docs/RELEASING.md` and `tools/platform/LINUX-PACKAGE.md`.

```text
$ python scripts/ci/test_pr_guard.py      Ran 68 tests in 26.418s   OK
$ python scripts/ci/test_gate_scope.py    Ran 15 tests in 4.170s    OK
$ python scripts/ci/pr_guard.py --base origin/main --head-ref lead/merge-rules    code=True, 0 error(s)
```

I took back six parts of the fixes, one at a time. A self-test failed each time.

Still not verified: a Docker build with the new `.dockerignore`, and `lead-merge.ps1` against a real pull request. The batch needs the full gate with Docker.
