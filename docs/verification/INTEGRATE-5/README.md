# Integration batch 5: gate evidence

PR 62, head `8adb18e8496248dbb6649d6d9f24610589f88417`, merged to `main` as `76b9467` on December 22, 2026. It carries PR 54 (TIFF-READER-UPDATE), PR 57 (READER-FOLLOWUP) and PR 63 (PLUGIN-CHECKS).

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 72 of 72, 1574 s | [run 51227453250](https://github.com/dvortsis/glancelot/actions/runs/51227453250), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build` | 71 of 71, 880 s | The same run, [ctest-docker.txt](ctest-docker.txt) |
| Hosted CI | All jobs green, `fuzz-smoke` included | PR 62 |

The QTest files count 2088 test functions passed, 0 failed and 18 skipped. The user name in temporary paths is replaced with `<user>`.

## The first run failed

[Run 51203672277](https://github.com/dvortsis/glancelot/actions/runs/51203672277), on `35ddffe` (without PR 63), passed 71 of 71 on Windows and 69 of 70 in Docker. `operation_journal` failed in `pruningKeepsWhatIsNeeded`, there and in the run's hosted advisory job. The test created operations so quickly that two could share a millisecond; a random id then decides which one counts as older. `d345646` gives the first operation a time of its own. The app is not affected: no service uses the journal yet.

## Reviews

| Part | Document |
| --- | --- |
| TIFF-READER-UPDATE | [TIFF-READER-UPDATE-REVIEW.md](../TIFF-READER-UPDATE-REVIEW.md) |
| READER-FOLLOWUP | [READER-FOLLOWUP-REVIEW-R2.md](../READER-FOLLOWUP-REVIEW-R2.md) |
| PLUGIN-CHECKS | [PLUGIN-CHECKS-REVIEW.md](../PLUGIN-CHECKS-REVIEW.md) |
| The batch and the lead's test fix | [INTEGRATE-5-REVIEW.md](../INTEGRATE-5-REVIEW.md) |

## Not covered

- Real TIFF and HDR files from cameras and other programs.
- The Linux package script `linux_package.sh`; its Docker build was run by the packet's author.
- A Debug build on Windows.
