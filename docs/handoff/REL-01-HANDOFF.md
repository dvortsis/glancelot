# REL-01 handoff: build provenance

Written for: the lead, and the fresh reviewer of PR 28. [Round 2](#round-2), at the end, covers the fixes after the review. Where it differs from the text above it, Round 2 is current.

| | |
| --- | --- |
| Branch | `claude/rel-01-provenance` (PR 28) |
| Base | `aba84eb3d82b094ea78ea6cea0f52b8b4cfd68b7` (`origin/main`). First cut from `15a8fe8`; `main` was merged in once, as `13fe3f2` |
| Code tip | `767e16c8e7e92f2ce7c735c5e5df51bc3526ef57`. Only this handoff sits on top. Review with `git diff aba84eb <branch tip>` |
| Sessions | A cloud session wrote `b4298cd` (November 12). A local Windows session wrote `767e16c` and this document (December 21) |
| Merge conflict | `docs/WORK-QUEUE.yaml`, REL-01 row only. `main`'s row was kept. No conflict in code. The `handoff:` line came in `767e16c`, not in the merge as its message says |
| ui-design-skills | The local session changed no QML and no UI strings, so it read none. The cloud session left no record of whether it read them |

## What it does

Every build carries the version, the full commit SHA, one UTC build time and a build kind. `docs/RELEASING.md`, "Build provenance", is the reference.

## The red test

`provenance_configure` failed on the hosted Windows `viewer` job (run 43328851635) at one check: `vendored_release: output names "not the root of its own"`.

The cause is confirmed. CMake wraps `message(FATAL_ERROR)` text at a fixed width, so the break depends on the length of the paths in it. The hosted work folder is 51 characters long. The old script failed at the same check, on this PC, with work folders of 50, 51, 52 and 54 characters, and passed with 56:

```text
  C:/Users/<user>/AppData/Local/Temp/rel01wrap1234567/git_release/src, not the
  root of its own.  Build from a Git checkout, or pass the commit with
```

`expect_output` now compares every run of whitespace as one space, in both the output and the expected text, and prints the output when it doesn't match. A fixed wrapped sample (`wrapped`) checks this at any path length.

## Defects found while finishing

1. **A release from a modified tree claimed a clean commit.** `release` and `rc` recorded `HEAD` even when tracked files differed from it. Configure, the build step and `scripts/docker_build_args.py` now refuse that. `dev` warns.
2. **`docker_build_args` would have failed the Docker gate.** The build stage runs the full `ctest`, but it has no Git and no copy of the `Dockerfile`, and the test needed both. Hosted CI doesn't run that path. The test now uses scratch folders, and skips only what the tree can't provide.

## Fail-before evidence

- **Wrapping.** With the old comparison put back, the new `wrapped` check fails on any machine:

  ```text
  FAIL: wrapped: output names "not the root of its own.  Build"
  1 provenance configure check(s) failed
  ```

  The new comparison can still fail. With the product's reason text changed, it reports `FAIL: vendored_release: output names "not the root of its own"`.
- **Modified tree.** The new tests, run against the product code of `13fe3f2`, fail 7 checks, among them:

  ```text
  FAIL: dirty_release: configure is expected to fail
  FAIL: dirty_rc: configure is expected to fail
  FAIL: dirty_dev: output names "This dev build should have a clean tree"
  FAIL: dirty_build: output names "needs a clean tree"
  7 provenance configure check(s) failed
  ```

  `docker_build_args` also fails there: `FAIL: test_revision_and_sha_tag_follow_git`.
- **Docker build stage.** The old `docker_build_args` test, run in a folder with no `Dockerfile` and no Git on the path: `FAILED (errors=2)`. The new one: `OK (skipped=2)`.
- **`build_info`.** With temporary mutations, since reverted, all nine test cases fail (`2 passed, 9 failed`; the two passes are setup and cleanup). The mutations were the old one-line `--version`, no `BuildInfo` registration, a changed label in the version text, a malformed build time and one blank translation:

  ```text
  FAIL!  : generatedValuesAreWellFormed() 'isoUtc.match(info.builtAt).hasMatch()' returned FALSE. (x2026-12-22T03:37:03Z)
  FAIL!  : versionTextFormat(release) Compared values are not the same   (also rc, dev-sha256, local-unknown)
  FAIL!  : versionOptionPrintsBuildInfo() Compared values are not the same
  FAIL!  : qmlSingletonExposesValues() Compared values are not the same
  FAIL!  : aboutShowsProvenance() 'about->isVisible()' returned FALSE. ()
  FAIL!  : aboutStringsAreInThePseudoLocaleCatalog() (AboutBuildInfo: no finished translation for "Commit")
  ```

## Tests on the code tip

Windows 11, MSVC, Qt 6.8.3, Ninja, Release, in a build slot. Only `glancelot`, `build_info_ui_tests` and `translation_coverage_ui_tests` were built. `translation_coverage_ui` is the only test source that names `SettingsDialog`; suites that load `Main.qml` run in the hosted `viewer` job.

```text
1/4 Test #48: translation_coverage_ui ..........   Passed   34.94 sec
2/4 Test #56: build_info .......................   Passed    1.04 sec
3/4 Test #57: provenance_configure .............   Passed   12.47 sec
4/4 Test #58: docker_build_args ................   Passed    7.26 sec
100% tests passed out of 4
```

`build_info`: 11 passed, 0 skipped. `translation_coverage_ui`: 10 passed, 0 skipped. `provenance_configure` also passed with the Visual Studio generator, with a 50-character work folder, with spaces in the checkout and work paths, and without Git (that run skips the repository cases).

**A new commit, then a rebuild.** One file compiles and two executables relink. Building again does nothing:

```text
[1/6] Checking build provenance
-- Glancelot provenance: 0.1.0 (local, 761ed55c765c49b804b952a8a890d6f25d9a25c2)
[2/6] Automatic MOC and UIC for target glancelot_build_info
[3/5] Building CXX object CMakeFiles\glancelot_build_info.dir\provenance\build_info_values.cpp.obj
[4/5] Linking CXX executable glancelot.exe
[5/5] Linking CXX executable build_info_ui_tests.exe
--- again
[1/6] Checking build provenance
```

(`761ed55` was a local draft of this commit.)

**Windows file version** of `glancelot.exe`: 0.1.0.0 for file and product, `PrivateBuild` "local build", private-build flag set.

**Machine paths:** `glancelot.exe` and `glancelot-decoder.exe` contain no user name, checkout path or worktree name, in ASCII or UTF-16.

## Grant check

`git diff --name-only aba84eb..767e16c`, against `docs/handoff/PHASE3-CYCLE1-2026-11-12.md`:

| File | Granted? |
| --- | --- |
| `CMakeLists.txt` | Yes: the provenance block and one `include(...)` line |
| `cmake/ProvenanceTests.cmake` | Yes: one test file per slice |
| `cmake/Provenance.cmake`, `cmake/ProvenanceGenerate.cmake` | Not named. New files that hold the granted provenance block |
| `Dockerfile` | Partly. The grant says "labels". The build-stage `ARG`s, the three `-D` options and the check that the labels match the binary go further. Without them the image has labels but its binary reports `unknown` |
| `ui/SettingsDialog.qml` | Partly. The ownership table gives REL-01 "the About text", but the hot-file list names only D2, B8 and E5 for this file. The change is one component instance and one search line |
| `app/main.cpp` | Partly. One `--version` call is granted. The `#include` and the `setApplicationVersion` line are extra: that line held a hand-written `0.1.0-alpha.1`, which the one-source rule forbids |
| `docs/WORK-QUEUE.yaml` | Yes: REL-01's row only (one line, `handoff:`) |
| `translations/glancelot_en_XA.ts` | Yes: regenerated for the new strings |
| `docs/RELEASING.md`, `BUILDING.md` | Not named. They document the feature |
| `src/app/build_info*`, `ui/AboutBuildInfo.qml`, `app/glancelot_version.rc.in`, `scripts/docker_build_args.py`, `tests/build_info_ui_tests.cpp`, `tests/provenance/*` | New files of this packet |

No change to `include/glancelot/*`, `.github/*`, `scripts/ci/*`, `scripts/lead-*` or the version number.

## Failure cases covered

- No Git, no `.git`, and a source tree inside another repository: `local` and `dev` record `unknown`; `release` and `rc` fail.
- Bad suffix, kind or SHA, and a kind that doesn't fit its suffix: configure fails.
- Modified tracked files: see defect 1. This includes a tree changed after a clean configure.
- Paths with spaces, for both the checkout and the build folder.
- `SOURCE_DATE_EPOCH` fixes the build time.

Nothing uses the network: Git is asked only for `rev-parse` and `status`.

## Decisions taken

- **A modified tree blocks `release` and `rc`, and only warns for `dev`.** The alternative was a `-dirty` marker in `--version` and About. That changes the documented four-line output and the text users see, so it is a question below.
- **Untracked files don't count,** as in `git describe --dirty`. Counting them would block a release over a stray note.
- **A SHA passed with `GLANCELOT_GIT_SHA` is trusted.** It exists for trees where Git can't be asked.
- **The Windows file version has no SHA.** The resource is written at configure time, so a SHA there would go stale after a commit.
- **The Dockerfile check is skipped inside the Docker build stage** instead of copying the `Dockerfile` in. Every other run makes that check.

## Open questions for the lead

1. Should a `local` or `dev` build from a modified tree say so in About and `--version`? Today it shows the plain commit.
2. CI could pass `scripts/docker_build_args.py` output to `docker build`, so CI images get labels and the `sha-<SHA>` tag. That is a workflow change, so it is yours.
3. Are the "Partly" and "Not named" rows in the grant check accepted?

## Unverified

- **`docker build` was not run.** The lead's gate covers it. Run it once plain, and once with the arguments from `scripts/docker_build_args.py --kind release`, because the plain build leaves the labels empty and skips the label check. The label check's shell script was run here on its own against a stand-in for `--version`: it accepted matching values and refused a wrong version, revision and time.
- The full suite, `folder_grid` and `input_ui` were not run locally.
- No automated test covers the Windows file version. It was read by hand from a `local` build only, so the prerelease flag for `rc` and `dev` is unchecked.
- `AboutBuildInfo.qml` is tested on its own, offscreen. No automated test shows its rows with real values inside the Settings dialog: `translation_coverage_ui` doesn't link `build_info`, so the rows stay hidden there. Linking it would be a small follow-up. Nobody has looked at the page on a real display.
- Hosted CI is green on the code tip `767e16c` (run 50961120781: `viewer` 51 of 51, budget tests 7 of 7, `ci-ok` passed). The commit with this document needs its own run.

## Round 2

This round fixes findings 1, 2, 3, 4, 6 and 7 of `docs/verification/REL-01-REVIEW.md` (branch `claude/review-rel-01`). Finding 5 is a later packet.

| | |
| --- | --- |
| Reviewed head | `af16a323e95454ba06f8e4d949ec7c44db61c1d7` |
| Exact base | `07d2cbc6a05cb87bd6bd6c42652da809f7d167b2`, the merge of `main` at `c326602` into the reviewed head |
| Code tip | `1d1d638c580dcbb6e75b7184f543d699048141b9`. Only this handoff sits on top |
| Review with | `git show 07d2cbc` for the conflict, then `git diff 07d2cbc <branch tip>` |

**The merge had one conflict in code, so it needs a reviewer.** In root `CMakeLists.txt`, `main` added the `SafetyTests.cmake` and `En12Tests.cmake` includes at the place where this branch adds `ProvenanceTests.cmake`. All three lines are kept, REL-01's first. The order doesn't matter to any of them. `main` has since moved to `c26891d` (docs and CI tooling); it merges without a conflict and was not merged in.

### What changed

| Finding | Change |
| --- | --- |
| 1. Docker command carries on after a refusal | `docs/RELEASING.md` gets the arguments first and runs `docker build` only if the script succeeds, for sh and for PowerShell. The PowerShell version is one `if`/`else`, because a `throw` on its own line doesn't stop lines pasted after it |
| 7. Carriage returns in Git Bash | The script writes LF, so the sh command works in Git Bash too and needs no warning |
| 2. Stale `GLANCELOT_GIT_SHA` | In a Git checkout the value is compared with `HEAD`, at configure and in the build step. `release` and `rc` refuse a mismatch; `dev` and `local` record `HEAD` and warn. The clean-tree check always runs. Without Git, without `.git`, or inside another repository, the value is taken as given, as before |
| 3. Release tags on other images | A `local` build, or any build from a modified tree, gets one tag, `X.Y.Z-local`, `-modified` or `-local-modified`, and a warning |
| 4. Untracked files | `release` and `rc` refuse them, and `dev` warns, when they can end up in the build |
| 6. `PrivateBuild` | Written for `local` only |

### Fail-before evidence

The new tests, run against the product code of `07d2cbc`. For `provenance_configure`, one path in that copy was changed so that the scratch project could generate the Windows resource at all; the old code looked for the template in the scratch project.

`provenance_configure`: 82 checks pass and 32 fail. Shortened:

```text
FAIL: release_with_sha: resource has no PrivateBuild string        (also dev, rc)
FAIL: stale_release: configure is expected to fail                 (also stale_rc)
FAIL: stale_dev: output names "This dev build records HEAD"        (also stale_local; both record the old SHA)
FAIL: given_dirty: configure is expected to fail
FAIL: given_broken: configure is expected to fail
FAIL: given_build: a release configured with an older SHA fails to build
FAIL: untracked_release: translations/glancelot_zz.ts is refused   (also src/app/forgotten.hpp, ui/Forgotten.qml,
                                                                    and assets/brand/icons/ignored.png, which Git ignores)
FAIL: untracked_rc: configure is expected to fail
32 provenance configure check(s) failed
```

`docker_build_args`:

```text
FAIL: test_lines_end_in_lf_only            b'\r' unexpectedly found in b'--build-arg\r\nGLANCELOT_VERSION=0.1.0\r\n...
FAIL: test_only_a_clean_named_build_gets_release_tags
      ['viewer:0.1.0', 'viewer:sha-2a8b8966...'] != ['viewer:0.1.0-local']
FAIL: test_untracked_files_that_would_ship_are_refused      0 == 0 : translations/glancelot_zz.ts
FAIL: test_without_git_only_a_local_image_has_no_revision   ['viewer:0.1.0'] != ['viewer:0.1.0-local']
FAIL: test_documented_sh_command, test_documented_powershell_command
ERROR: test_shipped_paths_match_cmake      (there was no list to compare)
FAILED (failures=6, errors=1)
```

The two `test_documented_*` tests fail there for other reasons (the carriage returns, and no PowerShell block). So they were also run with this round's script and the old one-line commands put back in the document. Both fail at the exit code after a refusal, which is finding 1:

```text
FAIL: test_documented_powershell_command   AssertionError: 0 == 0
FAIL: test_documented_sh_command           AssertionError: 0 == 0
FAILED (failures=2)
```

`test_lines_end_in_lf_only` can fail only on Windows.

**Checks that pass on the old code.** 20 of the 52 new `provenance_configure` checks do, because they guard what must stay as it was. They were checked with mutations of the new code, in scratch copies:

| Mutation | What fails |
| --- | --- |
| `docs` added to the CMake folder list only | `harmless_release`, and `test_shipped_paths_match_cmake` ("Lists differ") |
| A given SHA refused inside another repository | `given_vendored` (2 checks) |
| A given SHA not lowercased | `given_release` (2 checks), and three others |
| Clean-tree check run for `local` too | `untracked_local` and `dirty_local`: "output does not mention the tree" |
| File flags changed, `local` string dropped | the `FILEFLAGS` check for all four kinds, and the `PrivateBuild` check for `local` |
| A stray `@` in the resource template | "resource has no unfilled placeholder" |

The other five were not made to fail: four "configure is expected to pass" lines (`stale_dev`, `stale_local`, `untracked_dev`, `untracked_local`) and one setup line.

### Tests on the code tip

Windows 11, MSVC, Qt 6.8.3, Ninja, Release, in a build slot. Only `glancelot` and `build_info_ui_tests` were built.

```text
1/3 Test #56: build_info .......................   Passed    0.34 sec
2/3 Test #57: provenance_configure .............   Passed   14.31 sec
3/3 Test #58: docker_build_args ................   Passed   16.29 sec
100% tests passed out of 3
```

`build_info`: 11 passed, 0 skipped. `provenance_configure`: 114 checks. `docker_build_args`: 12 cases, 0 skipped.

**Windows resource.** `glancelot.exe` (a `local` build) has `PrivateBuild` "local build" and the private-build flag. The generated `release` and `rc` resources have no such string, and `rc` has the prerelease flag. `rc.exe` compiled all three without an error.

`python scripts/ci/pr_guard.py --base origin/main --head-ref claude/rel-01-provenance`, on the code tip: `pr_guard: code=True, 0 error(s)`, with a notice that the PR has 1516 changed lines.

### For the gate

The review's gate list changes in one place. In the Docker build stage `docker_build_args` now skips **six** of its 12 cases, not two, because that stage has no Git, `Dockerfile` or `docs/`. This was checked in a copy of that stage's files, without Git: `Ran 12 tests ... OK (skipped=6)`. The gate must run from a tree with no untracked files in the folders named below.

### Decisions taken

- **What "can end up in the build" means.** Any untracked file under `app`, `assets`, `cmake`, `include`, `src` or `ui`, and `translations/glancelot_*.ts`. Whole folders, because a committed source can include a file nobody added. The cost is that a stray note in `src/` also stops a release. Untracked files in `tests`, `docs`, `scripts`, `docker`, build folders, the root and the rest of `translations/` don't count.
- **Files that Git ignores count in those folders,** because a CMake glob takes them too.
- **The list is in two files,** `cmake/ProvenanceGenerate.cmake` and `scripts/docker_build_args.py`. A test compares them.
- **A `.git` that Git can't read** (another owner, no commit yet) stops `release` and `rc` even when a SHA is given, since nothing shows that the value is current. A machine with no Git at all still accepts it.
- **`GLANCELOT_REVISION` stays `HEAD` for a modified `dev` or `local` image.** The review suggested dropping it. It also feeds the binary's `--version`, so it belongs with the modified-tree follow-up.
- **The `docker_build_args` time limit went from 60 to 180 seconds.** It takes about 27 seconds here, because it now starts more repositories and PowerShell.

### Files

`git diff --name-only 07d2cbc..1d1d638` lists nine files, all already in the grant check above: `app/glancelot_version.rc.in`, `cmake/Provenance.cmake`, `cmake/ProvenanceGenerate.cmake`, `cmake/ProvenanceTests.cmake`, `docs/RELEASING.md`, `scripts/docker_build_args.py`, `tests/provenance/docker_build_args_test.py`, `tests/provenance/probe/CMakeLists.txt`, `tests/provenance/run_configure_tests.cmake`. Nothing beyond the original grant and the files the lead accepted on the PR.

### Unverified

- `docker build` was not run, plain or release. The gate does that.
- No full application was built as `release` or `rc`; only their configure rules and Windows resources were checked.
- The full suite was not run locally.

### Open questions for the lead

None.
