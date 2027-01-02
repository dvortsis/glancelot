# Commits, versions and releases

Written for: every session that commits to Glancelot, and the lead when it prepares a release. The rule took effect on November 6, 2026 (decision: `docs/decisions/2026-11-05-conventional-commits-semver.md`).

The chain this keeps verifiable:

```text
Conventional Commit -> semantic version -> immutable Git tag -> build with provenance -> About / --version
```

## Commits

Every commit subject follows [Conventional Commits](https://www.conventionalcommits.org/):

```text
type(scope): imperative description
```

- **Subject:** at most 100 characters, imperative, lowercase type and scope, and no full stop at the end. The scope is optional.
- **Body:** after a blank line, say why, plus anything a reviewer needs.
- **Trailers:** packet work adds `Task: <TASK-ID>`, for example `Task: A1`, so release notes and reviews can trace a change to its queue row. Keep the `Co-Authored-By` attribution line where it applies.

| Type | Use | Version effect |
| --- | --- | --- |
| `feat` | A capability a user can see or use | minor |
| `fix` | A defect a user or operator can notice | patch |
| `perf` | A measured performance improvement; put the numbers in the body | patch |
| `refactor` | Restructuring with no behaviour change, such as EN-07's command move | none |
| `test` | Tests only | none |
| `docs` | Documentation, handoffs, reviews, evidence, the queue | none |
| `build` | CMake, dependencies, Qt, Docker image, packaging | none |
| `ci` | `.github/workflows`, `scripts/ci`, gate and merge tooling | none |
| `chore` | Maintenance that fits no type above | none |
| `revert` | Reverting an earlier commit; name its SHA in the body | as reverted |

**Breaking changes** add `!` after the scope (`feat(settings)!: ...`) or a `BREAKING CHANGE:` footer describing what breaks and how users recover. For a desktop viewer, breaking means:
- a settings, workspace, recovery or journal file an earlier version can no longer read, or that this version can't read from an earlier one;
- a removed or renamed command-line option;
- a removed feature;
- a shortcut whose meaning changes.

**Scopes** name durable subsystems, not directories or tasks. Prefer these:

| Scope | Area |
| --- | --- |
| `grid`, `viewer`, `canvas`, `tree`, `slideshow`, `compare` | Browsing and viewing surfaces |
| `ui`, `theme`, `a11y`, `i18n`, `input` | Shared QML, theme tokens, accessibility, translations, shortcuts and command routing |
| `decode`, `render`, `cache`, `io`, `fs`, `platform`, `monitor`, `recovery` | Core subsystems |
| `ops`, `export`, `metadata`, `assets`, `journal` | File operations, export, metadata and sidecars, asset grouping, the operation journal |
| `contracts` | Frozen headers and `docs/contracts/` |
| `docker`, `deps`, `release` | Container, third-party dependencies, versions and releases |
| `guard`, `gate` | CI checks, and the gate and merge tooling |
| `queue`, `handoff`, `review`, `evidence` | Lead and review bookkeeping |

`guard` checks the scope's form (lowercase words joined by hyphens), not this list. Add a new scope here in the same PR that first uses it.

**Merge commits** are exempt, whatever their subject. That covers GitHub's `Merge pull request #N ...`, git's `Merge remote-tracking branch ...` and the lead's `merge: origin/main into ... (lead, landing lane)`. A non-merge commit whose subject only starts with "Merge" is not exempt. Git's and GitHub's own `Revert "<subject>"` and `Reapply "<subject>"` are accepted, as commits and as PR titles; name the reverted SHA in the body. `fixup!` and `squash!` commits are fine locally but must be squashed before pushing.

**Pull request titles** follow the same format, because GitHub's merge commit carries the title. A packet PR ends its title with the task, for example `feat(grid): incremental cancellable folder listing (A1)`, and lead bookkeeping uses `docs(queue): ...` or `docs(evidence): ...`. PRs 1 to 18 were opened before the rule. They keep their `<TASK-ID>: <title>` titles. Their commits aren't checked, because their branches already mix several older styles and are never reworded, though sessions use the new format there from now on. The lead's `lead/integrate-<n>` batches carry those commits unchanged, so their commits aren't checked either; the lead batches only PRs whose own `guard` passed. A new PR stacked on one of those branches runs that branch's older `guard` until it is retargeted to `main`. Before pushing it, check its own commits with `main`'s copy of the linter: `git show origin/main:scripts/ci/commit_lint.py > <temp file>`, then `python <temp file> --range origin/<parent branch>..HEAD`. To run `pr_guard` locally for an old PR, pass `--pr <number>`.

**Enforcement:**
- `scripts/ci/pr_guard.py` (the `guard` job, so `ci-ok`) fails a PR whose title, or any non-merge commit committed on or after November 6, 2026, breaks the format. Earlier commits are exempt: shared history is never rewritten to fit this rule (AGENTS.md: no rebasing or force-pushing shared branches).
- The local hook `scripts/hooks/commit-msg` runs the same check as you commit. It is opt-in: enable it once per clone with `git config core.hooksPath scripts/hooks`. It is enabled on the shared clone on the lead's PC only if the user turns it on, because it is persistent configuration. `guard` enforces the rule either way. To check a branch before pushing: `python scripts/ci/commit_lint.py --range origin/main..HEAD`.

Examples:

```text
feat(grid): show more rows in folders over 100,000 entries
fix(grid): keep a menu selection made while a folder loads
perf(fs): list directories on a worker with bounded batches
refactor(ui): move feature commands into their components
test(recovery): wait for the checkpoint instead of sleeping
docs(evidence): record the PR 9 gate
ci(guard): check commit subjects and PR titles
build(docker): pin the Qt archive checksum
```

## Versions

- **One source.** The version is `project(Glancelot VERSION X.Y.Z)` in the root `CMakeLists.txt`. Nothing else holds a hand-written version. Every other copy (About, `--version`, the Windows file version, Docker labels) is derived from it at build time. Never write a Git SHA into a source file.
- **[Semantic Versioning](https://semver.org/) 2.0.0,** `MAJOR.MINOR.PATCH`.
- **While the version is 0.y.z** (it is 0.1.0 now): a breaking change or a `feat` raises MINOR, and `fix` or `perf` raises PATCH. 1.0.0 is a product decision for the user, and after it a breaking change raises MAJOR.
- **Pre-releases.** Use `X.Y.Z-rc.N` for release candidates and `X.Y.Z-dev.N` for development builds that are handed out. A pre-release suffix is passed to the build as the CMake cache variable `GLANCELOT_VERSION_SUFFIX` (REL-01), never edited into `project()`. Promote only a commit that has passed the gate.

## Releases

Publishing is outward, so only the lead prepares a release, and only after the user approves that release. Checklist:

1. Start from `main` on a commit that passed the full gate, with a clean tree, `git fetch --tags`, and the current version read from `CMakeLists.txt`.
2. List commits since the previous tag (`git log --no-merges vPREV..HEAD --format=%s`), check each one's type against its diff, and choose the version from the table above.
3. Raise the version in `CMakeLists.txt` in a `chore(release): X.Y.Z` PR through the normal merge gate, with the release notes, grouped by `feat`, `fix` and `perf` and naming every breaking change, in `docs/releases/X.Y.Z.md`.
4. Fuzz the metadata parser for 60 minutes on the merged commit: `gh workflow run build.yml --ref main -f minutes=60`. This is the `fuzz-smoke` job with `-max_len=262144`. It must pass, and the run's head SHA must be the commit you tag. The public log withholds the details of a failure: reproduce it as `tests/fuzz/corpus/README.md` says, keep the input private, and don't tag until it is fixed. On the same commit, run the full gate with Docker, whatever changed: `gh workflow run windows-gate.yml --ref main -f docker=always`. Both parts must pass before the tag.
5. Tag the merged commit `vX.Y.Z` (annotated). Tags are immutable: never move or delete a published tag, and fix a bad release with a new patch.
6. Build once from that tag with provenance injected (see [Packages and the installer](#packages-and-the-installer)), and ship the same artifacts under every name. Docker images get both `X.Y.Z` and `sha-<full SHA>` tags, plus the OCI `version`, `revision` and `created` labels. `latest`, if used at all, is only a convenience alias.
7. Check the built app's About and `--version` show the version and short SHA, and record the artifacts' digests as the rollback target.

8. Run [the install runbook](runbooks/INSTALL.md) with the files of step 6 before anyone else gets them.

Before step 5, finish the [dependency security review](#dependency-security-review) for the commit to be tagged. A row that is unknown or needs a fix stops the release.

## Packages and the installer

A release has four files: `Glancelot-windows-x86_64-setup.exe`, `Glancelot-windows-x86_64.zip`, `Glancelot-linux-x86_64.tar.gz` and `SHA256SUMS`. All come from one clean checkout of the tag on machines that are made for the job. [`F6-RELEASE-JOB.md`](handoff/F6-RELEASE-JOB.md) has the proposed job.

```powershell
$epoch = [long](git show -s --format=%ct HEAD)
./tools/platform/windows_package.ps1 -Output <new folder> -Epoch $epoch -Kind release
./tools/platform/windows_installer.ps1 -Package <that folder>/Glancelot -Output <that folder>
```

```sh
docker build --target qt -t glancelot-qt:6.8.3 .
GLANCELOT_QT_IMAGE=glancelot-qt:6.8.3 tools/platform/linux_package.sh --output <new folder> --epoch "$(git show -s --format=%ct HEAD)" --kind release
python3 tools/platform/artifacts.py checksums <folder>/SHA256SUMS <folder>/*.exe <folder>/*.zip <folder>/*.tar.gz
```

For a release candidate, use `-Suffix '-rc.1'` in place of `-Kind release`, and `--suffix=-rc.1` for Linux. The quotes matter: without them, PowerShell cuts the suffix in two.

- **Installer.** It is made with Inno Setup, from the same sealed folder as the zip. Take the version and checksum from the proposed job, and compare the checksum before you start the download. The installer is for one person and never asks for an administrator. `tools/platform/windows_installer_check.ps1` tries install, upgrade and uninstall, on a machine that is thrown away.
- **Notices.** `tools/platform/notices.py` writes the folder `licenses` of each package. It fails for a program file that it doesn't know. For a release or a release candidate it also fails while the text of a licence is missing from `tools/platform/licenses`, or a licence is unconfirmed, so neither can be made before they are all there. To try the packages before that, use `-Suffix '-dev.1'`, and give those files to nobody.
- **Sources.** THIRD_PARTY_NOTICES.md names the exact source archives of Qt and libtiff. Before each release, check that every address still answers. If one doesn't, attach the archive to the release.
- **Not signed.** The Windows files have no signature. Put this on the download page:

> Glancelot isn't signed yet, so Windows may show "Windows protected your PC" when you start it. Select **More info**, then **Run anyway**, if you downloaded it from this page. You can [check your download](https://github.com/dvortsis/glancelot/blob/main/docs/INSTALLING.md#check-your-download) against `SHA256SUMS` first. On a PC with Smart App Control on, Windows may block Glancelot completely, the portable version too, and there is no way to allow a single app.

## Files that a later version reads

Glancelot keeps six kinds of files in its settings folder: `settings.json`, `sessions.json` (the window slots), the recovery checkpoints inside `settings.json`, the `journal` folder of file operations, `marks-to-save-<n>.json` (marks that couldn't be written; `tests/kept_marks_tests.cpp` has its bytes), and `marks-saved-late` (one time in milliseconds, as digits). Every 1.x version reads what an earlier 1.x version wrote.

- **Only add.** A new key is fine, and a file without it must still work. Never rename or remove a key, give it another meaning or another kind of value, or change the order of an enumeration whose number is stored. Something that can't be done this way is a breaking change.
- **Keep what you don't know.** A version leaves keys that it doesn't know as they are, because a newer version may have written them.
- **At most 32 levels in `settings.json`.** A file whose lists and objects are nested deeper isn't used and isn't changed (`src/app/settings_nesting.hpp`). The deepest that the app writes today has 10. An older version keeps its limit, so stay far below it.
- `tests/persisted_format_tests.cpp` reads the files in `tests/fixtures/persisted/1.0` and writes the journal's lines again, byte for byte. It fails when a key is renamed.
- **A new key in `settings.json`** also goes into `src/app/settings_keys.hpp` and, with a value that isn't the default, into the newest fixture. Until 1.0.0 is out that is the folder `1.0`. After that, a released folder never changes: copy it to one for the version you work on, add the key there, and let the test read both.
- The names and paths in the fixtures are made up. Never commit files from a real settings folder. `.gitattributes` keeps their line ends, because each journal line has a checksum.

## Dependency security review

Before each release, check every security issue published for the libraries we ship. The first review is [`docs/verification/QT-PATCH-REVIEW/README.md`](verification/QT-PATCH-REVIEW/README.md).

1. **List what ships.** Take the versions from the Qt component lists (`qt-sbom` in the Windows package, `/opt/Qt/sbom` in the image). List the plugin files in the finished package and in the image. Read ICU's version from the `libicu*.so.*` files, because the Qt lists may not have it.
2. **Read each source** below, from the last review's date on.
3. **Give every entry a row** with its identifier, link, module, severity, first fixed version and result. The result is one of these:
   - *Not affected*: the module isn't shipped, or our code never does what the issue needs. Name the file and line.
   - *Mitigated*: say what limits it.
   - *Needs a fix*: our code meets the issue's conditions and nothing limits it.
   - *Unknown*: the sources don't settle it. Never guess an identifier, a version or a severity.
4. **Keep open rows short in public.** A row that needs a fix or is unknown gets only the identifier, the module and the result, until the fix ships or the question is settled. Send the lead everything else privately, suspicions included. The same goes for commit messages, the pull request, its comments and the handoff: text that is removed later stays in the history.
5. **Check the old reasons again.** A new format, a network feature, rich text, a user-supplied font or a user-written search pattern can turn "not affected" into "affected".
6. **Rebuild the Linux image without the build cache,** so that it takes in Ubuntu's own fixes.

| Component | Where to look |
| --- | --- |
| Qt | [Security advisories](https://www.qt.io/security-advisories), and the patches at <https://download.qt.io/archive/qt/6.8/>. Compare the two, because a patch can be there without an advisory. Severity is in the [CVE record](https://www.cve.org/) |
| ICU (Linux image) | [ICU releases](https://github.com/unicode-org/icu/releases), [ICU advisories](https://github.com/unicode-org/icu/security/advisories) and [Debian: icu](https://security-tracker.debian.org/tracker/source-package/icu) |
| libtiff | [Release notes](https://libtiff.gitlab.io/libtiff/releases/) and [Debian: tiff](https://security-tracker.debian.org/tracker/source-package/tiff). Many fixes have only an issue number |
| libwebp | [Release notes](https://github.com/webmproject/libwebp/blob/main/NEWS) and [Debian: libwebp](https://security-tracker.debian.org/tracker/source-package/libwebp) |
| libpng | [Advisories](https://github.com/pnggroup/libpng/security/advisories) |
| libjpeg-turbo | [Change log](https://github.com/libjpeg-turbo/libjpeg-turbo/blob/main/ChangeLog.md) and [Debian: libjpeg-turbo](https://security-tracker.debian.org/tracker/source-package/libjpeg-turbo) |
| zlib | [Change log](https://github.com/madler/zlib/blob/develop/ChangeLog) and [Debian: zlib](https://security-tracker.debian.org/tracker/source-package/zlib) |
| FreeType | [Changes](https://github.com/freetype/freetype/blob/master/docs/CHANGES) and [Debian: freetype](https://security-tracker.debian.org/tracker/source-package/freetype) |
| HarfBuzz | [Advisories](https://github.com/harfbuzz/harfbuzz/security/advisories) and [Debian: harfbuzz](https://security-tracker.debian.org/tracker/source-package/harfbuzz) |
| PCRE2 | [Advisories](https://github.com/PCRE2Project/pcre2/security/advisories) (more than one page) |
| SQLite | [CVE list](https://www.sqlite.org/cves.html), while the image still has Qt's SQL plugin |

## Build provenance

Every distributable build carries the semantic version, the full Git SHA (with the short SHA for display), a UTC ISO 8601 build time taken once per build, and the build kind (`release`, `rc`, `dev` or `local`). The app shows them in About and prints them for `--version`. No network is involved: the viewer sends nothing anywhere (AGENTS.md). A release build fails if it can't determine the SHA.

REL-01 implements this in `cmake/Provenance.cmake` and `src/app/build_info.*`.

**CMake cache variables:**

| Variable | Values | Default |
| --- | --- | --- |
| `GLANCELOT_VERSION_SUFFIX` | empty, `-rc.N` or `-dev.N` (N without leading zeros) | empty |
| `GLANCELOT_BUILD_KIND` | `release`, `rc`, `dev` or `local` | empty: `-rc.N` gives `rc`, `-dev.N` gives `dev`, no suffix gives `local`. A release is never inferred |
| `GLANCELOT_GIT_SHA` | the full 40- or 64-character commit SHA, for a tree without Git | empty: ask Git about this source tree |

**Rules, checked at configure time:**
- `release` and `local` take no suffix; `rc` needs `-rc.N` and `dev` needs `-dev.N`.
- `release` and `rc` fail when no SHA can be determined: no Git, not a checkout, or a source tree that is only a subdirectory of another repository (its host's SHA is never used).
- `release` and `rc` also fail when the tree differs from `HEAD`, because the SHA would not describe what is built. `dev` warns and `local` says nothing. These count: changed tracked files, and untracked files that can end up in the build, which are those under `app`, `assets`, `cmake`, `include`, `src` and `ui`, and catalogs matching `translations/glancelot_*.ts`. Files that Git ignores count there too. Untracked files anywhere else don't. A file that Git was told not to check (`assume-unchanged`, `skip-worktree`) counts as changed. The build step repeats the check, and `scripts/docker_build_args.py` applies the same rule.
- `GLANCELOT_GIT_SHA` is taken as given only where Git can't answer: no Git, no `.git`, or a tree inside another repository. In a Git checkout it is compared with `HEAD`, because CMake keeps the value in its cache after new commits. If they differ, `release` and `rc` fail, and `dev` and `local` record `HEAD` and warn. `release` and `rc` also fail when there is a `.git` but Git can't read it. `-UGLANCELOT_GIT_SHA` clears it.
- `dev` without a SHA warns and records `unknown`; `local` records `unknown` quietly.
- `SOURCE_DATE_EPOCH`, when set, fixes the build time, for reproducible builds. Set it for both the configure and the build command; if only one has it, the build step writes the time again.

**What the build does.** The values go into one generated translation unit, `build_info_values.cpp` in the build tree, never into a tracked source file. Every build re-reads `HEAD`, so a new commit needs no reconfigure. The file is rewritten only when the version, SHA, kind, `SOURCE_DATE_EPOCH` or its template change; then only that file is recompiled and the executables are relinked. The build time is taken when the file is written, so a fresh build has one build time. On Windows, `glancelot.exe` gets a VERSIONINFO resource: the numeric `X.Y.Z.0` file and product version, the full version string, and the prerelease flag for `rc` and `dev`. Only a `local` build has the private-build flag and a `PrivateBuild` string.

**Commands:**

```sh
# Release (from the tagged commit, clean tree)
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DGLANCELOT_BUILD_KIND=release
# Release candidate (kind rc inferred)
cmake -S . -B build-rc -G Ninja -DCMAKE_BUILD_TYPE=Release -DGLANCELOT_VERSION_SUFFIX=-rc.1
# A tree without .git (source archive)
cmake -S . -B build -G Ninja -DGLANCELOT_BUILD_KIND=release -DGLANCELOT_GIT_SHA=<full SHA>
```

On Windows, pass the same `-D` options to CMake.

**`--version`** prints four lines:

```text
Glancelot 0.1.0-rc.1 (0123456)
commit: 0123456789abcdef0123456789abcdef01234567
built: 2026-11-12T08:09:10Z
kind: rc
```

A build without a SHA prints `(unknown)` and `commit: unknown`. About shows the same values: the version in its heading, then the short commit (the full SHA is in its tooltip and accessible description), the build time and the kind. Values are selectable for copying.

**Docker.** The build context has no `.git`, so the commit and the label values come in as build args. `scripts/docker_build_args.py` prints them for the checkout: the version from `project()`, the suffix, the kind, `git rev-parse HEAD`, and one UTC instant, passed as both `SOURCE_DATE_EPOCH` and the created label. With `--image NAME` it also prints the `NAME:X.Y.Z` and `NAME:sha-<full SHA>` tags. A `local` build, or any build from a modified tree, gets neither: its one tag is `NAME:X.Y.Z-local`, `-modified` or `-local-modified` (after any suffix), and the script warns.

Get the arguments first, and build only if the script succeeds. Never put the script inside the `docker build` command: when it refuses, the shell still runs a plain `docker build .`, which succeeds and looks like a release.

In sh or bash, Git Bash included:

```sh
build_args=$(python3 scripts/docker_build_args.py --kind release --image glancelot-browser) &&
  docker build $build_args .
```

In PowerShell:

```powershell
$buildArgs = $null
$buildArgs = @(python scripts/docker_build_args.py --kind release --image glancelot-browser)
if ($buildArgs -and $LASTEXITCODE -eq 0) { docker build @buildArgs . } else { throw 'docker_build_args.py refused; nothing was built' }
```

For a release candidate, replace `--kind release` with `--suffix=-rc.N`, with the `=`.

The image gets the `org.opencontainers.image.version`, `revision` and `created` labels. The build stage fails if a given label arg disagrees with what the binary's `--version` reports. A plain `docker build .` still works: it is a `local` build with an `unknown` commit and empty labels.
