# MERGE-RULES-REST handoff: license texts count as code, and a check for stacked packets

| | |
| --- | --- |
| Branch | `lead/merge-rules`, PR 146 (draft), not stacked |
| Exact base | `d3abeefe07cc42a3851c252973946f5dd9123d32` (`main`) |
| Code tip | `4a7913302db82cfa07099dc965cd4bad5a846d25` |
| Merged in | `34293cb9273c2c3d831a97068d61923e1ecc6b3a` (`main` with batch 18), without conflicts, in `8c434f0c`. Then `f4e12ffd` (`main` with the records of batch 18, documents only) in `68b6f760`. That one had a conflict under `slot_holds` in the queue: the lines of `main` stay, without the entry of this packet |
| To review | Without `main`'s own changes. Everything: `git diff d3abeefe..4a791330`. The fixes after the review of `63c000fc`: `git diff 63c000fc..4a791330`. After that come only the two merges and this file |

**For the lead first:** this PR changes `.dockerignore` and `scripts/ci/gate_scope.py`, so it isn't a tooling-only PR. It needs the full gate, with Docker.

## After the review

`docs/verification/MERGE-RULES-REST-REVIEW.md` on `claude/review-merge-rules` (`eb113b56`) asked for changes.

| Point | Change |
| --- | --- |
| 1, blocking: no answer passes as "only documents" | `gate_scope.py --code` first prints `judged=<number of lines>`. `lead-merge.ps1` stops unless the exit code is 0 and the number is the one it sent. With a wrapper like the reviewer's, which doesn't pass on the input, it now ends with "gate_scope.py could not tell code from documents" |
| 2, GitHub doesn't answer | `packet_commits.py --prs` ends with 2 then, unless it already found something (1) |
| 3, own task | If a queue row names the branch, the ID of that row is its own task, even if no commit has it |
| 4, several IDs in one `Task:` line | Every ID counts |
| 5, sentence in `AGENTS.md` | Replaced |
| The rule's lists | They are complete and ignore case. A self-test fails when a listed file no longer exists. A path with `~` counts as code; no path in Git has one |

The old and the new rule were compared on all 8,215 paths that were ever in Git. Nothing that counted as code before counts as a document now.

## What changed

1. **One rule for what is only a document.** `is_docs_only` is now in `scripts/ci/gate_scope.py`. `pr_guard.py` imports it. `lead-merge.ps1` asks for it with `gate_scope.py --code`, and stops if that fails. `LICENSE` and `THIRD_PARTY_NOTICES.md` are on a list of files that are part of the program:
   - For the guard and the merge script, an edit of `THIRD_PARTY_NOTICES.md` is code. It needs the builds and the gate, and a newer one on `main` needs a new gate. `LICENSE` already counted there.
   - For the gate's scope, every change of the two files asks for Docker. Before, only deleting them did.
   - `README.md` is as before: only deleting or moving it is code.
2. **Docker input.** `.dockerignore` names `.claude/skills` and `.agents/skills`, not the folders above them.
3. **New `scripts/ci/packet_commits.py <branch>`.** It groups the commits that `origin/main` lacks by their `Task:` line. Exit code 0: only the branch's own task. 1: also other tasks, commits without a task or, with `--prs`, another open pull request. 2: it could not tell, also when GitHub doesn't answer. `--prs` names the open pull requests of the other tasks, and those whose newest commit is on the branch, also within one task. It costs one `gh pr list`. It changes nothing and doesn't fetch. `AGENTS.md` has the one sentence about it.
4. **Skills need a real review.** `lead-merge.ps1` refuses a waived `fresh-review` on a PR that changes `.claude/skills` or `.agents/skills`, as it does for code.
5. **Texts.** The sentence in `AGENTS.md`, "Merging", and an amendment in `docs/decisions/2026-12-22-docker-gate-scope.md` say what counts now. The entry of this packet under `slot_holds` is gone.

## What reads the source folder

Checked by reading, so that leaving out the two folders loses nothing:

| Place | What it takes |
| --- | --- |
| `Dockerfile`, `tools/platform/Dockerfile.package` | Only named files and folders, never the whole source folder. None of them is or holds a skills folder; a self-test checks that no `COPY` line names one |
| `CMakeLists.txt`, `cmake/*.cmake` | No mention of `.claude` or `.agents`. File searches only in `assets/brand`, `translations` and plugin folders |
| `cmake/ProvenanceGenerate.cmake`, `scripts/docker_build_args.py` | `app`, `assets`, `cmake`, `include`, `src`, `ui`, `translations` |
| C++ tests, through `GLANCELOT_TEST_SOURCE_DIR` and `GLANCELOT_SOURCE_DIR` | Files in `ui`, `assets`, `translations`, `src`, `app`, `scripts` and `tests`, and the two license texts. `path_writes_tests.cpp` walks only `src` and `app` |
| Python tests that CTest starts | `Dockerfile`, `compose.yaml`, `docker`, `docs/RELEASING.md`, `CMakeLists.txt`, `cmake`, `scripts` and `tools/platform` |
| Packaging (`stage_linux.py`, `stage_windows.py`, `scripts/build.ps1`, `linux_package.sh`) | The build folder, Qt, `README.md`, `LICENSE` and `THIRD_PARTY_NOTICES.md` |

## Each check fails without the change

The new tests on the scripts of `d3abeefe`, shortened to the failures:

```text
FAIL: test_the_shared_skills_stay_out (__main__.DockerInput.test_the_shared_skills_stay_out)
AssertionError: '.claude/skills' not found in ['.git', '.worktrees', '.tools', '.cache', 'build*', 'dist', '__pycache__', '*.user', '.env', 'secrets', '', '.secrets']
FAIL: test_a_text_that_is_part_of_the_program_builds (__main__.DocsOnly.test_a_text_that_is_part_of_the_program_builds)
AssertionError: True is not false : A THIRD_PARTY_NOTICES.md
FAIL: test_a_newer_text_on_main_needs_a_new_gate (__main__.MergeScript.test_a_newer_text_on_main_needs_a_new_gate)
AssertionError: 'main has code this head lacks (1 files)' not found in 'PR 1 meets the merge gate at 1111111111111111111111111111111111111111. Nothing was merged. [...]
FAIL: test_a_text_that_is_part_of_the_program_needs_the_gate (__main__.MergeScript.test_a_text_that_is_part_of_the_program_needs_the_gate)
AssertionError: 'No local-gate status' not found in 'PR 1 meets the merge gate at 1111111111111111111111111111111111111111. Nothing was merged.
Ran 56 tests in 8.422s
FAILED (failures=4)

FAIL: test_paths (__main__.Files.test_paths)
AssertionError: None is not true : A THIRD_PARTY_NOTICES.md
Ran 13 tests in 2.207s
FAILED (failures=1)
```

The two tests of the second round, on `bbeb5684`:

```text
FAIL: test_skills_and_code_need_a_real_review (__main__.MergeScript.test_skills_and_code_need_a_real_review)
AssertionError: 'is waived' not found in 'PR 1 meets the merge gate at 1111111111111111111111111111111111111111. Nothing was merged.\n' : .claude/skills/
FAIL: test_a_pull_request_below_it_within_the_same_task_is_named (__main__.PacketCommits.test_a_pull_request_below_it_within_the_same_task_is_named)
AssertionError: Tuples differ: (1, True) != (0, False)
Ran 65 tests in 20.112s
FAILED (failures=2)
```

The tests of the third round, on `63c000fc`:

```text
FAIL: test_a_rule_that_does_not_answer_stops_the_check (__main__.MergeScript.test_a_rule_that_does_not_answer_stops_the_check)
AssertionError: 'REFUSED: gate_scope.py could not tell code from documents' not found in 'PR 1 meets the merge gate at 1111111111111111111111111111111111111111. Nothing was merged.\n' : $global:LASTEXITCODE = 0
FAIL: test_every_id_of_a_line_counts (__main__.PacketCommits.test_every_id_of_a_line_counts)
AssertionError: Tuples differ: (1, 1) != (0, 0)
FAIL: test_pull_requests_are_optional (__main__.PacketCommits.test_pull_requests_are_optional)
AssertionError: 2 != 0 : without GitHub it can't tell
FAIL: test_the_row_of_the_branch_counts_before_its_name (__main__.PacketCommits.test_the_row_of_the_branch_counts_before_its_name)
AssertionError: Tuples differ: (1, True) != (0, False)
Ran 68 tests in 23.970s
FAILED (failures=4)
```

`test_the_lists_of_documents` fails there too. `test_every_listed_document_exists` can't run there, because one list is new; it fails when a listed name is changed to a file that doesn't exist. `test_a_rule_that_does_not_answer_stops_the_check` fails when either the exit code or the number is no longer checked.

These new tests of the first round also pass on the old scripts. They guard what must stay the same: `test_docs_and_tooling_need_no_gate`, `test_code_needs_the_gate`, `test_docs_on_main_need_no_new_gate`, `test_license_texts_do_not_count_toward_the_size` and `test_no_image_copies_them`.

`packet_commits.py` is new, so its first 7 tests were run against broken copies of it:

| Broken on purpose | Tests that fail |
| --- | --- |
| Every commit counts as the own task | 5 of 7 |
| The `Task:` line is never found | 6 of 7 |
| The shortest fitting ID is the own one | `test_a_shorter_id_is_not_its_own` |
| The queue row is ignored | `test_the_queue_or_the_option_names_the_own_task` |
| Other tasks end with 0 | 5 of 7 |
| An error ends with 1 | `test_a_branch_that_is_not_there_is_an_error` |
| GitHub is always asked | `test_pull_requests_are_optional` |

## Test output

After the merges, on `68b6f760`, the two programs pass again with 68 and 15 tests, `test_every_listed_document_exists` among them.

```text
$ python scripts/ci/test_pr_guard.py
Ran 68 tests in 27.974s
OK
$ python scripts/ci/test_gate_scope.py
Ran 15 tests in 2.413s
OK
$ python scripts/ci/packet_commits.py claude/c2a --prs      (last lines; exit code 1)
claude/c2a also brings C1B, commits: 31, PR 131
claude/c2a also brings B2-SLIM-B, commits: 38, PR 125, PR 128, PR 129
claude/c2a also brings COPY-DURABLE, commits: 13, PR 126
$ python scripts/ci/packet_commits.py claude/b2-slim-b3-report --prs      (last lines; exit code 1)
claude/b2-slim-b3-report contains the open PR 128 (claude/b2-slim-b3-flows)
claude/b2-slim-b3-report contains the open PR 126 (claude/copy-durable)
claude/b2-slim-b3-report contains the open PR 125 (claude/b2-slim-b3)
claude/b2-slim-b3-report also brings COPY-DURABLE, commits: 37, PR 126
$ python scripts/ci/packet_commits.py claude/open-in-file-manager      (last line; exit code 0)
claude/open-in-file-manager: only its own task, OPEN-IN-FILE-MANAGER
```

On the open packets, PRs 24, 27, 118, 137 and 141 to 144 give 0. PRs 12, 125, 126, 128, 129, 130, 131 and 134 give 1. PR 12 has old commits without a `Task:` line; the others bring other tasks. In the first round, `lead-merge.ps1 -Check` ended with the same last message before and after the change on PRs 119 and 139. PR 119 changes only skills, but it has no `fresh-review` status yet, so it can't show the refused waiver; the self-test does.

No app code changed, so there is no `ctest` run.

## Files

`.dockerignore`, `AGENTS.md` (four sentences), `docs/decisions/2026-12-22-docker-gate-scope.md`, `scripts/lead-merge.ps1`, `scripts/ci/gate_scope.py`, `scripts/ci/pr_guard.py`, `scripts/ci/packet_commits.py`, `scripts/ci/test_gate_scope.py`, `scripts/ci/test_pr_guard.py`, this file, and the packet's row and hold in the queue. All are granted, some of them by the lead after the first and second round. `docs/CI-GATE-RUNNER.md` doesn't name the rule, so it is unchanged.

## Decisions taken

- The rule is in `gate_scope.py` and not in a new file. That script runs without PyYAML, and a change to it already asks for Docker.
- Any change to the two texts asks for Docker. The lead confirmed this.
- With `--prs`, an open pull request below the branch gives exit code 1, also within the same task. It would bring that pull request into the batch too. The sentence in `AGENTS.md` therefore names `--prs`.
- `THIRD_PARTY_NOTICES.md` still doesn't count toward the size limit of a pull request, because nobody writes its text by hand.
- Commits without a `Task:` line give exit code 1, because nobody can tell whose they are.
- `packet_commits.py` reads the `Task:` line itself. Git's own parser overlooks it when it isn't in the last paragraph: that is so for 6 of the 12 commits on PR 137.
- The tests of `packet_commits.py` are in `test_pr_guard.py`, because `build.yml` names each test file and workflows aren't granted.
- The merge script is tested as a whole with `-Check`, with stand-ins for `gh` and `git`. It reaches no network and can't merge.

## Open questions for the lead

None.

## Not verified

- A Docker build with the new `.dockerignore`. Nothing is built on the PC; the gate does it.
- `packet_commits.py` finds packets stacked within one task only with `--prs`, and only while the lower pull request is open and its newest commit is on the branch.
