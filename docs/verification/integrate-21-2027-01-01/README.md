# Integration batch 21: gate evidence

PR 171, head `eae6e318c9c59e78046ea4f87d0f257c539209cf`, merged as `89e800ca` on January 1, 2027. It adds to [batch 20](../integrate-20-2027-01-01/README.md):

- **Hidden files and folders** (PR 144, A7A): a switch in Settings shows or leaves them out. PR 173 drops a hidden photo that a broken listing missed.
- **Shortcuts on other keyboard layouts** (PR 147, E5-REQ): a shortcut is named by the character that the keyboard types, and the recorder says when one is taken. PRs 175 and 181 correct its tests.
- **Date taken of CR3, RAF, ORF and RW2 files** (PR 149, RAW-DATES).
- **Memory** (PR 153, E1B): background work is held to the memory that is free. PR 174 corrects one of its tests.
- **Copies and moves** (PR 155, part (a) of FILE-SAFETY-02): links inside a copied folder are not entered, and the source is compared at the end.
- **Kept files** (PR 172, KEPT-FILES-SINGLE-SPEED): files with a change of their own are cleared quickly again.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | 133 of 133, 4651 s, no retries | [run 53223711667](https://github.com/dvortsis/glancelot/actions/runs/53223711667), [ctest-windows.txt](ctest-windows.txt), [windows-results](windows-results) |
| `docker build` | 130 of 130, 2862 s | [run 53231979081](https://github.com/dvortsis/glancelot/actions/runs/53231979081), [ctest-docker.txt](ctest-docker.txt) |
| Hosted CI on the merged head | All jobs green. `viewer` ran 133 tests in 3285 s and `linux-viewer` 131 in 2199 s, no retries | [run 53202211212](https://github.com/dvortsis/glancelot/actions/runs/53202211212) |

All of them ran on January 1, 2027 (the gate's runs until 03:26 UTC on January 2) on the head that was merged. The two halves of the gate ran at the same time for a part of it; [the decision](../../decisions/2027-01-01-both-gate-machines.md) compares the times with batch 20. In the files of the Windows gate, `<temp>` and `<runner>` stand for the temporary folder and the runner's folder, and `<file>` for the encoded part of a thumbnail's address.

## What the numbers count, and the times

133, 130 and 131 are test programs. The totals of passed, failed and skipped further down are test functions, from the QTest result files; for the Windows gate there are 118 such files, so they don't cover all 133 programs.

Over the programs that both batches have, without the 7 speed-test programs, the sum of the test times is 1.020 times batch 20's on Windows (122 programs) and 1.026 times on Linux (119). The speed-test programs, each against batch 20:

| Program | Windows | Linux |
| --- | --- | --- |
| `fs_watch_budget` | 1.03 | 0.97 |
| `folder_grid` | 1.06 | 1.03 |
| `fs_watch` | 0.98 | 1.02 |
| `input_ui` | 1.03 | 1.00 |
| `window_slots` | 1.00 | 0.98 |
| `recovery_controller` | 1.00 | 0.99 |
| `cache` | 1.07 | 0.99 |

The seconds are in [the decision](../../decisions/2027-01-01-both-gate-machines.md).

## Before the gate

| Head | Run | Result |
| --- | --- | --- |
| `432590a8` (the joined pieces) | Targeted, Linux | 63 of 66. Red: tests of A7A, E5-REQ and E1B |
| `e0dbce14` (those tests corrected) | Targeted, Linux | 16 of 16 |
| `960386bc` (PR 174) | Targeted, Linux | Green; with a fault put in, both rows red, as they should be |
| `0e052ba3` | Targeted, Windows | 56 of 57. Red: `altGrTypesAndRunsNothing`, which PR 181 settles |
| `91870ec1` (PR 181) | Targeted, Windows | 8 of 8, and the three faults are red |

The figures are those of [BATCH-21-REVIEW.md](../BATCH-21-REVIEW.md). Targeted runs are started by hand on the gate machines, so there is no run to link to. The causes of red runs are in `docs/RED-RUNS.yaml`.

The review approved the head on two conditions: `input_layout_ui` at `91870ec1` green on Linux, and the run `guest-off` of A7A red in both rows. The `fresh-review` status on `eae6e318` says that both were met. This folder has no log of either targeted run. The test program of the first also ran green on Linux in the hosted `linux-viewer` job and in `docker build`.

## Skipped test functions

| Machine | Batch 20 | Batch 21 |
| --- | --- | --- |
| Windows gate | 167 | 170 |
| Hosted Windows (`viewer`) | 162 | 164 |
| Hosted Linux (`linux-viewer`) | 211 | 211 |

Three skips are new on the Windows gate, and all of batch 20's are still there:

- `FileSafety02Tests::aLinkToAFileIsStillCopiedAsAFile`: the account there can't make symbolic links.
- `HiddenItemsUiTests::aHiddenPhotoThatABrokenListingMissedStillLeaves`, both rows: the test breaks the reading off on Linux only. These two are also the new skips of the hosted Windows job.

`theGeneratedKeysAreTheSystemsOwn`, which the review thought the gate might skip, ran and passed.

The QTest files count 6420 test functions passed and 2 failed on the Windows gate, 6426 and 2 in the hosted Windows job, and 6172 and 2 in the hosted Linux job. The two failures are on purpose: `budget_selftest_strict` passes only if its missed time budgets are reported as failures. The `docker build` log has no such counts.

## Reviews

| Part | Document |
| --- | --- |
| The joined batch, the follow-ups and corrected tests (PRs 173, 174, 175, 181) | [BATCH-21-REVIEW.md](../BATCH-21-REVIEW.md) |
| A7A (144) | [Both rounds](../A7A-REVIEW.md) |
| E5-REQ (147) | [All passes](../E5-REQ-REVIEW.md) |
| RAW-DATES (149) | [Review](../RAW-DATES-REVIEW.md) |
| E1B (153) | [Round 1](../E1B-REVIEW.md), [2](../E1B-REVIEW-R2.md) |
| FILE-SAFETY-02, part (a) (155) | [Round 1](../FILE-SAFETY-02-REVIEW.md), [2](../FILE-SAFETY-02-REVIEW-R2.md) |
| KEPT-FILES-SINGLE-SPEED (172) | [Review](../KEPT-FILES-SINGLE-SPEED-REVIEW.md) |
