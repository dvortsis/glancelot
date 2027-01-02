# Offline package tools

These tools turn a finished build into the files that people download. How a
release uses them is in docs/RELEASING.md, "Packages and the installer".
docs/verification/PLATFORM-01.md has the measured results of October 2026.

artifacts.py uses Python's standard library. It seals
a newly generated staging directory, writes deterministic ZIP or tar.gz artifacts,
independently verifies their actual contents and compares two measured artifacts.
Its extract command first verifies the archive and writes only validated entries
into a new directory, with bounded allocation and normalized modes/times.
No command deletes an existing output or modifies a shipped payload.

The staging directory must contain .glancelot-package-staging with exact bytes
`1\n`. All staged symlinks must be materialized by the packaging wrapper. The
internal provenance.json inventories every payload SHA256, size, executable bit
and directory, excluding itself. An external archive-name.json hashes the completed
archive and internal manifest, avoiding circular/self hashes. These are integrity
checks, not digital signatures or proof that a declared source revision built a binary.

Source identity has commit, dirty and origin fields. --repo reads Git; alternatively
--source-identity accepts an orchestrator-provided JSON object explicitly marked
origin=declared for runtimes without Git. Build identity requires actual application,
Qt/compiler/CMake versions, configuration, C++ standard and path-free flag tokens.
Only pinned Qt 6.8.3 / C++20 and Windows/Linux x86_64 targets are accepted.

Pass an explicit --epoch (SOURCE_DATE_EPOCH). Archive entry ordering, modes, user/group
and times are normalized. ZIP uses its two-second timestamp precision; tar and
provenance retain the actual supplied epoch. Repackaging identical staged payloads
can prove archive reproducibility; two separate compiled builds are still required
before claiming compiler output is reproducible.

```text
python tools/platform/artifacts.py seal NEW_STAGE --repo . --build-info BUILD_INFO.json --target windows-x86_64 --epoch EPOCH --executable bin/glancelot.exe --executable bin/glancelot-decoder.exe
python tools/platform/artifacts.py verify-tree NEW_STAGE
python tools/platform/artifacts.py archive NEW_STAGE NEW_ARCHIVE.zip --format zip
python tools/platform/artifacts.py verify-archive NEW_ARCHIVE.zip
python tools/platform/artifacts.py compare FIRST.zip SECOND.zip
python tools/platform/test_artifacts.py -v
```

Compare prints archive-byte, executable, payload and metadata equality plus added/removed/changed
payload paths. Exit 0 means archive bytes match; exit 1 means they differ. Invalid
packages fail verification before comparison. It never describes matching version
strings alone as byte reproducibility.

The verifier rejects inventory omissions/extras, duplicate and case-colliding paths,
traversal, changed payloads/modes/timestamps, link/extension entries and digest
mismatches. Entry count, file/total sizes, manifest size and archive metadata allocation
are bounded. Tests use disposable generated files and actual archives, including
corruption and path attacks; they do not require user media or external services.
ZIP entries use the stored method. Compressed/encrypted ZIP entries are rejected
before opening any payload decoder; a small advertised size cannot request an
unbounded codec dictionary. Linux tar.gz uses the fixed-window gzip decoder.
New manifests sort exact relative path components consistently across hosts.
Verification compares complete inventories independently of array ordering, so
valid older manifests remain portable; all paths, sizes, hashes, modes, duplicates
and extra/missing-entry checks still apply.

`artifacts.py checksums FOLDER/SHA256SUMS FILE...` writes the list that `sha256sum -c`
reads. notices.py writes the folder `licenses` of a package from its program files
and Qt's SBOM documents, and stops at a program file that it doesn't know.
windows_installer.ps1 makes the installer from a sealed folder (installer.iss), and
windows_installer_check.ps1 tries it on a machine that is thrown away.

## Build, smoke and compare

Use the project-local Python on Windows. Outputs must be new. EPOCH is an explicit
Unix timestamp; use the same value and clean source revision for repeat experiments.

```powershell
$epoch = [long](git show -s --format=%ct HEAD)
./tools/platform/windows_package.ps1 -Output .cache/package-windows -Epoch $epoch
./tools/platform/linux_package.ps1 -Output .cache/package-linux -Epoch $epoch
python tools/platform/artifacts.py extract .cache/package-windows/Glancelot-windows-x86_64.zip .cache/extracted-windows
python tools/platform/package_smoke.py .cache/extracted-windows .cache/windows-smoke
python tools/platform/qualification.py --package .cache/extracted-windows --smoke .cache/windows-smoke/smoke.json --output .cache/windows-matrix.json --case W-NATIVE
python tools/platform/repeat_build.py --target windows --output .cache/repeat-windows --epoch $epoch
python tools/platform/repeat_build.py --target linux --output .cache/repeat-linux --epoch $epoch
```

Windows defaults to scripts/build.ps1 -Test -Package before sealing. Explicit
-UseExistingBuild (alias -UseExistingDeployment) skips that invocation and requires
-SourceIdentity pointing to a recorded source object with commit, dirty and
origin="declared". This packages an explicitly identified existing build and does
not create fresh compilation/test evidence or label an old binary as current HEAD.
For example, preserve the source object from its original verified provenance and
mark its origin declared; never guess the build's revision from version strings.
Every archive uses a new CMake deployment prefix, copying notices and Qt SBOMs
directly from their sources, so old plugins and nested SBOM copies in dist are not
inherited. Freshly deployed executable hashes must match the selected build.
Run package
commands serially because the existing Windows deployment directory is shared
within this worktree. Linux requires WSL Ubuntu/Docker on Windows, or use
tools/platform/linux_package.sh --output NEW_OUTPUT --epoch EPOCH on Linux.
The Qt toolchain image is resolved to its exact Docker ID; its source build and
full CTest suite precede packaging. Independent runtime extraction, ELF audit,
software-GL X11 smoke and a qualification matrix must pass before export. No Qt SDK
or source checkout is present in that runtime. The normal browser image is separate.

Repeat builds require clean Git state, create fresh build directories and force
two separate Linux compilations. comparison.json records actual archive hashes,
executable/payload/metadata equality and changed files. Exit 1 reports differing
archive bytes; it is a measured result, not permission to claim reproducibility.
Exit 2 indicates an invalid or failed experiment and does not establish a comparison.
Read QUALIFICATION-MATRIX.md for physical gates and evidence reuse checks.
