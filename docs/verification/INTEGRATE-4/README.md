# Integration batch 4: gate evidence

PR 56, head `ca629621b4d5cde734a5555188e9851068851627`, merged to `main` as `eb77a3d` on December 22, 2026. It carries PR 49 (XMP-NESTED-TEXT), PR 16 (B1, with PRs 13 and 14), PR 52 (READER-FORMATS) and PR 38 (B2-SLIM-A).

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 68 of 68, 1256 s | [run 51140254709](https://github.com/dvortsis/glancelot/actions/runs/51140254709), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build` | 67 of 67, 701 s | The same run, [ctest-docker.txt](ctest-docker.txt) |
| Hosted CI | All jobs green, `fuzz-smoke` included | PR 56 |

The QTest files count 1974 test functions passed, 0 failed and 18 skipped. The user name in temporary paths is replaced with `<user>`.

## The first run failed

[Run 51122775430](https://github.com/dvortsis/glancelot/actions/runs/51122775430), on `0f6a6e7` (without PR 38), passed 65 of 67 on Windows and stopped before Docker.

| Test | What failed | What was done |
| --- | --- | --- |
| `asset_group_ui` | The fake Recycle Bin notes a file before it moves it, and the test looked in between | Fixed in the test (`0f3b988`), which now waits for the move |
| `tabs_recovery` | Two cases found a normal close recorded as `dirty` | Nothing changed; it passed in the second run. The app waits at most one second to record a normal close, so a slow disk is the likely cause. That is not proven. Row CLOSE-CLEAN-SLOW follows it up |

## Reviews

| Part | Document |
| --- | --- |
| XMP-NESTED-TEXT | [XMP-NESTED-TEXT-REVIEW.md](../XMP-NESTED-TEXT-REVIEW.md) |
| B1 | [B1-REVIEW-R5.md](../B1-REVIEW-R5.md) |
| READER-FORMATS | [READER-FORMATS-REVIEW.md](../READER-FORMATS-REVIEW.md) |
| B2-SLIM-A | [B2-SLIM-A-REVIEW-R3.md](../B2-SLIM-A-REVIEW-R3.md) |
| The batch up to `0f3b988`, with the lead's two commits | [INTEGRATE-4-REVIEW.md](../INTEGRATE-4-REVIEW.md) |

PR 38 was merged into the batch after that review, without conflicts.

## Not covered

- Real camera files, network shares, macOS and power loss.
- The operation journal is compiled and tested, but no service uses it yet.
