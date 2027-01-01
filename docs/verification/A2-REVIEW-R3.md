# A2 review, third round: the fixes

- **Reviewer:** the session of the second round, which implemented none of it
- **Reviewed:** the fixes after `docs/verification/A2-REVIEW-R2.md`, that is `02a5be4d`, `759dbc53`, `f618b44e`, `51468831` and `58c35b71`, the handoff, and what the merges changed beyond an automatic merge
- **Head:** `a235b026c2602f3c6c5b321c40ae49c2e88f8b6f` (PR 105). It contains PR 101 at `abdefc72` and PR 104 at `b51a5091`.

## Verdict

**APPROVED** for the stack. Findings 1 to 5 of the second round are closed. The three notes below don't block.

## The findings

| Finding | State |
| --- | --- |
| 1. Partial order depends on the file system | **Closed.** `scan` and `listDirectory` pass the photos in natural name order, and a first order sorts what was queued before. Both cases of round 2 now read in name order. Hosted Linux passes `meta_roles`. |
| 2. The GUI thread waits for the reader's lock | **Closed.** It no longer takes that lock. Figures below. |
| 3. An untouched file counts as edited | **Closed.** One file time gives one value, and a row compares its exact time only. |
| 4. The line in the header pushes buttons out | **Closed.** The header fits at every size measured in round 2, also where it was too wide without the line. |
| 5. Changes that no test notices | **Closed** for the six that were asked for. |
| 6. Closing with a drive that hangs | Left open, as agreed |

### Finding 1

```
a listing in reverse:   read first: p1 p2 p3;  order: p2 p1 p3 p4 p5 p6 p7 p8 p9 p10 p11 p12
F5, leave, return:      read first: p2 p3 p4;  order: p3 p2 p1 p4 p5 p6 p7 p8 p9 p10 p11 p12
```

### Finding 2

The order was changed while a listing ran, as in round 2, at 0 to 950 ms. The waits in these calls were 0.0 ms in 20 of 20 tries, at 10,000 and at 100,000 rows. Round 2 had up to 295 ms.

The calls by themselves at 100,000 rows, the longest of three rounds:

| Call | Round 2 | Now |
| --- | --- | --- |
| `sortKeysShown` | 326.2 ms | 0.4 ms |
| `SortKeyLease()` with its destructor | 315.5 ms | 2.2 ms |
| `refreshSortKeys` | 31.8 ms | 0.2 ms |
| `SortKeyLease()` that lets old records go | 19.2 ms | 1.8 ms |
| `~SortKeyLease` of the last lease | 4.6 ms | 0.0 ms |
| No call at all, for comparison | not measured | 0.8 ms |

An earlier run, with other builds on the PC, had single peaks of up to 60 ms in this probe. It asks without a pause, had no comparison row at that time, and the peaks didn't come back. The change of order above was measured in that same run and stayed at 0.0 ms.

The new way of waiting was read for lost wake-ups, for a lease that ends and starts again before a worker notices, for a leftover key press, and for a listing that is cancelled between its two locks. Only note 1 came out of that.

### Finding 3

```
one fixed time, 1,000,000 conversions:               one value, at each of four positions within a millisecond
only the attribute changes, 100 times:               0 times taken for a changed file (round 2: 44)
unchanged rows, 20 refreshes, 6 to 100,000 rows:     0 sent dataChanged (round 2: 20 of 20 at 100,000)
```

### Finding 4

At 100 % and 200 % text and 1200, 900, 760 and 640 pixels, the header's content ends exactly at its edge, with the line and without it. The folder's name keeps at least 70 pixels.

## Merges

Each merge was computed again with `git merge-tree` and compared with the commit. The only differences are the resolved conflicts: the A2 row of the queue, the translation catalog (both sides kept) and, in `202b33a2`, the comparison in `directory_scan.hpp`, which is the right one of the two. Nothing was lost.

## Changes tried against the tests

One at a time, against `meta_roles` without its two GUI budget tests. The three marked with a star were run against `theGuiThreadWaitsForNoListing` as well.

| Change | Result |
| --- | --- |
| The grid passes the file system's order | caught by three tests |
| `listDirectory` passes the file system's order | caught |
| A first order doesn't sort the queue | caught |
| F5 doesn't sort the queue | caught |
| File times are converted as before | caught by `oneFileTimeIsOneTime` |
| The end of a lease takes the lock * | caught, 173.5 ms |
| `sortKeysShown` takes the lock * | caught, 278.5 ms |
| Old records are freed on the GUI thread * | caught, 24.3 ms |
| A key press rings nobody | caught by `aKeyEndsTheWaitForAnotherFolder` |
| A cancelled wait doesn't go on | caught |
| `modified` counts in the comparison again | not caught, and harmless now that its value is stable |
| A key press from an earlier wait still counts | not caught |
| A new lease doesn't wake the reader | not caught, see note 1 |
| The state is looked at before the ring count is noted | not caught; it needs two threads in one exact order |

## The limit in `failed_open_ui`

2500 ms is well chosen. A coarse `QTimer` of 3 s may end at 2850 ms, and the test's clock starts after the app's own handlers, so its reading can be lower still. A limit of 2850 would leave no room for that and could fail again by a millisecond. 2500 still fails for a waiting time of 2 s, which the author measured at 2076 ms.

## Notes, not blocking

1. **A partial order can stay partial when only one photo is missing (part 3, reproduced; from reading, older than these fixes).** Landing in a folder shows a partial order while its last photo is being read. If that read ends before the controller holds its lease, nothing is queued any more, so the lease doesn't wake anybody and nobody publishes the whole order. The probe got no message within 3 s, and a step still found the partial order. The next listing of the folder repairs it, for example the grid's. The window is a few milliseconds, for one photo.
   Trial repair, in `SortKeyLease`'s constructor: also start the worker when `read` isn't 0, and have it call `finishOrder` after `startReader`. With it the probe is told of the whole order, and the suite passes. A test for this would also cover the lease that doesn't wake the reader. It can follow in a later packet.
2. **`aRefusedThumbnailGoesNext` can fail by timing.** It failed once in 14 runs of the suite here (0 of 5 served), with other builds running and with a change that this test doesn't touch. Alone it passed 150 of 150. From reading, a reader keeps its turn for 8 ms, so a thumbnail that asks and is done within that time isn't served. If each read were held for longer than a turn, the test would not depend on that.
3. **`META-ROLES.md`:** the blank line before "Not covered" is gone.

## What was run

Windows, Release, MSVC, offscreen, in build slots, with other builds on the PC. At `a235b026`, without probes:

```
meta_roles_tests:      Totals: 132 passed, 0 failed, 0 skipped, 34163ms
  theGuiThreadKeepsItsBudget:       1.97 ms at 10,000 rows, 5.87 ms at 100,000 (best of three; the limit is 8)
  theGuiThreadWaitsForNoListing:    5.50, 4.12 and 1.55 ms in its three rounds
meta_roles_ui_tests:   Totals: 5 passed, 0 failed, 0 skipped, 15833ms
failed_open_ui_tests, aChangeThatStaysUnreadableKeepsThePicture only:
                       Totals: 3 passed, 0 failed, 0 skipped, 11332ms
```

The probes and the changes above were run at `cc969991`, which has the same product code as `a235b026`. The probes are in `A2-REVIEW-R3-probes.patch` and apply to either.

**Hosted, on `cc969991`:** Windows 102 of 102, as the lead reports. Linux 100 of 101; only `failed_open_ui` failed, by the limit that `58c35b71` changes. **On `a235b026`** `core` on both systems, `fuzz-smoke` and `guard` passed; `viewer` and `linux-viewer` were still pending when this was written.

## Not verified

- The full gate on this head
- Parts 1 and 2 built by themselves
- What round 2 lists: real network drives, cards and sync programs, 100,000 real files, a screen reader
- The header with an open filter field, which the handoff names as too wide in a narrow window, as before
