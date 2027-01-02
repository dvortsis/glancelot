# Full gate for PR 34: PASS

- **Commit:** `af4b1a3cbfb056d0fec4a58e88cb60c3ab6af307` (`lead/integrate-gate-safety`), clean worktree before and after
- **Run by:** the local tester on the user's Windows PC, December 21, 2026 (UTC-7)
- **Locks:** both gate locks were held for the whole run: the one all current sessions use, and the new machine-wide one from this commit. No other session held a build slot, and no Glancelot window was open.

| Part | Start | End | Result |
| --- | --- | --- | --- |
| `scripts/build.ps1 -Test` | 21:22:09 | 21:55:53 | PASS, 58 of 58 `ctest` tests, 1126 s of tests |
| `docker build` | 21:55:54 | 22:22:39 | PASS, 57 of 57 `ctest` tests, 637 s of tests, image built |

Nothing failed and nothing was rerun. Timing budgets were strict (`GLANCELOT_BUDGET_ADVISORY` unset).

Inside the Windows tests, the 51 QTest programs that write result files report **1280 passed, 0 failed, 15 skipped**. The other 7 `ctest` tests are plain programs, and all passed. Docker leaves out `reference_pin_native`, which is Windows-only.

## Toolchain

- Windows 11 build 26200, Intel Core i7-12700H, 32 GB
- MSVC 19.44.35230, CMake 4.4.4, Ninja 1.13.2, Qt 6.8.3 `msvc2022_64`, Release
- Docker 29.9.2, Linux engine with 12 CPUs and 16 GB. Base layers may come from the build cache; the sources were compiled and tested in this run.
- Image ID `sha256:713894d71fec25e40eef2ae4c0e25e2322ee3a3da901ec862629373b368c1450`, removed afterwards

## Skipped on Windows

`GLANCELOT_TRASH_SMOKE=1` was set, so the real Recycle Bin tests ran and passed.

| Test function | Why |
| --- | --- |
| `CopyMoveTests::testOverwriteMoveCrossVolume` | The PC's only other fixed volume has no usable file system, so `GLANCELOT_CROSS_VOLUME_DIR` was not set |
| `CopySafetyTests::fileSymlinkToTargetIsRefused` | This account cannot create symbolic links |
| `FileOperationServiceTests::realTrashOtherMount` | POSIX only |
| `ReferencePinTests::nativeTextureReleasedOnClose`, `nativeTextureReleasedOnShed` | They need a native graphics backend, and `reference_pin` uses the software one. Both pass in `reference_pin_native`. |
| `MonitorOutputTests::testNativeDisplayIdentityStateRestore`, `testNativeGpuColorPatch` | Opt-in, need real displays |
| `MonitorCustomizationUiTests::nativeUiEvidence` | Opt-in screenshots |
| `GridUiTests::topBarReviewCaptures`, `reviewCapturesMixedFolder`, `reviewCapturesCombined`, `deleteReviewCaptures` | Opt-in screenshots |
| `InputUiTests::reviewCaptures`, `LayoutPresetsUiTests::settingsPresetEvidence` | Opt-in screenshots |
| `StackConfirmUiTests::slideshowPatternRateRun` | Opt-in rate measurement |

Some passing tests also logged parts they could not check here:
- symbolic links, in `directory_listing`, `file_operations` and `folder_tree`
- rejection of a read-only volume, in `file_operations` (`GLANCELOT_READONLY_FILE` not set)

## Unverified

- Everything in the two lists above.
- Skips inside the Docker tests. The build prints test output only on failure, so they are not recorded.
- The image was built but not started.

## Files

- `ctest-windows.txt`, `ctest-docker.txt`: each `ctest` test with its result and time
- `windows-results/`: the QTest result files, cut down to the pass, fail, skip and total lines. Log lines were left out because they hold machine paths.
