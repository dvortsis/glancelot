# Integration batch 18: gate evidence

PR 139, head `2fe28c8e300c278b0e54671a04854d1332ef841f`, merged as `34293cb9` on December 31, 2026. It adds PR 118 (ANIMATION-STREAM: long animations play every picture) and PR 137 (OPEN-IN-FILE-MANAGER: "Show in folder" works with unusual names) to [batch 17](../INTEGRATE-17/README.md).

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 117 of 117, 3674 s, no retries | [run 53083930805](https://github.com/dvortsis/glancelot/actions/runs/53083930805), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build` | 114 of 114, 2139 s | [run 53074906990](https://github.com/dvortsis/glancelot/actions/runs/53074906990), [ctest-docker.txt](ctest-docker.txt) |
| Hosted CI | All jobs green. `viewer` ran 117 tests in 2567 s and `linux-viewer` 115 in 1637 s, none of them needing a second try | [run 53067475985](https://github.com/dvortsis/glancelot/actions/runs/53067475985) |

All three ran on December 31, 2026 on this head.

## Skipped test functions

A test that is skipped doesn't turn a run red, so each gate's number is compared with the one before.

| Machine | Batch 17 | Batch 18 |
| --- | --- | --- |
| Windows gate | 158 | 158 |
| Hosted Windows (`viewer`) | 154 | 154 |
| Hosted Linux (`linux-viewer`) | 209 | 209 |

- No skip is new: on the Windows gate they are the same 158 test functions and rows as in batch 17, for the same reasons. Each program of the hosted jobs skips as many as in batch 17. The Linux gate runs inside the image build, which prints no such numbers.
- Most are in `b1_followup_opened_ui`, 116 on Windows and 117 on Linux: nearly all are rows that run as tests of their own.
- The QTest files count 5131 passed and 2 failed on the Windows gate, 5135 and 2 in the hosted Windows job, and 4875 and 2 in the hosted Linux job. The failures are on purpose: `budget_selftest_strict` passes only if its missed time budgets are reported as failures.

Three opt-in tests ran only in the hosted jobs: `testOverwriteMoveCrossVolume`, `realTrashSmoke` and `realTrashLockedFileStays`. In the files of the Windows gate, `<temp>` and `<runner>` stand for the temporary folder and the runner's folder, and `<file>` for the encoded part of a thumbnail's address.

## The attempts before

| Head | Run | Result |
| --- | --- | --- |
| `425e84b8` (PR 138) | None | The review stopped it. This batch also held C1B (PR 131), which is stacked on PRs 126, 125, 128 and 129, so earlier states of those came along. PR 139 was built anew without it |
| `c2220012` | Targeted, Windows | 12 of 13, and `animation_stream` twice more, green each time. `platform_integration` failed in both rows of `aVeryLongPath`, see below |
| `2fe28c8e` | Targeted, Windows | `platform_integration` passed |

- **`aVeryLongPath`:** from 260 characters on, the Windows shell answers with short names. The test compared the end of the text. It compares the file now.
- **`step_without_listing`**, which had failed once in batch 17's hosted run, is corrected in `a8f8000a`. A shuffled order could put its starting photo at the end.

The two packets had passed their targeted Linux runs before they were joined: 4 of 4 programs at `3c8781e9` and 7 of 7 at `e1f833b0`. Targeted runs are started by hand on the gate machines, so there is no run to link to. The causes are in `docs/RED-RUNS.yaml`.

## Reviews

| Part | Document |
| --- | --- |
| ANIMATION-STREAM | [Round 1](../ANIMATION-STREAM-REVIEW.md), [2](../ANIMATION-STREAM-REVIEW-R2.md), [3](../ANIMATION-STREAM-REVIEW-R3.md), [4](../ANIMATION-STREAM-REVIEW-R4.md) |
| OPEN-IN-FILE-MANAGER | [Round 1](../OPEN-IN-FILE-MANAGER-REVIEW.md), [the later rounds](../OPEN-IN-FILE-MANAGER-REVIEW-R2.md) |
| The merges, the build lines and the two test fixes | [BATCH-18-MERGE-REVIEW.md](../BATCH-18-MERGE-REVIEW.md) |
