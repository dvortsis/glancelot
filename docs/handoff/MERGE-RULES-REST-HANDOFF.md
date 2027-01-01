# MERGE-RULES-REST handoff: license texts count as code, and a check for stacked packets

| | |
| --- | --- |
| Branch | `lead/merge-rules`, PR 146 (draft), not stacked |
| Exact base | `d3abeefe07cc42a3851c252973946f5dd9123d32` (`main`) |
| Code tip | `4de5b51c4b64756063b28ebe2a4786dc683f699a` |
| To review | `git diff d3abeefe..4de5b51c`. The commit after it has only this file and the queue row |

**For the lead first:** this PR changes `.dockerignore` and `scripts/ci/gate_scope.py`, so it isn't a tooling-only PR. It needs the full gate, with Docker.

## What changed

1. **One rule for what is only a document.** `is_docs_only` is now in `scripts/ci/gate_scope.py`. `pr_guard.py` imports it. `lead-merge.ps1` asks for it with `gate_scope.py --code`, and stops if that fails. `LICENSE` and `THIRD_PARTY_NOTICES.md` are on a list of files that are part of the program:
   - For the guard and the merge script, an edit of `THIRD_PARTY_NOTICES.md` is code. It needs the builds and the gate, and a newer one on `main` needs a new gate. `LICENSE` already counted there.
   - For the gate's scope, every change of the two files asks for Docker. Before, only deleting them did.
   - `README.md` is as before: only deleting or moving it is code.
2. **Docker input.** `.dockerignore` names `.claude/skills` and `.agents/skills`, not the folders above them.
3. **New `scripts/ci/packet_commits.py <branch>`.** It groups the commits that `origin/main` lacks by their `Task:` line. Exit code 0: only the branch's own task. 1: also other tasks, or commits without a task. 2: it could not tell. `--prs` adds the open pull requests of the other tasks, with one `gh pr list`. It changes nothing and doesn't fetch. `AGENTS.md` has the one sentence about it.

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

These new tests also pass on the old scripts. They guard what must stay the same: `test_docs_and_tooling_need_no_gate`, `test_code_needs_the_gate`, `test_docs_on_main_need_no_new_gate`, `test_license_texts_do_not_count_toward_the_size` and `test_no_image_copies_them`.

`packet_commits.py` is new, so its tests were run against broken copies of it:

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

```text
$ python scripts/ci/test_pr_guard.py
Ran 63 tests in 14.865s
OK
$ python scripts/ci/test_gate_scope.py
Ran 13 tests in 2.274s
OK
$ python scripts/ci/packet_commits.py claude/c2a --prs      (last lines; exit code 1)
claude/c2a also brings C1B, commits: 31, PR 131
claude/c2a also brings B2-SLIM-B, commits: 38, PR 125, PR 128, PR 129
claude/c2a also brings COPY-DURABLE, commits: 13, PR 126
$ python scripts/ci/packet_commits.py claude/open-in-file-manager      (last line; exit code 0)
claude/open-in-file-manager: only its own task, OPEN-IN-FILE-MANAGER
```

On the open packets, PRs 24, 27, 118, 137 and 141 to 144 give 0. PRs 12, 125, 126, 128, 129, 130, 131 and 134 give 1. PR 12 has old commits without a `Task:` line; the others bring other tasks. `lead-merge.ps1 -Check` ended with the same last message before and after the change on PRs 119 and 139.

No app code changed, so there is no `ctest` run.

## Files

`.dockerignore`, `AGENTS.md` (the one sentence), `scripts/lead-merge.ps1`, `scripts/ci/gate_scope.py`, `scripts/ci/pr_guard.py`, `scripts/ci/packet_commits.py`, `scripts/ci/test_gate_scope.py`, `scripts/ci/test_pr_guard.py`, this file and the packet's queue row. All are granted. `docs/CI-GATE-RUNNER.md` doesn't name the rule, so it is unchanged.

## Decisions taken

- The rule is in `gate_scope.py` and not in a new file. That script runs without PyYAML, and a change to it already asks for Docker.
- An edit of the two texts asks for Docker, as the packet says. The other reading would be to treat them like ordinary code, which the hosted Linux job covers. They change rarely, so the cost is small.
- `THIRD_PARTY_NOTICES.md` still doesn't count toward the size limit of a pull request, because nobody writes its text by hand.
- Commits without a `Task:` line give exit code 1, because nobody can tell whose they are.
- `packet_commits.py` reads the `Task:` line itself. Git's own parser overlooks it when it isn't in the last paragraph: that is so for 6 of the 12 commits on PR 137.
- The tests of `packet_commits.py` are in `test_pr_guard.py`, because `build.yml` names each test file and workflows aren't granted.
- The merge script is tested as a whole with `-Check`, with stand-ins for `gh` and `git`. It reaches no network and can't merge.

## Open questions for the lead

1. Two texts are now out of date, and neither is granted. Proposed wording:
   - `AGENTS.md`, "Merging": "Any change to root `LICENSE` or `THIRD_PARTY_NOTICES.md` counts as code, because the program is built from them. So does deleting or moving root `README.md`, because the packaging copies it."
   - `docs/decisions/2026-12-22-docker-gate-scope.md`, sixth point: "a document that the image copies, when it is deleted, and any change to a text that is part of the program (`LICENSE`, `THIRD_PARTY_NOTICES.md`);"
2. The entry for this packet under `slot_holds` in the queue is yours to remove.

## Not verified

- A Docker build with the new `.dockerignore`. Nothing is built on the PC; the gate does it.
- Packets stacked within one task can't be told apart. PRs 125, 128 and 129 all use `B2-SLIM-B`.
