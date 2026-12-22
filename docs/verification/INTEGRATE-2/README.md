# Integration batch 2: gate evidence

PR 40, head `f996a2d17f7ad7b52a87c51c5253881597a9f68f`, merged to `main` as `98a32a5` on December 22, 2026. It carries PR 25 (E6, part 1), PR 28 (REL-01), PR 39 (runner priority) and `scripts/performance-cores.ps1`.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 63 of 63, 1015 s, no reruns | [run 51025124691](https://github.com/dvortsis/glancelot/actions/runs/51025124691), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build` | 62 of 62, 599 s | The same run, [ctest-docker.txt](ctest-docker.txt) |
| `docker build` with the release arguments | 62 of 62, 600 s | Run by the lead under the gate lock; output below |

The QTest files count 1314 test functions passed, 0 failed and 15 skipped.

In the release image, `glancelot --version` prints:

```text
Glancelot 0.1.0 (f996a2d)
commit: f996a2d17f7ad7b52a87c51c5253881597a9f68f
built: 2026-12-22T10:57:27Z
kind: release
```

The image labels hold the same version, revision and time. The image was deleted afterwards; nothing was published.

## The two failed runs before it

| Run | Head | Failed | Cause |
| --- | --- | --- | --- |
| [50988508742](https://github.com/dvortsis/glancelot/actions/runs/50988508742) | `c26891d` (`main`) | `folder_grid`, `input_ui`, `directory_model` | Task Scheduler started the runner at low priority, and probably also the cause below |
| [51007984040](https://github.com/dvortsis/glancelot/actions/runs/51007984040) | `6c91db0` | `folder_grid`, over 400 s | Windows kept the windowless tests on the efficiency cores |

Five `folder_grid` functions on the gate PC, under the gate lock:

| Setting | Seconds | Outcome |
| --- | --- | --- |
| Default | 58.2, 56.7, 56.1 | Failures each time |
| Efficiency cores only | 61.3 | Failures |
| Performance cores only | 13.9, 11.3 | Passed |
| Throttling off for the test itself | 11.6, 10.9 | Passed |
| Throttling off for the parent process | 64.5, 55.8 | Failures: not inherited |
| Performance cores set on the parent process | 11.5, 11.5 | Passed: inherited |

Not known: why the gate of December 21 ran at normal speed without this.
