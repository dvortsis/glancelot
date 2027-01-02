# FUZZ-SMOKE (PR 43): review

**Verdict: APPROVED.** No blocking findings.

- Reviewer: fresh-context session that did not implement the packet.
- Head: `30183de965191481ebb8b5f55ebd4d6256bf3e32` (`lead/fuzz-smoke`), against `origin/main` at `abf09e9`. It merges with `main` without conflicts.
- **Reproduced** means run for this review. **Read** means from the code or a hosted log only.

## Blocking

None.

## Non-blocking

- **N1. The path filter misses part of the fuzz target's build** (`build.yml:44`, read). `metadata_fuzz` compiles `metadata_parser.cpp`, which also includes `glancelot/io_scheduler.hpp` and `shared_file_read.hpp`. Its configure step uses root `CMakeLists.txt`, and its toolkit comes from `scripts/linux-bootstrap.sh`. None of the four triggers the job.
  - The code being fuzzed is covered: `parseMetadataHeader` uses neither header, only `MetadataParser::parse` does. So this can't hide a parser defect today.
  - It can break the fuzz build unnoticed. The next pull request that touches the parser then fails, and `ci-known-red` can't excuse it.
  - Suggested: add those four paths. If the parser is ever split into a file not named `metadata_*`, add that file too.
- **N2. "Its failure is never someone else's" isn't always true** (`build.yml`, the comment in `ci-ok`, read). A pull request that changes only `build.yml` also runs the job. Runner packages can change between runs, so such a pull request could fail on something already in `main`. Blocking is still the safe result. The comment should say so, and that the way out is to fix `main` first.
- **N3. A failed fuzz step prints the full command, seed included** (`build.yml`, the Fuzz step, read). The input stays private, but anyone can repeat the run. For a manual run, consider leaving `-seed` out of the public line and telling the lead how to work it out from the run ID. The run ID is public too, so this only makes repeating it less obvious.

## `ci-ok`

**Decision script (reproduced).** I took the script out of the workflow and ran it under Ubuntu 24.04's bash with `-eo pipefail`, comparing it with rules I wrote separately. The runs covered every combination of the `guard`, build and `fuzz-smoke` results, `fuzz` and `code` true, false or empty, first attempt or rerun, label or none, and pull request or push. The three build jobs shared one result, so mixed build results were not run; that logic is unchanged from `main`.

```
4608 combinations, 0 mismatches
```

| Case | `ci-ok` |
| --- | --- |
| Fuzz needed and passed, or not needed and skipped | Decided by the builds, as before |
| Fuzz needed, and failed, cancelled or skipped | Fails, for docs-only changes and with `ci-known-red` on a rerun too |
| Fuzz not needed, but the job has any result except skipped | Fails |
| `guard` failed, or gave no answer about fuzzing | Fails |
| Docs-only, fuzz not needed | Passes |
| `ci-known-red` on a first attempt, or with a cancelled or skipped build | Fails |

**Path filter script (reproduced).** Run on the last ten merges to `main`: true only for PR 34, which changed the parser. A push gives false and a manual run gives true. If `git diff` fails, the step fails, so `guard` and `ci-ok` fail.

**Manual runs (read).** GitHub reports a skipped required check as passed, so a manual run on a pull request's branch must not report a check named `ci-ok`. It doesn't. In run 51045183343 the skipped job shows as the literal text `github.event_name == 'workflow_dispatch' && 'no-merge-check' || 'ci-ok'`, because GitHub doesn't evaluate the name of a skipped job. In pull request run 51045169946 the name is `ci-ok`. Branch protection requires exactly `ci-ok` from GitHub Actions, and `scripts/lead-merge.ps1` also looks for that exact name.

**Forks and reruns (read).** The job needs no secret and only read access, so forks get the same result. Rerunning failed jobs keeps `guard`'s outputs and runs `ci-ok` again.

**Results from before this lands (read).** Branch protection doesn't require a branch to be up to date, so an open pull request keeps a green `ci-ok` that never ran `fuzz-smoke`. `scripts/lead-merge.ps1` closes this for code: it refuses a head that lacks non-docs changes from `main`, and `build.yml` counts as one. Merging `main` in then runs the new workflow. A merge made without the script would skip that check.

## Security (read)

- `actions/checkout` and `actions/cache` are pinned by commit, and both commits match their named tags (checked through the API).
- Permissions are `contents: read`. There are no secrets, the checkout keeps no credentials, and every job is GitHub-hosted.
- `minutes` reaches the shell through an environment variable and must match `^[0-9]{1,3}$` and be 1 to 300. No pull request text is put into a command.
- Fuzzer output goes to a file on the runner. Nothing is uploaded, and the fuzz folder isn't cached. The replay step prints one error line, only for inputs that are already committed.

## Corpus (reproduced)

- `generate.py --check` exits 0. Files written by a copy of the script in an empty folder are identical to the 14 committed ones.
- All text in the script is made up: "Example", "Synthetic", "Nobody", the date 2000-01-01 and simple GPS numbers.
- Read against `tests/metadata_safety_tests.cpp`, which merged with the fixes in PR 34: all nine regressions use the hostile values of a case there. The exposure and GPS inputs split one test payload in two, and the two WebP inputs carry a real RIFF size where the test writes 0.

## Fail-before proof (read)

Run 51045183343 is on `5e6d486`, which changes only `canRead`, back to the old `int` form. `fuzz-smoke` failed in 69 s, in the replay step, on the three inputs that the handoff names. All three report signed overflow at `metadata_parser.cpp:53`. The unmodified parser passes all 14 inputs in run 51045169946. That is what the row asks for.

That proof stops at the replay step, so it doesn't show the fuzz step finding anything. The row doesn't ask for that.

## Budget (read)

| Run | Runs | Fuzz time | Slowest input | Peak memory | Job |
| --- | --- | --- | --- | --- | --- |
| 51045169946 | 500,000 | 13 s | 0 s | 484 MB | 54 s |
| 51061217049 | 3,000,000 | 118 s | 0 s | 573 MB | 181 s |

At the slower rate, 2,000,000 runs take about 80 s, a third of the 240 s cap. Reaching the cap isn't a failure: the fuzzer stops and exits 0 with fewer runs. The per-input and memory limits also have wide margins in these runs, so I don't expect a slow runner to make it flake.

## Release step (read)

`docs/RELEASING.md` step 4 names the command, 60 minutes, `-max_len=262144`, the commit it must run on, and what to do on failure: reproduce locally, keep the input private and don't tag until it is fixed.

## Other checks (reproduced)

```
test_pr_guard.py       Ran 47 tests   OK
test_ctest_report.py   Ran 6 tests    OK
pr_guard.py --base origin/main --head-ref lead/fuzz-smoke
pr_guard: code=True, 0 error(s)
```

## Not verified

- The head's own hosted run, 51062600113, had not started, so 2,000,000 runs is untested on a hosted runner. `ci-ok` still has to pass on this head.
- `fuzz-smoke` being skipped on a hosted pull request.
- The 60-minute manual run, and a passing manual run of any length.
- The fuzzer was not run locally: this PC's Ubuntu 24.04 has no clang 18.

## Fix confirmed: `d2d1998`

**APPROVED at `d2d1998753bf44cc416964bd8a47219e814fd6e5`.** Scope: `git diff 30183de d2d1998`, which changes only `.github/workflows/build.yml`. Everything above still describes `30183de`.

- **N1 is fixed (reproduced).** All four paths exist and are in the filter. I took the step's script from the workflow at `d2d1998` and ran it with `bash -eo pipefail` in a scratch clone. Each case was a one-file change, merged the way GitHub does. The continuation lines inside the quoted command work.

| Changed file | `fuzz` |
| --- | --- |
| `include/glancelot/io_scheduler.hpp`, `src/app/shared_file_read.hpp`, `CMakeLists.txt`, `scripts/linux-bootstrap.sh` (new) | true for each |
| `src/app/metadata_parser.cpp`, `include/glancelot/metadata_model.hpp`, `tests/fuzz/metadata_fuzz.cpp`, `cmake/SafetyTests.cmake`, `.github/workflows/build.yml` (already covered) | true for each |
| `src/app/viewer_controller.cpp`, `src/app/io_scheduler.cpp`, `cmake/E6Tests.cmake`, `README.md`, `docs/WORK-QUEUE.yaml` | false for each |

- **N2 is fixed (read).** The comment now says that a parser finding blocks every change that runs the fuzzer, even one already in `main`. The `ci-ok` commands are unchanged, so the 4,608-combination result still holds.
- **N3** is accepted as it is by the lead.
- `test_pr_guard.py` passes, and `pr_guard.py` reports 0 errors.
- **Non-blocking:** `docs/handoff/FUZZ-SMOKE-HANDOFF.md` still lists the old filter paths.
- **Not verified:** the hosted run on `d2d1998`.
