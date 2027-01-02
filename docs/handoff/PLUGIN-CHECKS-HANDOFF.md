# PLUGIN-CHECKS handoff

Written for: the lead and the fresh-context reviewer. Implementer: a Claude Code (Opus) subagent on the lead's Windows PC. It did not review this packet.

| | |
| --- | --- |
| Branch | `claude/plugin-checks`, PR 63 |
| Base | `6249d3cda239991331b5adcc30df253eb8fde7e4`, the tip of `claude/tiff-reader-update` (PR 54) |
| Commits | `8abfc7b` the change and its tests; then this document |
| Review diff | `git diff 6249d3c <tip>` |

This packet takes the notes of `docs/verification/TIFF-READER-UPDATE-REVIEW.md`.

## What changed

- **Copy step (N-1).** `stage_linux.py` and the `qt-runtime` stage of the Dockerfile leave out Qt's `libqtiff.so` together with `libqicns.so`, then copy this build's plugin in. If the copy step is lost, the plugin list check stops the packaging with `Missing: [qtiff]`. In `stage_linux.py` these lines moved into a function, `copy_plugins`, so that a test can call them.
- **Gate scope (N-2).** `gate_scope.py` answers `docker=true` when `qt_sbom.py`, `fetch_source.py`, `cmake/TiffSources.cmake` or `cmake/ImagePlugins.cmake` changes.
- **Source archives (N-3).** Tests for the size and SHA-256 comparison in `cmake/TiffSources.cmake`. That file needed no change.
- **N-4 is not done.** It is an extra empty line in PR 54's handoff, which is outside this packet's files and has no effect on the rendered page.

The new test is `packaging_checks` (`tools/platform/test_packaging_checks.py`), registered beside `qt_sources` in `cmake/TiffPlugin.cmake`. It uses made-up files only, without network or Docker. For the image it reads the `qt-runtime` stage of the Dockerfile and does its `rm`, `COPY` and list check on a made-up plugin folder.

## Fail-before evidence

One part removed at a time, restored afterwards:

| Removed | Failing tests |
| --- | --- |
| `stage_linux.py`: `libqtiff.so` left out | `test_package_without_the_copy_step` |
| `stage_linux.py`: copy step | `test_package` |
| `stage_linux.py`: list check | `test_package_without_the_copy_step` |
| Dockerfile: `libqtiff.so` removed | `test_image`, `test_image_without_the_copy_step` |
| Dockerfile: `COPY` of the plugin | `test_image` |
| `TiffSources.cmake`: SHA-256 comparison | `test_wrong_checksum_is_refused`, `test_wrong_checksum_is_replaced`, `test_a_file_that_does_not_match_is_not_kept` |
| `TiffSources.cmake`: size comparison | `test_wrong_size_is_refused` |
| `TiffSources.cmake`: removal of a file that doesn't match | `test_a_file_that_does_not_match_is_not_kept` |
| `gate_scope.py`: each of the four files in turn | `test_paths`, naming that file |

## Grant check

`git diff --name-only 6249d3c..<tip>`: `Dockerfile`, `tools/platform/stage_linux.py`, `tools/platform/test_packaging_checks.py`, `scripts/ci/gate_scope.py`, `scripts/ci/test_gate_scope.py`, and `docs/handoff/PLUGIN-CHECKS-HANDOFF.md`, all granted; and `cmake/TiffPlugin.cmake`, which the brief didn't name. Its three lines register the test, and the lead accepted them. `git merge-tree` of `8abfc7b` found no conflict with `lead/integrate-5` or PR 61.

## Results

On Windows, run directly:

```
test_packaging_checks.py   Ran 9 tests    OK
test_gate_scope.py         Ran 13 tests   OK
test_qt_sources.py         OK
test_artifacts.py          OK
```

No local build or `ctest` run, to keep the PC free for the gate.

**Hosted CI on `8abfc7b`:** `viewer` (Windows) passed 69 of 69 tests and `linux-viewer` 68 of 68, `packaging_checks` included in both. Both `core` jobs passed; `fuzz-smoke` was skipped. `guard` failed, because the `lead-grant` label for `gate_scope.py` was added after it ran. The push of this document reruns it.

## Decisions taken

- **The test for the source archives replaces the download with a stand-in** that delivers a chosen file and always reports success. So it is CMake's own comparison that refuses the file. For the size case the pinned checksum is the right one, so only the size can refuse it.
- **`cmake/TiffPlugin.cmake` is not in the new `gate_scope.py` rule**, because the brief names four files. A change to its Linux branches already asks for Docker.

## Unverified

- The real Docker image and Linux package with these changes. `gate_scope.py` asks for Docker on this PR, so the gate builds the image. It doesn't run `stage_linux.py`.

## Open questions for the lead

None.
