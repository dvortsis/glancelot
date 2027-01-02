# Integration batch 7: gate evidence

PR 76, head `c8e659c23c461f8592ace4ddd0f8b91805dab0ee`, merged to `main` as `32cd4c5` on December 23, 2026. It carries PR 55 (FAILED-OPEN-CLEAR) and PR 71 (A1-FOLLOWUP), merged without conflicts and without changes by the lead.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 77 of 77, 1588 s | [run 51393782346](https://github.com/dvortsis/glancelot/actions/runs/51393782346), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build` | 76 of 76, 992 s | The same run, [ctest-docker.txt](ctest-docker.txt) |
| Hosted CI | All jobs green | [run 51383364287](https://github.com/dvortsis/glancelot/actions/runs/51383364287) |

The QTest files count 2551 test functions passed, 0 failed and 20 skipped. The user name in temporary paths is replaced with `<user>`.

## Reviews

| Part | Document |
| --- | --- |
| FAILED-OPEN-CLEAR | [FAILED-OPEN-CLEAR-REVIEW-R3.md](../FAILED-OPEN-CLEAR-REVIEW-R3.md), with the confirmation at `22cfb89` |
| A1-FOLLOWUP | [A1-FOLLOWUP-REVIEW.md](../A1-FOLLOWUP-REVIEW.md) |

The hosted runs of the two packet PRs on their last heads were stopped to shorten the queue. The batch's own run tests the same code.

## Not covered

- A real mouse, touch, pen and display.
- A slow open while many thumbnails are being made: row OPEN-BEFORE-THUMBNAILS.
