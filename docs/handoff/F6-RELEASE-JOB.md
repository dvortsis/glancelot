# F6: proposed release job

A proposal for the lead, who owns `.github/workflows`. Nothing runs from this file, and none of it has been run.

It starts from a tag, builds on GitHub's own clean machines and ends with a **draft** release that only people with write access see. Publishing the draft stays a click by the user.

- No job names a self-hosted runner, and no event of a pull request starts it.
- Every job can only read. Only `publish`, which builds nothing, may write, and only to releases.
- The caches of other jobs aren't used, so that nothing from an earlier run gets into a release.
- The tag has to match `project(... VERSION)` and be on `main`.

Before the first use: put the missing licence texts in place (the handoff lists them), or the two build jobs stop with the names, for a release candidate too. If the user wants a second lock, give the repository an environment `release` with the user as its reviewer, and add `environment: release` to `publish`.

```yaml
name: release
on:
  push:
    tags: ['v[0-9]+.[0-9]+.[0-9]+', 'v[0-9]+.[0-9]+.[0-9]+-rc.[0-9]+']
permissions:
  contents: read
concurrency:
  group: release-${{ github.ref }}
  cancel-in-progress: false
jobs:
  identity:
    runs-on: ubuntu-24.04
    timeout-minutes: 10
    outputs:
      kind: ${{ steps.tag.outputs.kind }}
      suffix: ${{ steps.tag.outputs.suffix }}
      version: ${{ steps.tag.outputs.version }}
      epoch: ${{ steps.tag.outputs.epoch }}
    steps:
      - uses: actions/checkout@11d5960a326750d5838078e36cf38b85af677262 # v4.4.0
        with:
          fetch-depth: 0
          persist-credentials: false
      - id: tag
        env:
          TAG: ${{ github.ref_name }}
        run: |
          set -euo pipefail
          version=$(sed -nE 's/^project\(Glancelot VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)
          suffix=${TAG#"v$version"}
          if [ -z "$suffix" ]; then kind=release; elif [[ "$suffix" =~ ^-rc\.(0|[1-9][0-9]*)$ ]]; then kind=rc
          else echo "The tag $TAG doesn't match version $version in CMakeLists.txt" >&2; exit 1; fi
          git merge-base --is-ancestor HEAD origin/main || { echo 'The tagged commit is not on main' >&2; exit 1; }
          if [ "$kind" = release ]; then test -f "docs/releases/$version.md"; fi
          { echo "kind=$kind"; echo "suffix=$suffix"; echo "version=$version$suffix"; echo "epoch=$(git show -s --format=%ct HEAD)"; } >> "$GITHUB_OUTPUT"

  windows:
    needs: identity
    runs-on: windows-2022
    timeout-minutes: 150
    env:
      GLANCELOT_BUDGET_ADVISORY: '1' # as in build.yml; the gate has checked the budgets on this commit
      QT_PLUGIN_PATH: ''
    steps:
      - uses: actions/checkout@11d5960a326750d5838078e36cf38b85af677262 # v4.4.0
        with:
          persist-credentials: false
      - uses: jurplel/install-qt-action@b344308e4483fc892e0d27b3cd1b173ebdd95f06 # v4.5.0
        with:
          version: '6.8.3'
          arch: win64_msvc2022_64
          modules: qtshadertools qtimageformats
          cache: false
      - name: Build, test and package
        shell: pwsh
        env:
          KIND: ${{ needs.identity.outputs.kind }}
          SUFFIX: ${{ needs.identity.outputs.suffix }}
          EPOCH: ${{ needs.identity.outputs.epoch }}
        run: |
          $env:QT_PLUGIN_PATH = '' # the Qt action sets it for later steps
          ./tools/platform/windows_package.ps1 -Output "$env:RUNNER_TEMP/package" -Epoch $env:EPOCH -BuildDir build-release -QtRoot $env:QT_ROOT_DIR -Kind $env:KIND -Suffix $env:SUFFIX
      - name: Start the package
        shell: pwsh
        run: |
          $ErrorActionPreference = 'Stop'
          $env:QT_PLUGIN_PATH = ''
          python tools/platform/artifacts.py extract "$env:RUNNER_TEMP/package/Glancelot-windows-x86_64.zip" "$env:RUNNER_TEMP/extracted"
          if ($LASTEXITCODE) { throw 'The package could not be extracted.' }
          python tools/platform/package_smoke.py "$env:RUNNER_TEMP/extracted" "$env:RUNNER_TEMP/smoke"
          if ($LASTEXITCODE) { throw 'The package does not work.' }
      - name: Inno Setup, checked before it starts
        shell: pwsh
        run: |
          $ErrorActionPreference = 'Stop'
          $file = "$env:RUNNER_TEMP/innosetup.exe"
          Invoke-WebRequest https://github.com/jrsoftware/issrc/releases/download/is-7_1_1/innosetup-7.1.1-x64.exe -OutFile $file
          if ((Get-FileHash $file -Algorithm SHA256).Hash -ne '8a5a6711c3766a6e5fb74f280ba0e3551e719ce94538d901fdbd1f8f9920b3f0') { throw 'Inno Setup has another checksum.' }
          $setup = Start-Process $file '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/CURRENTUSER', "/DIR=$env:RUNNER_TEMP\inno" -Wait -PassThru
          if ($setup.ExitCode) { throw 'Inno Setup could not be installed.' }
      - name: Installer
        shell: pwsh
        run: |
          $ErrorActionPreference = 'Stop'
          ./tools/platform/windows_installer.ps1 -Package "$env:RUNNER_TEMP/package/Glancelot" -Output "$env:RUNNER_TEMP/package" -Compiler "$env:RUNNER_TEMP/inno/ISCC.exe"
          ./tools/platform/windows_installer_check.ps1 -Package "$env:RUNNER_TEMP/package/Glancelot" -Setup "$env:RUNNER_TEMP/package/Glancelot-windows-x86_64-setup.exe"
      - uses: actions/upload-artifact@ea165f8d65b6e75b540449e92b4886f43607fa02 # v4.6.2
        with:
          name: windows
          path: |
            ${{ runner.temp }}/package/*.exe
            ${{ runner.temp }}/package/*.zip
          if-no-files-found: error

  linux:
    needs: identity
    runs-on: ubuntu-24.04
    timeout-minutes: 150
    steps:
      - uses: actions/checkout@11d5960a326750d5838078e36cf38b85af677262 # v4.4.0
        with:
          persist-credentials: false
      - name: Build, test, package and start
        env:
          GLANCELOT_QT_IMAGE: glancelot-qt:6.8.3
          KIND: ${{ needs.identity.outputs.kind }}
          SUFFIX: ${{ needs.identity.outputs.suffix }}
          EPOCH: ${{ needs.identity.outputs.epoch }}
        run: |
          set -eu
          docker build --target qt -t "$GLANCELOT_QT_IMAGE" .
          sh tools/platform/linux_package.sh --output "$RUNNER_TEMP/package" --epoch "$EPOCH" --kind "$KIND" --suffix="$SUFFIX"
      - uses: actions/upload-artifact@ea165f8d65b6e75b540449e92b4886f43607fa02 # v4.6.2
        with:
          name: linux
          path: ${{ runner.temp }}/package/*.tar.gz
          if-no-files-found: error

  publish:
    needs: [identity, windows, linux]
    runs-on: ubuntu-24.04
    timeout-minutes: 15
    permissions:
      contents: write
    steps:
      - uses: actions/checkout@11d5960a326750d5838078e36cf38b85af677262 # v4.4.0
        with:
          persist-credentials: false
      - uses: actions/download-artifact@d3f86a106a0bac45b974a628896c90dbdf5c8093 # v4.3.0
        with:
          path: ${{ runner.temp }}/files
          merge-multiple: true
      - name: Checksums and a draft
        env:
          GH_TOKEN: ${{ github.token }}
          TAG: ${{ github.ref_name }}
          KIND: ${{ needs.identity.outputs.kind }}
          VERSION: ${{ needs.identity.outputs.version }}
        run: |
          set -euo pipefail
          cd "$RUNNER_TEMP/files"
          test "$(ls | wc -l)" -eq 3
          python3 "$GITHUB_WORKSPACE/tools/platform/artifacts.py" checksums SHA256SUMS *
          sha256sum -c SHA256SUMS
          if [ "$KIND" = release ]; then notes=(--notes-file "$GITHUB_WORKSPACE/docs/releases/$VERSION.md"); else notes=(--prerelease --notes "A release candidate, for testing."); fi
          gh release create "$TAG" --repo "$GITHUB_REPOSITORY" --verify-tag --draft --title "Glancelot $VERSION" "${notes[@]}" *
```

## What to look at first

- **Repeated checks.** The gate has run on the tagged commit already. The job runs the suite once more, because the program that ships is another build.
- **A screen on the Windows runner.** `package_smoke.py` needs a window on a desktop. If the runner has none, the step fails, and the check moves to the Windows gate machine.
- **Two opt-in tests** need a second drive and the Recycle Bin. `build.yml` has the step that sets them up. Here they are skipped and named, because `windows_package.ps1` doesn't ask for them.
