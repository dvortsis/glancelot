# E1 part (a) handoff: the resource ledger behind the presentation cache and canvas textures (PR 26)

The original session ended in November 2026 without a handoff. A later session wrote this one while fixing the findings of `docs/verification/E1-REVIEW.md` (`dd5693f`, branch `claude/review-e1`). "Original session" and "this round" are kept apart below.

| | |
| --- | --- |
| Branch | `claude/e1-resource-ledger`, not stacked. Part (b), row E1B, stacks on it |
| Packet base | `15a8fe838ef0697fc3b33ceaf24c2a9b9508939c` |
| Reviewed head, the base of this round | `5ff64cf14b2805cde88505e673ed15c3abae164e` |
| `main` merged in | `c26891d656d2731828bc25d07269e19f58b8d69d`, by merge commit `6c3a21e` |
| Code tip, which every local result below ran on | `6c3a21e7d902c03b11124fff167e5fbef3fe1fc7`. Later commits change documents only |

Fix commits: `0b4f2ec` (B1, N1 to N5), `ca1fdea` (one more test), `6c3a21e` (merge).

## For the reviewer: a conflict resolution in code

Merging `main` conflicted in two places. Both were adjacent added lines.

- `CMakeLists.txt`: keeps `include(cmake/ResourceLedgerTests.cmake)` beside the SAFETY-01 and EN-12 includes.
- `src/app/viewer_controller.cpp`: keeps `#include "resource_ledger_setup.hpp"` and drops `#include "io_job_lease.hpp"`. EN-12 (PR 33) moved its only users to `decode_client.*`.

Against `main`, `viewer_controller.cpp` still differs by E1's two granted lines only. `configureProcessLedger()` runs before `Private`, so also before the two `DecodeClient` members in it.

## What changed for each finding

| Finding | Result | Where |
| --- | --- | --- |
| B1 pressure stays raised | Fixed. The callback always clears `recheckAt`. An early fire evaluates, is still inside the cooldown, and queues one timer for the remainder. The wait is at least 1 ms, so it can't spin | `resource_ledger.cpp`, `evaluatePressureLocked` |
| N1 a removed reclaimer is called | Fixed. A pass keeps tokens and looks each one up under the lock right before its call. `unregisterOwner` drops the owner's reclaimers. Removed closures are destroyed after the lock is dropped, because one that owns a `Reservation` would deadlock. A reclaimer may destroy the ledger itself | `runReclaim`, `removeReclaimer`, `unregisterOwner`, `~ResourceLedger` |
| P1 no handoff | This document | |
| N2 colour atlas not reserved | Fixed. `DisplayManager` holds `colorResourceBytes()` (16 MiB) as an owned GpuTextures reservation while its presentation window exists | `display_manager.cpp`, `syncColorReservation` |
| N3 waiters on other ledgers not woken | Fixed. The ledger remembers which ledgers it refused with `AggregateLimit` and signals them when the aggregate falls or the headroom is lowered. A release that only moves a shared charge wakes nobody extra | `noteChangeLocked`, `wakeAggregateWaitersLocked` |
| N4 `retainedImageBytes()` out of date in handlers | Fixed. It reconciles before it reads | `display_manager.cpp` |
| N5 test gaps | Fixed. The ledger's own quota refusal is reached, `configureProcessLedger()` is tested against `DecodeCache::capacityKiB` and `ThumbnailService::kCacheBytes`, and the reference window is index 1 with checks after every close | `resource_ledger_tests.cpp` |

New file `src/app/resource_ledger_clock.hpp`: the clock and timer behind the cooldown, replaceable in tests. The frozen header is unchanged.

## Fail-before evidence

Each row reverts or breaks one thing on the code tip, rebuilds `resource_ledger_tests`, runs it and restores the file. All 39 were detected. The full output is `docs/verification/E1/fail-before.txt`. Rows marked `(5ff64cf)` there restore the reviewed behaviour. The clock seam doesn't exist at `5ff64cf`, so B1 is shown with the fix reverted, not on that commit.

```
B1 callback clears recheckAt only when due       FAIL aTimerThatFiresEarlyIsArmedAgain            armed 0, expected 1
N1 pass uses a snapshot, no re-lookup            FAIL aReclaimerRemovedDuringAPassIsNotCalled     removedCalls 1, expected 0
                                                 FAIL aReclaimerMayDestroyTheLedger
N1 unregisterOwner keeps reclaimers              FAIL aReclaimerRemovedDuringAPassIsNotCalled     unregisteredCalls 1, expected 0
N1 closure destroyed under the lock (2 rows)     HUNG in aRemovedReclaimerIsDestroyedOutsideTheLock (deadlock, stopped after 45 s)
N2 no colour reservation                         FAIL theOutputHoldsItsColourReservation          0, expected 16777216
N3 no wake when the aggregate falls              FAIL aggregateRoomWakesEveryLedgerItRefused      1 signal, expected 2
N4 getter does not reconcile first               FAIL retainedBytesAreCurrentInsideSignalHandlers 16384, expected 32768
N5 admission sets no owner quota                 FAIL textureAdmissionKeepsItsArithmeticAndHoldsReservations
N5 configure, each of its four settings removed  FAIL processLedgerEnforcesTodaysCeilings
N5 test closes the wrong window                  FAIL twoWindowsOnOneSourceChargeOnceAndCloseInAnyOrder, all 3 orders
```

23 rows cover the original session's assertions: refusal order, ceiling, aggregate, headroom, overflow, release once, commit, share charge and migration, deduplication, unknown sources, shedding, cooldown, tier order, reserving reclaimers, live bound, retired owners, shutdown, Shadow, and slot and texture release. One mutation went unnoticed at first: with the level allowed to fall above `recoverAt`, the suite passed, because the existing case's one-hour cooldown hid it. `pressureHoldsAboveRecoverWithNoCooldownLeft` now covers it.

Not shown to fail: `handlesMayOutliveTheirLedger` and `reservationsAreThreadSafe`. Breaking either gives undefined behaviour, not a reliable failure.

## Tests

Windows 11, MSVC 2022, Qt 6.8.3, Release, inside a build slot.

`ctest -R '^resource_ledger$' --repeat until-fail:200`:
```
1/1 Test #56: resource_ledger ..................   Passed    0.36 sec
100% tests passed out of 1
Total Test time (real) =  59.66 sec
```
`resource_ledger_tests`: `Totals: 38 passed, 0 failed, 0 skipped, 0 blacklisted, 263ms` (includes QTest's `initTestCase` and `cleanupTestCase`).

Targeted:
```
1/5 Test #17: viewport .........................   Passed    0.10 sec
2/5 Test #39: monitor_output ...................   Passed    2.67 sec
3/5 Test #46: monitor_customization ............   Passed   10.09 sec
4/5 Test #52: reference_pin ....................   Passed  123.65 sec
5/5 Test #56: resource_ledger ..................   Passed    0.34 sec
100% tests passed out of 5
```
`cache` (budget test, under the gate lock):
```
1/1 Test #31: cache ............................   Passed   11.78 sec
100% tests passed out of 1
```

**`reference_pin` timed out once** (240 s limit) in an earlier run on `0b4f2ec` plus a test-only change. It was still passing cases when it was stopped. On the code tip it took 124 s in `ctest` and 89 s on its own, with the time spread evenly over its cases. The review measured 48 s. On hosted Windows it took 24.31 s at `5ff64cf` and 24.40 s at `0b4f2ec`, so the fix did not slow it down. Load on this PC is the likely cause, not a proven one.

**Full suite.** Not run locally, by instruction. The hosted jobs cover it. On the code tip `6c3a21e` (run 50988782808), the `linux-viewer` job ran the full offscreen suite: 58 of 58 passed, `resource_ledger` in 0.22 s and `reference_pin` in 9.40 s. On Windows, on `0b4f2ec`, before the merge, run 50971791962 passed: 49 of 49, `resource_ledger` first time in 0.27 s, and 7 of 7 advisory budget tests. The result on the final head is in the PR.

## Grant check

`git diff --name-only origin/main...HEAD`, with `origin/main` at `c26891d`:
```
CMakeLists.txt                           granted by PHASE3-CYCLE1: source block and one include line
cmake/ResourceLedgerTests.cmake          granted (new)
docs/handoff/E1-HANDOFF.md               this document
docs/verification/E1/fail-before.txt     evidence
src/app/display_manager.cpp              E1's
src/app/resource_ledger.cpp              E1's (new)
src/app/resource_ledger_clock.hpp        E1's (new)
src/app/resource_ledger_setup.hpp        E1's (new)
src/app/viewer_controller.cpp            granted: budget construction, one include and one line
src/render/canvas_texture_admission.hpp  E1's
tests/resource_ledger_tests.cpp          E1's (new)
```
Nothing is outside the grant. `pr_guard.py`: `code=True, 0 error(s)`, with a notice that the PR is over 1,500 changed lines.

## Failure and cancellation cases covered

Every refusal reason, with nothing changed on refusal; overflow and negative sizes; double release, move and destructor release; a retired owner; `kMaxOwners` and `kMaxLiveReservations`; a charge that moves over a ceiling; a timer that fires early; reclaimers that reserve, remove themselves, remove others, retire an owner or destroy the ledger; `shutdown()` with work in flight; handles that outlive the ledger; reference refusal and shedding at the same budget as before; texture release after device loss, at the level of `CanvasTextureAdmission`.

## Moved to part (b), row E1B

- Contract acceptance tests: probe, crash after reserve, cancel during transfer, transfer teardown, late completion, measured peaks.
- `IoScheduler` on the ledger, `probeSystemLimits`, real limits and external pressure.
- Reservations for the decoded cache and the thumbnails. Their ceilings are set, but nothing charges those ledgers yet.
- Registering reclaimers. Each owner must remove its own on the ledger's thread. Removal from another thread can't stop a call that has already started.
- Waking requests refused with `PressureShed`. They get `pressureChanged`, not `capacityAvailable`.
- "Two windows" with real windows, and device loss through a real renderer. The unit test uses bare admission objects.

## F-017: the hosted retry of `resource_ledger`

Run 43328658766 at `5ff64cf` failed once after 37.56 s and passed on retry in 0.26 s. The failed attempt left no output. B1 is a **plausible cause, not a proven one**:

- The review reproduced the stuck level outside the suite, in 6 of 10 ledgers at the default cooldown. One stuck wait costs about 30 s in `QTRY_*_WITH_TIMEOUT`, which fits.
- Neither the review (50 full repeats and 1500 of the pressure case) nor this round reproduced the suite failure.
- With the fix, 200 of 200 local repeats passed, and so did the hosted run's first attempt. That fits the explanation but doesn't prove it.

## Not verified

- From the original session: its commits and the PR body say the suite passed on a Linux offscreen build and promise full-suite results. No output was kept. Whether the M0 Shadow step was gated on its own, as the contract asks, is unknown too.
- 200 repeats on **hosted** Windows, which the queue row now asks for. See the first open question.
- That production calls `configureProcessLedger()`: the function is tested, but its call in the `ViewerController` constructor is checked by reading only.
- Real device loss, several monitors, physical GPU memory, and the full Windows and Docker gate.
- AgentMemory was unavailable in this session, so nothing was recalled from it or saved to it.

## Decisions taken

- **Clock seam in a private header**, picked up when a ledger is constructed. Alternatives: change the frozen header, or rely on hundreds of timed repeats. The seam makes the early fire deterministic.
- **`unregisterOwner` drops the owner's reclaimers.** The frozen header doesn't say this. The alternative leaves a closure over a destroyed owner registered if its token is forgotten.
- **The colour reservation belongs to the `presentation` owner,** not to the window's canvas group as the contract's table suggests. That group's quota is its whole texture budget, so charging it there would take 16 MiB from textures. `presentation_window.*` isn't E1's either. The reservation is taken just after the window is created and released when it is closed, slightly before Qt really deletes it. GpuTextures is outside the aggregate in M1, so no decision depends on that gap.
- **`retainedImageBytes()` reconciles on read.** Alternative: reconcile before each signal, at every emit site. Only tests call it today.
- **Lowering the foreground headroom also wakes refused ledgers,** because it frees the same room.

## Open questions for the lead

1. The queue row asks for `--repeat until-fail:200` on hosted Windows. No workflow does that, and `.github/*` is not E1's to change. Can the lead run it, or accept the 200 local Windows repeats?
2. Is dropping reclaimers in `unregisterOwner` acceptable as contract behaviour? If so, the header comment should say it, along with "remove a reclaimer on the ledger's thread".
3. The contract puts the colour atlas under the canvas group's owner. Please confirm the `presentation` owner, or have part (b) raise that group's quota by 16 MiB.
