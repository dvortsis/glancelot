# REL-01 handoff: build provenance

Written for: the lead, and the fresh reviewer of PR 28.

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
