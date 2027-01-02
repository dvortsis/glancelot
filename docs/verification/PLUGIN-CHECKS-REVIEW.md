# PLUGIN-CHECKS review

**Verdict: APPROVED**

Reviewer: a fresh-context Claude Opus session that did not write this change. It also reviewed PR 54, where these checks were suggested.

| | |
| --- | --- |
| Pull request | 63, `claude/plugin-checks` |
| Base | `6249d3cda239991331b5adcc30df253eb8fde7e4` |
| Reviewed head | `77887a4ee100db79f24d83299576818869c3a601` (only the handoff changes after `8abfc7b`) |

No blocking findings.

## Not blocking

- **N-1.** `scripts/ci/gate_scope.py:25`: the comment says that, of `tools`, the image build reads only the files that `IMAGE_PATHS` names. The build stage copies the whole folder and its `ctest` step runs `test_qt_sources.py` and `test_packaging_checks.py`, and the second imports `stage_linux.py`, `artifacts.py` and `collect_build.py`. Except for `stage_linux.py`, a change to those files still answers `docker=false`. The hosted `linux-viewer` job runs the same tests, so the risk is small.
- **N-2.** No test calls `stage()` itself, so removing its call of `copy_plugins` passes the tests. By reading, packaging still stops there, because the later SBOM step reads the TIFF plugin file.

## What was checked

| Question | Result |
| --- | --- |
| Lost copy step, `stage_linux.py` | The list check stops with `Missing: [qtiff]` |
| Lost copy step, `Dockerfile` | The same, with the stage's own `rm`, `COPY` and check lines run on made-up files |
| Checksum test | Includes the real `cmake/TiffSources.cmake` and calls its function. The download script is a stand-in, and the address is under the reserved `.test` domain |
| `gate_scope.py` | The pattern only grew. Over all tracked files, it now also matches `cmake/ImagePlugins.cmake`, `cmake/TiffSources.cmake`, `tools/platform/fetch_source.py` and `tools/platform/qt_sbom.py`, and no file was lost |
| Those four files | They are the files that the image's `sources` and `qt-runtime` stages copy by name |
| Test registered on both systems | The hosted run of `8abfc7b` ran `packaging_checks` on Windows (69 of 69 tests passed) and Linux (68 of 68) |
| Without a `Dockerfile`, as in the image's build stage | 7 tests pass, 2 are skipped |
| `git merge-tree` with `lead/integrate-5` (`35ddffe`) and PR 61 (`405df82`) | No conflicts |

Results on Windows, run directly:

```
test_packaging_checks.py  Ran 9 tests   OK
test_gate_scope.py        Ran 13 tests  OK
test_qt_sources.py        Ran 7 tests   OK
test_artifacts.py         Ran 7 tests   OK
```

One part changed at a time, then restored:

| Change | Failing tests |
| --- | --- |
| `stage_linux.py`: Qt's TIFF plugin not left out | `test_package_without_the_copy_step` |
| `stage_linux.py`: Qt's ICNS plugin not left out | `test_package`, `test_package_without_the_copy_step` |
| `stage_linux.py`: copy step removed | `test_package` |
| `stage_linux.py`: list check removed | `test_package_without_the_copy_step` |
| `stage_linux.py`: call of `copy_plugins` removed | None (N-2) |
| `Dockerfile`: Qt's TIFF plugin not removed | `test_image_without_the_copy_step` |
| `Dockerfile`: `COPY` removed, or moved before the `rm` | `test_image` |
| `Dockerfile`: list check removed | `test_image`, `test_image_without_the_copy_step` |
| `ImagePlugins.cmake`: a warning instead of an error | Both tests without the copy step |
| `TiffSources.cmake`: SHA-256 comparison removed | 3 tests |
| `TiffSources.cmake`: size comparison removed | `test_wrong_size_is_refused` |
| `TiffSources.cmake`: non-matching file kept | `test_a_file_that_does_not_match_is_not_kept` |
| `TiffSources.cmake`: no second comparison after the download | 3 tests |
| `TiffSources.cmake`: exit code of the download ignored | None. The second comparison still decides |
| `gate_scope.py`: each of the four files left out in turn | `test_paths`, each time |

## Unverified

- The real Docker image and Linux package. No build or Docker run was made, because the full gate was using the PC. `gate_scope.py` asks for Docker on this change, so the gate builds the image. It doesn't run `stage_linux.py`.
- The hosted build on the reviewed head was still running. `guard` had passed.
