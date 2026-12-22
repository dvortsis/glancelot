# REL-01 review (PR 28)

- **Verdict: APPROVED**, with non-blocking notes. The merge still needs green CI on the head and the full gate below
- **Reviewed:** `af16a323e95454ba06f8e4d949ec7c44db61c1d7`, against `main` at `aba84eb`
- **Reviewer:** fresh context, wrote none of it

## Blocking findings

None.

## Non-blocking findings

1. **The documented Docker command carries on when the script refuses** (`docs/RELEASING.md:146`, `:149`; the docstring of `scripts/docker_build_args.py`). In `docker build $(python3 ... --kind release) .`, a refused release prints its error and the shell then runs a plain `docker build .`, which succeeds. Reproduced with a modified tree and a stub `docker`, in Git Bash and PowerShell. The image is honest (`local`, `unknown`, no labels or tags), but the command exits 0 and looks like a release build. Fix: document two steps, arguments first, then stop on a non-zero exit.
2. **A cached `GLANCELOT_GIT_SHA` goes stale** (`cmake/ProvenanceGenerate.cmake`, `glancelot_provenance_resolve_sha`). The value stays in `CMakeCache.txt` and wins without any comparison. If a build folder in a Git checkout was configured with it, every later commit still reports the old SHA, for `release` too, and the clean-tree check is skipped. Read from the code, not run. The rule "taken as given" is documented. Fix: when the source is its own Git tree, fail `release` and `rc` if the value differs from `HEAD`, and check the tree; warn otherwise.
3. **`--image` tags a modified or local build as if it were a release** (`scripts/docker_build_args.py`, `main`). With a modified tree and no `--kind`, it printed `glancelot-browser:0.1.0` and `glancelot-browser:sha-<HEAD>`, with no warning. Fix: give the version tag only to `release`, `rc` and `dev`, and no `sha-` tag or revision label to a modified tree. This is separate from the follow-up about About and `--version`.
4. **Untracked files can reach a release.** `CMakeLists.txt:96` globs `translations/glancelot_*.ts` and `:75` globs the brand icons; Docker copies whole folders. With an untracked `translations/glancelot_zz.ts`, `--kind release` still succeeded, so that catalog would ship under a SHA that lacks it. Fix: for `release` and `rc`, refuse untracked files under the source folders the build reads.
5. **The build time can be older than the build.** It is written only when the version, SHA, kind, epoch or template changes. A `local` rebuild after an uncommitted edit keeps the old time as well as the plain commit. This is documented, and belongs with the lead's follow-up on modified trees.
6. **Windows resource:** `app/glancelot_version.rc.in` always writes `PrivateBuild`, so a release would show "release build" there. That string is meant only for files with the private-build flag. Write it for `local` only.
7. **Git Bash on Windows:** the script's lines end in CR LF there, so `$(...)` passes arguments ending in a carriage return and Docker should reject them. Use PowerShell on this PC, or write LF.

## What holds

- **Version and commit.** The version comes only from `project()` plus a checked suffix. The commit is re-read on every build, and the handoff shows a new commit recompiling one file and relinking. A detached head, a worktree and a shallow clone all have a `HEAD` to read. A tree inside another repository gets `unknown`, never its host's SHA. Without Git, or from a source archive, `local` and `dev` record `unknown`, and `release` and `rc` fail. A tracked change after a clean configure fails the build step.
- **Quoting.** Suffix, kind, SHA and epoch are checked against strict patterns before they reach the generated source, the resource file or a command. CMake uses `VERBATIM` and quoted arguments, and the Dockerfile quotes every build argument.
- **Docker.** With all arguments given, a wrong version, revision or time fails the build stage. A plain build is `local`, `unknown`, with empty labels.
- **Offline.** Nothing added opens a connection. Git is asked only for `rev-parse` and `status`.
- **Tests can fail.** The handoff has real output, with fail-before runs for the wrapped-text fix, the clean-tree rule, the Docker-stage test and every `build_info` case.
- **Files.** Those outside the original grant are the ones the lead accepted on the PR. `guard` reports 0 errors.

## PR description

It should say:

- the base is `aba84eb`, and the handoff is in the branch;
- `provenance_configure` has 62 checks (the lead's count), not 47;
- `release` and `rc` refuse modified tracked files at configure, in the build step and in `docker_build_args.py`; `dev` warns;
- `docker_build_args` uses scratch folders and skips what the Docker build stage can't provide;
- the full suite was not run locally on the final code. The hosted `viewer` job ran it on `767e16c`;
- the files outside the grant (`Dockerfile` arguments and check, `docs/RELEASING.md`, `BUILDING.md`, two new CMake files), and that the lead accepted them;
- both open questions are answered: the modified-tree marker is a follow-up, and the CI arguments come with F6.

## What the gate must run

On the exact commit to be merged, from a clean tree, under the gate lock.

1. **Windows:** the full `scripts/build.ps1 -Test`. `build_info`, `provenance_configure`, `docker_build_args`, `translation_coverage_ui`, `folder_grid` and `input_ui` must run and pass, with no skipped case in the first three. `glancelot.exe --version` must then show the gated SHA and kind `local`.
2. **Docker, plain:** `docker build .` passes. In its test log, `docker_build_args` skips exactly two cases (no Dockerfile, no Git). `--version` in the image shows `commit: unknown` and `kind: local`.
3. **Docker, release,** in PowerShell and in two steps, so that a refusal stops it (note 1):

   ```powershell
   $a = @(python scripts/docker_build_args.py --kind release --image glancelot-rel01-gate)
   if ($LASTEXITCODE) { throw 'docker_build_args.py refused' }
   docker build @a .
   if ($LASTEXITCODE) { throw 'docker build failed' }
   $sha = git rev-parse HEAD
   docker image inspect "glancelot-rel01-gate:sha-$sha" --format '{{json .Config.Labels}}'
   docker run --rm --entrypoint /opt/glancelot/glancelot "glancelot-rel01-gate:sha-$sha" --version
   ```

   The labels and `--version` must agree on version, full SHA and time, and the kind must be `release`.

## What was run

- `docker_build_args_test.py`: 6 of 6 on Windows, none skipped
- `docker_build_args.py` with a modified tree, an untracked catalog, and from Git Bash and PowerShell, with `docker` replaced by a stub
- `pr_guard.py`: 0 errors
- CI: run 50961120781 on `767e16c` passed every job, `viewer` and `ci-ok` included. Only the handoff sits above it. On the reviewed head, `guard` and both `core` jobs passed and `viewer` was still pending

## Unverified

- Everything that needs a build: the C++ and QML tests, the Windows resource, both Docker builds, and `provenance_configure`, because a gate held the machine
- The About rows inside the real Settings dialog. The handoff says no automated test shows them there and nobody has looked at the page on a display
- The Windows prerelease flag for `rc` and `dev`
