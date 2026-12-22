# REL-01 review, round 2 (PR 28)

- **Verdict: APPROVED**, with three non-blocking notes. The full gate below is still required
- **Reviewed:** `33cff6072a8f1c67dbc86ceb59945f6f2ba75ba3`
- **Scope:** the conflict resolution (`git show 07d2cbc`), the fixes (`git diff 07d2cbc 33cff60`) and the handoff. Round 1 is `REL-01-REVIEW.md`, at `af16a32`
- **Reviewer:** fresh context; wrote none of it, and not the round 1 reviewer

## Blocking findings

None.

## Non-blocking findings

1. **The PowerShell Docker command still builds when `python` can't be started** (`docs/RELEASING.md`, the `powershell` block). A command that isn't found doesn't change `$LASTEXITCODE`. If an earlier program succeeded, the check passes and a plain `docker build .` runs. Reproduced: with `python` off the PATH and after `cmd /c exit 0`, the stand-in for Docker received `build .` and the exit code was 0. `$buildArgs` also keeps its value from an earlier run, so old arguments could be used. A refusal by the script itself does stop the build. Fix:

   ```powershell
   $buildArgs = $null
   $buildArgs = @(python scripts/docker_build_args.py --kind release --image glancelot-browser)
   if ($buildArgs -and $LASTEXITCODE -eq 0) { docker build @buildArgs . } else { throw 'docker_build_args.py refused; nothing was built' }
   ```

2. **Files that Git was told to ignore changes in are not seen** (`cmake/ProvenanceGenerate.cmake`, `glancelot_provenance_check_clean`; `scripts/docker_build_args.py`, `tree_changes`). After `git update-index --assume-unchanged` or `--skip-worktree`, an edited source file passes the `release` check, because `git status` doesn't report it. This takes a deliberate local setting, so it is an edge case. Fix: also refuse when `git ls-files -v` shows such a flag, or document the limit.
3. **One new branch has no test** (`cmake/ProvenanceGenerate.cmake`, the `others_result` check). With it disabled, all of `provenance_configure` still passes. The `git status` check before it catches the likely cause, a damaged repository.

## The merge

`git show --remerge-diff 07d2cbc` shows one conflict, in root `CMakeLists.txt`. Only the three marker lines were removed, and all three includes are kept. Their order doesn't matter. The branch also merges into the current `main` (`f784806`) without a conflict, and `main` has gained only docs and CI tooling since `c326602`.

## Round 1 findings

| Finding | Status | How it was confirmed |
| --- | --- | --- |
| 1. Docker command carries on after a refusal | Fixed; see note 1 | The documented `sh` and PowerShell blocks, run as written with a stand-in for `docker` |
| 2. Stale `GLANCELOT_GIT_SHA` | Fixed | Refused at configure, also in upper case, and in the build step after a new commit. `local` records `HEAD` and warns |
| 3. Release tags on other images | Fixed | By the tests, and by a mutation that brings the fault back |
| 4. Untracked files | Fixed | Cases below. The folder list covers everything the CMake globs and the `Dockerfile` take into the shipped programs |
| 5. Build time | Left for a later packet, as agreed | - |
| 6. `PrivateBuild` | Fixed | Read from three built executables, below |
| 7. Carriage returns | Fixed | The `sh` block works in Git Bash; the output has LF only |

**Documented Docker commands.** Each case ran in a fresh clone, in both shells. "Refused" means a non-zero exit and that `docker` was never started.

| Tree | sh | PowerShell |
| --- | --- | --- |
| Clean | builds, `sha-33cff60...` tag | the same |
| Tracked file changed | refused, 2 | refused, 1 |
| Untracked file in `src` | refused, 2 | refused, 1 |
| Ignored file in `src`, and an ignored folder in `ui` | refused, 2 | refused, 1 |
| No `.git`, and an empty `.git` | refused, 2 | refused, 1 |
| Damaged index | refused, 1 | refused, 1 |
| Untracked files in `docker` and `tests` only | builds, as documented | the same |

**CMake refusals, `release` kind, on scratch repositories.** All of these were refused:

- a stale SHA, in either letter case; a SHA that goes stale after configure (build step)
- an untracked or ignored file added after configure (build step)
- a nested repository under `src`; a catalog named `Glancelot_ZZ.TS`
- an empty `.git` with and without a given SHA, also inside another repository
- a repository that belongs to another owner, with the right SHA given
- a damaged index

Accepted: a wrong SHA when no Git program exists at all, which `docs/RELEASING.md` documents, and note 2's two flags.

**Executables.** `glancelot.exe` was built from the clean checkout three times. All three report the full reviewed SHA.

| Kind | `--version` | `PrivateBuild` | Private flag | Prerelease flag |
| --- | --- | --- | --- | --- |
| `local` | `Glancelot 0.1.0 (33cff60)` | `local build` | yes | no |
| `release` | `Glancelot 0.1.0 (33cff60)` | none | no | no |
| `rc` (`-rc.1`) | `Glancelot 0.1.0-rc.1 (33cff60)` | none | no | yes |

This closes round 1's open point on the Windows prerelease flag for `rc`.

## Tests

Windows 11, MSVC, Qt 6.8.3, Release, in a build slot:

```
1/3 Test #56: build_info .......................   Passed    0.51 sec
2/3 Test #57: provenance_configure .............   Passed   18.95 sec
3/3 Test #58: docker_build_args ................   Passed   24.77 sec
100% tests passed out of 3
```

`build_info`: 11 passed, 0 skipped; it also passes in the `release` build. `provenance_configure`: 114 checks. `docker_build_args`: 12 cases, none skipped. These match the handoff.

**Mutations,** each in its own clone. Seven of eight were caught:

| Change | Failing checks |
| --- | --- |
| `rc` no longer refuses a stale SHA | `stale_rc` (2) |
| An unreadable `.git` is accepted | `given_broken` (2) |
| CMake skips ignored files | `untracked_release` and others (5) |
| The script skips ignored files | `test_untracked_files_that_would_ship_are_refused` |
| The build step loses the given SHA | `given_build` (2) |
| A modified `dev` image gets release tags | 2 tests |
| The `sh` command ignores a refusal | `test_documented_sh_command` |
| A failed `git ls-files` is ignored | none (note 3) |

**Hosted CI on this head,** run 51003195536. The three REL-01 tests ran and passed in both jobs:

| Job | Whole run | `build_info` | `provenance_configure` | `docker_build_args` |
| --- | --- | --- | --- | --- |
| `linux-viewer` | 60 of 60 | 0.05 s | 0.45 s | 5.88 s |
| `viewer` (Windows) | 61 of 61 | 0.15 s | 14.92 s | 7.16 s |

`guard` and both `core` jobs passed. `ci-ok` was still queued when this was written.

## For the gate

Round 1's gate list stands, with the handoff's correction: in the Docker build stage `docker_build_args` skips six of its 12 cases, not two. Run from a tree with no untracked files in the listed folders.

## Unverified

- `docker build`, plain and with release arguments, including the label check. The gate does that.
- The full suite on this PC. The hosted jobs ran it.
- A `dev` executable's Windows resource. Only its generated text is tested.
- How many checks the hosted `provenance_configure` made. The log shows only that it passed.
