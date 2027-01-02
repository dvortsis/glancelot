# Review of PR 51: Docker runs only where it is needed

- **Reviewed:** `lead/gate-docker-scope` at `c10db2f778bd973e1fe3a966d596f8c20718ccfc`, against `origin/main` at `c434979`
- **Date:** December 22, 2026. The reviewer wrote none of it
- **Verdict: CHANGES REQUIRED.** Three findings block. The workflow step itself is sound

## Blocking

**B1. A platform condition the script can't read counts as "no Linux code".** `scripts/ci/gate_scope.py:7` and `AGENTS.md` promise that Docker runs when in doubt. These cases print `docker=false`:

- *A macro that isn't in the list* (`gate_scope.py:27-28`, `:51-60`). This is already in the product: `src/app/system_contrast.hpp:37` defines `GLANCELOT_CONTRAST_GSETTINGS` for Linux only. The script sees no Linux code at lines 70 and 195, inside its blocks. The same happens with `__GNUC__`, `__has_include(<sys/inotify.h>)` and `CMAKE_CXX_COMPILER_ID`.
- *A condition over more than one line*, in C++ (a trailing `\`) or CMake. `if(WIN32` followed by `OR UNIX)` is even read as Windows only.
- *A CMake generator expression*, such as `$<$<PLATFORM_ID:Linux>:asound>`.
- *Code after `if(WIN32) return() endif()`*, which only Linux reaches.

Smallest fix: a condition that isn't on a short list of known neutral ones counts as Linux, conditions are joined before they are read, and `PLATFORM_ID` on a changed line counts. Build that list from a scan of every condition in the repository. It must include `GLANCELOT_BUILD_VIEWER`, which encloses most of `CMakeLists.txt`, and `BUILD_TESTING`. Otherwise almost every CMake change would ask for Docker.

**B2. Changes to what the image is built from are missed.** The hosted job builds from a full checkout, so it can't catch the first two.

- *A new top-level folder.* The `Dockerfile` copies named folders. `add_subdirectory(thirdparty)` with a new `thirdparty/` prints `docker=false`, and the image build then fails.
- *A test or CMake file that starts to read something outside the copied folders*, such as `docs/`.
- *A `find_package` over several lines.* `CMAKE_IMAGE` (`:35`) looks only at the changed line, so adding `Svg` on its own line is missed. `find_library` and a new library in `target_link_libraries` are missed too, although the decision says "a dependency".

Smallest fix: ask for Docker when a file is added outside the copied folders and the known document and tooling folders, and when a changed line falls inside a multi-line dependency call. The second case may be recorded as a known limit instead.

**B3. The commit that gets released can miss Docker.** The user decided that Docker runs for a release. `docs/RELEASING.md:89` runs it on the commit that the release *starts from*. Step 3 then merges a version change through the normal gate, and step 5 tags that new commit. For the version line alone the script prints `docker=false`. The image is first built from the released commit in step 6, after a tag that can't be moved. Move `-f docker=always` to the merged release commit, before the tag.

## Should `lead-merge.ps1` check `linux-viewer`?

**Yes, a check and not only a note, but it can follow in its own PR.** `ci-ok` passes with a red `linux-viewer` once the `ci-known-red` label is on (`build.yml`, `ci-ok` job), and `lead-merge.ps1` reads only `ci-ok`. So the one condition that replaces Docker rests on memory. The simplest rule is that a PR with code needs a successful `linux-viewer` on its head, unless its `local-gate` description says that Docker ran. Until then, the known-red paragraph in `AGENTS.md` ("Merging") should name this exception, because it now reads as if any known red check can be excused.

## Notes, not blocking

1. **Wrong answers without an error, from how it is run.** Started in a subfolder, `git diff -- <path>` finds nothing, so a real Linux change prints `docker=false`. `color.ui=always` does the same. The workflow runs at the root with default colours, so this affects only runs by hand. Run Git from the repository root, with `--no-color --no-ext-diff`.
2. A form feed in a file shifts the line numbers, because `splitlines()` splits there and Git doesn't. `split("\n")` fixes it.
3. `.gitattributes`, `.inc` files and names such as `LinuxWatcher.cpp` are not recognised.
4. The gated branch supplies its own `gate_scope.py`. A change to that file should ask for Docker.
5. **How often it asks:** of the last seven merges with product code, five ask for Docker (PRs 3, 9, 34, 40, 44) and two don't (5, 18). Of ten open PRs with product code, eight do. Batches will nearly always ask, so the saving is mostly for single PRs. Two rules ask more than they need to: every new QML file, because it imports Qt Quick, and a new `#ifdef Q_OS_WIN` block that holds only Windows code. An import that another QML file already has could be ignored.
6. The decision file gives the user's words correctly. `AGENTS.md` and the PR text also credit the user with "or what the image is built from", which the lead added. Say so in the decision file.
7. PR 53 changes the same step of the release checklist. The one that lands second will conflict there.
8. The documents otherwise agree with each other. The decision's list of Linux names leaves out `xcb`.

## The workflow step

The step was cut out of `windows-gate.yml` and run in PowerShell 7.6.11:

| Case | `RUN_DOCKER` |
| --- | --- |
| `auto`, this PR's head | `false` |
| `always` | `true` |
| `never` | `false` |
| `auto`, unknown commit | `true` |
| `auto`, clone without `origin/main` | `true` |

An empty `inputs.docker` on a push becomes `auto`. If `python` is missing, the step fails and so does the gate. The ref name reaches the script only through an environment variable, so it can't inject code. A gate on a commit that is already in `main` has no diff and runs Docker.

## What was run

`python scripts/ci/test_gate_scope.py`:

```
Ran 6 tests in 3.192s
OK
```

Own cases, each a small repository with two commits (extract):

```
MISS unknown Linux-only macro | docker=false
MISS __has_include(sys/inotify.h) | docker=false
MISS continued #if | docker=false
ok   elif chain linux | docker=true
ok   CRLF else | docker=true
MISS form feed shift | docker=false
ok   non-ascii, space | docker=true
ok   brackets in name | docker=true
MISS run from a subfolder | docker=false
MISS color.ui=always | docker=false
MISS multi-line find_package | docker=false
MISS multi-line if WIN32 OR | docker=false
MISS return() then Linux only | docker=false
MISS genex Linux | docker=false
ok   MSVC else | docker=true
MISS new top-level folder used by CMake | docker=false
ok   LICENSE renamed | docker=true
ok   Qt Quick import | docker=true
```

## Not verified

- No gate, app build or Docker build was run. That a missing folder breaks the image follows from the `Dockerfile`.
- The step has not run on the self-hosted runner.
- The Windows `viewer` job of this PR was still running at the time of the review.
