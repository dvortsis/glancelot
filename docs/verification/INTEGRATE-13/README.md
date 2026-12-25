# Integration batch 13: gate evidence

PR 108, head `3b15f71315f70a01fd263be12eee6f1650eabe79`, merged to `main` as `0b60bfa` on December 25, 2026. It carries PR 93 (FMT-ICO), PR 94 (COMMAND-LIST-ENTER), PR 95 (CHEATSHEET-LABELS), PR 96 (DIAG-OPEN-FOLDER), PR 97 (BUILD-HARDENING) and PR 107 (less GitHub time per pull request).

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 97 of 97, 2377 s | [run 51754078581](https://github.com/dvortsis/glancelot/actions/runs/51754078581), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build` | 95 of 95, 1458 s | The same run, [ctest-docker.txt](ctest-docker.txt) |
| Hosted CI | All jobs green | [run 51747008768](https://github.com/dvortsis/glancelot/actions/runs/51747008768) |

The QTest files count 3826 test functions passed, 2 failed and 138 skipped. The two failures are on purpose: `budget_selftest_strict` passes only if its missed time budgets are reported as failures. The user and computer names and the temporary folder in paths are replaced with `<user>`, `<host>` and `<temp>`.

## Batch 12, the attempt before

Batch 12 (PR 102, head `e5c60f213a6ee0cefc691cb01a9a28117e44a696`) also carried PR 78 (TAB-FILE-NAME). Its gate, [run 51712883424](https://github.com/dvortsis/glancelot/actions/runs/51712883424), failed: Windows passed 98 of 98 in 2813 s, Docker 95 of 96 in 1495 s. `tab_file_name_ui` failed in `aClickOnATabLands`. The test counted mouse moves instead of waiting for the strip, and the review of the fix found a real fault in the program too. Batch 12 was closed without merging, and PR 78 left out of batch 13.

## Reviews

| Part | Document |
| --- | --- |
| FMT-ICO | [FMT-ICO-REVIEW.md](../FMT-ICO-REVIEW.md), [FMT-ICO-REVIEW-R2.md](../FMT-ICO-REVIEW-R2.md) |
| COMMAND-LIST-ENTER | [COMMAND-LIST-ENTER-REVIEW.md](../COMMAND-LIST-ENTER-REVIEW.md) |
| CHEATSHEET-LABELS | [CHEATSHEET-LABELS-REVIEW.md](../CHEATSHEET-LABELS-REVIEW.md) |
| DIAG-OPEN-FOLDER | [DIAG-OPEN-FOLDER-REVIEW.md](../DIAG-OPEN-FOLDER-REVIEW.md) |
| BUILD-HARDENING | [BUILD-HARDENING-REVIEW.md](../BUILD-HARDENING-REVIEW.md) |
| PR 107 | [CI-USAGE-REVIEW.md](../CI-USAGE-REVIEW.md) |
| The merges and their conflicts | [INTEGRATE-12-REVIEW.md](../INTEGRATE-12-REVIEW.md) |
