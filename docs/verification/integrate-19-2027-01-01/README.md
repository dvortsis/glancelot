# Integration batch 19: gate evidence

PR 152, head `a38fd11a52b24b78d94f6531a0075d61f3372e5c`, merged as `0052c1b7` on January 1, 2027. It adds to [batch 18](../INTEGRATE-18/README.md):

- **File safety** (PRs 126, 125, 128 and 129; COPY-DURABLE and part 3 of B2-SLIM-B): a copy counts as done once the drive has it, and after an interruption the app shows what was left behind.
- **Decoding in the worker** (PR 130, D1B): animations and pages are read by the decoder process.
- **The follow-up of "Show in folder"** (PR 137, FILE-MANAGER-FOLLOWUP).
- **The merge rules** (PR 146, MERGE-RULES-REST).

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 121 of 121, 4010 s, no retries | [run 53125707778](https://github.com/dvortsis/glancelot/actions/runs/53125707778), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build`, first run | **117 of 118**, 3347 s. `fs_watch_budget` failed, see below | [run 53115724889](https://github.com/dvortsis/glancelot/actions/runs/53115724889), [ctest-docker-1.txt](ctest-docker-1.txt) |
| `docker build`, second run | 118 of 118, 2464 s | [run 53137578094](https://github.com/dvortsis/glancelot/actions/runs/53137578094), [ctest-docker-2.txt](ctest-docker-2.txt) |
| Hosted CI | All jobs green. `viewer` ran 121 tests in 2890 s and `linux-viewer` 119 in 2020 s | [run 53107128194](https://github.com/dvortsis/glancelot/actions/runs/53107128194) |

All of them ran on January 1, 2027 on this head. Nothing was changed between the two Linux runs.

## The red Linux run

`fs_watch_budget` allows 250 ms for handing a new list of 100,000 files to the interface. In the first run the slowest took 292 ms. AGENTS.md allows one more run for a test with a time budget, and asks for both results.

The first run was slower as a whole, on the same commit:

| Test | Batch 18 | First run | Second run |
| --- | --- | --- | --- |
| `fs_watch_budget`, the whole program | 21.4 s | 27.8 s, failed | 22.6 s |
| `folder_grid` | 204.8 s | 370.6 s | 222.5 s |
| `fs_watch` | 75.8 s | 78.2 s | 76.0 s |

- Of the 62 programs that take 5 seconds or more, each took longer in the first run than in the second: between 1.01 and 3 times as long, and half of them at least 1.22 times.
- In the second run, half of the programs took at most 1.02 times as long as in batch 18.
- **The cause of the slow period isn't known.** The same commit passed in the second run, so the code alone doesn't explain it. The virtual machine itself was nearly idle in that time, so the cause may lie outside of it, but that isn't shown.

Slower than in batch 18 in both runs are programs that test what this batch changed, above all `operation_journal_service` (2.5 times in the second run) and `animation_stream` (2.1 times). A copy now waits until the drive has it, and animations are read by another process.

## Skipped test functions

A test that is skipped doesn't turn a run red, so each gate's number is compared with the one before.

| Machine | Batch 18 | Batch 19 |
| --- | --- | --- |
| Windows gate | 158 | 166 |
| Hosted Windows (`viewer`) | 154 | 162 |
| Hosted Linux (`linux-viewer`) | 209 | 211 |

The Linux gate runs inside the image build, which prints no such numbers. All skips of batch 18 are still there, and these are new:

| New skip | System | Reason |
| --- | --- | --- |
| `bothNamesStayWithoutProof`, 2 rows | Windows | A file is put back in one step there |
| `aFolderThatCannotBeOpenedIsNoErrorOfTheDrive`, 3 rows | Windows | It has no call for a folder |
| `aLinkedFolderIsNotFollowed`, 2 rows | Windows | Making a link needs a right that the tests don't have |
| `moveToTrashChecksWhatDeleteChecks`, the row with a link | Windows | The same |
| `moveToTrashChecksWhatDeleteChecks`, the row with a path that is too long | Linux | Only Windows has such paths |
| `aSavedCopyInUseSaysSo` | Linux | A file that is in use can be asked about there |

The QTest files count 5771 passed and 2 failed on the Windows gate, 5775 and 2 in the hosted Windows job, and 5526 and 2 in the hosted Linux job. The failures are on purpose: `budget_selftest_strict` passes only if its missed time budgets are reported as failures.

As in batch 18, three opt-in tests ran only in the hosted jobs: `testOverwriteMoveCrossVolume`, `realTrashSmoke` and `realTrashLockedFileStays`. In the files of the Windows gate, `<temp>` and `<runner>` stand for the temporary folder and the runner's folder, and `<file>` for the encoded part of a thumbnail's address.

## Before the gate

| Head | Run | Result |
| --- | --- | --- |
| `cfeda6a6` (file safety) | Targeted, Linux | 39 of 39 |
| `cfeda6a6` | Targeted, Windows | All green but `recovery_process`. The run was started over SSH, where Windows gives a program no screen. The same commit passed on the desktop of the test machine |
| `4f3c94fc` (file safety, later head) | Targeted, Linux | 17 of 17 |
| `0a52f319` (D1B) | Targeted, Linux | 25 of 25 |
| `a38fd11a` (the joined head) | Targeted, Windows | 30 of 30 |

Targeted runs are started by hand on the gate machines, so there is no run to link to. The causes of red runs are in `docs/RED-RUNS.yaml`.

## Reviews

The pieces joined without a conflict, so no new review of the merge was needed. The status `fresh-review` on the head names the reviewed heads: `d5bb935e` (PR 129, which contains 126, 125 and 128; only documents after `4f3c94fc`), `4ecad7be` (PR 137), `d9f3e341` (PR 146) and `0a52f319` (PR 130).

| Part | Document |
| --- | --- |
| COPY-DURABLE (126) | [Round 1](../COPY-DURABLE-REVIEW.md), [2](../COPY-DURABLE-REVIEW-R2.md), [3](../COPY-DURABLE-REVIEW-R3.md), [4](../COPY-DURABLE-REVIEW-R4.md), [5](../COPY-DURABLE-REVIEW-R5.md), [6](../COPY-DURABLE-REVIEW-R6.md), [7](../COPY-DURABLE-REVIEW-R7.md) |
| B2-SLIM-B, the record (125) | [Round 1](../B2-SLIM-B3-REVIEW.md), [2](../B2-SLIM-B3-REVIEW-R2.md), [3](../B2-SLIM-B3-REVIEW-R3.md), [4](../B2-SLIM-B3-REVIEW-R4.md) |
| B2-SLIM-B, the file dialogs (128) | [Round 1](../B2-SLIM-B3-FLOWS-REVIEW.md), [2](../B2-SLIM-B3-FLOWS-REVIEW-R2.md), [3](../B2-SLIM-B3-FLOWS-REVIEW-R3.md) |
| B2-SLIM-B, the window for kept files (129) | [Round 1](../B2-SLIM-B3-REPORT-REVIEW.md), [2](../B2-SLIM-B3-REPORT-REVIEW-R2.md), [the last fixes](../B2-SLIM-B3-REPORT-REVIEW-LAST.md), [the result dialogs](../B2-RESULT-DIALOGS-REVIEW.md), ["Show in folder"](../B2-SLIM-B3-REPORT-SHOW-REVIEW.md) |
| All four together | [The last fixes](../B2-SLIM-B3-LAST-FIXES-REVIEW.md), [the merge of `main`](../B2-STACK-MERGE-REVIEW.md) |
| D1B (130) | [Round 1](../D1B-REVIEW.md), [2](../D1B-REVIEW-R2.md), [3](../D1B-REVIEW-R3.md), [4](../D1B-REVIEW-R4.md) |
| FILE-MANAGER-FOLLOWUP (137) | [The later rounds](../OPEN-IN-FILE-MANAGER-REVIEW-R2.md) |
| MERGE-RULES-REST (146) | [MERGE-RULES-REST-REVIEW.md](../MERGE-RULES-REST-REVIEW.md) |
