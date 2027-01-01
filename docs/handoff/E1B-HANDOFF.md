# E1B handoff

- Branch `claude/e1b`, draft PR #153. Exact base: `f4e12ffd` (`main`), not stacked.
- Code tip: `735d65d42511848171e1ecb8bb8338ce1c7261bf`. Only this document follows it.
- **Nothing has been compiled or run yet.** Two Linux runs are queued (see "Tests"). Windows: unverified.
- The branch and D1B (`0a52f319`) merge without conflicts (`git merge-tree`).

## What changes for the person

- With little free memory, thumbnails load one at a time and no photo is loaded ahead. Before, lookahead and thumbnails went on as if there were room, on Linux without looking at the free memory at all.
- An opened photo is never refused for what other parts of the app hold, and it never waits for the new limit.
- When memory runs very short, photos that were kept for a quick return are dropped. Going back to one then reads it again.
- In a container, or a Windows job with a memory limit, a photo that is too large for it in full stays at the size of the window, with the message that exists for that today. Before, the system could end the app.
- A step to the next photo or folder no longer waits while the app looks for the next folder on a slow drive.
- On a PC with more than about 3.3 GB free nothing changes. That number is calculated, not measured: full caches, and 256 MiB of reads under way.

## R1 to R6

| Finding | Now | Test |
|---|---|---|
| R1 a refusal loses its wake-up | A charge that moves away wakes who was refused for that ledger's ceiling. A freed reservation wakes every ledger that was refused because there were too many. The same flaw existed for what pressure had held back: it is woken when room is freed and when the pressure is over. | `aChargeThatMovesWakesWhoWaitedForTheCeiling`, `aFreedReservationWakesEveryLedger`, `whatPressureHeldBackIsWoken` |
| R2 a change inside a reclaimer isn't counted | `DisplayManager` reserves once more after the reclaimer | `aChangeInsideAReclaimerIsCountedAfterIt` |
| R3 a reclaimer without an owner | `addReclaimer` returns 0 for an unknown or retired owner | `aReclaimerNeedsALivingOwner` |
| R4 a receiver destroys the ledger | The loop stops | `aReceiverMayDestroyTheLedger` |
| R5 gaps in the tests | The code was right, so these fail only with a mutation, not on the base | `anExternalSignalIsTheFloorForPressure`, `aRaisedLimitWakes` (3 rows), `theLedgerDestroysItsReclaimersOutsideTheLock`, `aFrameThatTheLedgerRefusesStillCounts`, `oneCooldownTimerIsArmed` |
| R6 wording in the header | The frozen header already says it (lines 129 and 130), so nothing changed and there is no test | none |

## The rest

- **`IoScheduler`.** Each job with bytes holds a ledger reservation until it ends. A refused job is noted under the scheduler's lock, in the same step as the refusal, so a wake-up can't fall between the two. The lock order is scheduler, then ledger, never the reverse. The ledger emits outside its lock.
- **The probe** (`src/app/resource_limit_probe.*`) reads `/proc/meminfo` and cgroup v1 and v2, or `GlobalMemoryStatusEx` and the job object on Windows. It runs on a thread of its own, every 2 s while the ledger is in use and every 10 s otherwise. A missing or nonsensical file counts as no limit. Only `app/main.cpp` starts it, so no test sees the memory of its machine.
- **CACHE-01 and IO-01.** The decoded-photo cache counts in the ledger and is dropped under pressure: `theLedgerCountsWhatIsKept`, `memoryPressureDropsWhatIsKept`, `aFullCacheLeavesRoomForThePhoto`.
- **F-123.** Steps and listings have `stepPool`. Lookahead keeps `navigationPool`, because D1B rewrites that line. Both share the one second that closing waits at most. Test: `aStepNeverWaitsForLookahead`, within the folder and into the next one. Steps and the search now run at the same time, on copies of one `Navigator`. Read: what the copies share is constant (`FolderOrder`), atomic (its serial) or has a lock (the installed reader, `FolderPass`), and the grid and `sortKeyPool` already list beside the steps.

## What the contract asks for and 1.0 leaves out

The lead agreed to each. They are also in the contract's new section "What 1.0 does".

1. `DecodeClient::memoryAllowance` stays. Nothing of the ledger refuses an opened photo, except after `shutdown()`, which nothing calls.
2. The 256 MiB for all reads together stay, without a ceiling for transfers. The ledger doesn't count what the decoder process uses besides its picture.
3. The thumbnail cache is one fixed reservation of 64 MiB. Cached photos under 256 KiB aren't counted.
4. Textures stay outside the total.
5. Nothing calls `notifyExternalPressure` or `shutdown()`, and there is no user cap until E3.
6. There are no reclaimers for Background and Quality, and no extra sample before a large reservation.
7. An addition: the probe adds what the ledger holds to 40 % of the free memory. That includes the 64 MiB of the thumbnails while their cache is still empty, so early in a session the limit can be up to 64 MiB too high, as much as the safety reserve.

## For C3

- Four panes of 24 MP at the Fit step fit beside full caches, and so do four whole ones: `fourComparePanesFitBesideFullCaches`. None of the cuts is in its way.
- Panes must reserve with `Priority::Foreground`. With Visible they meet the room that is kept for an opened photo, and are refused.
- `TooLarge` comes from a pane's 64 MiB of textures in 4-up. At a step of 4096 pixels, 24 MP take 43 MiB. At 8192 the photo comes whole, with 92 MiB, which is `TooLarge`. So a pane has to choose its step from its own size, not from the window's as `viewBucket()` does.

## Where D1B meets this

- `viewer_controller.cpp`: one line after `handlers.fits` in `decode()` wraps it for the first step. D1B's `openAllowance`, `strictAllowance` and `startEarlyFull` then respect a container by themselves, through `DecodeLadder::allowance`.
- `decode_cache.hpp` (different lines), `failed_open_ui_tests.cpp`, `fs_watch_tests.cpp`, `decode_tier_tests.cpp`.
- D1B's 0-byte places aren't charged. Its give-way between large thumbnails and an opened photo still rests on the scheduler's own 256 MiB.

After the two are joined, run `decode_tier`, `thumbnails`, `failed_open_ui`, `fs_watch` and `io_scheduler`.

## The three tests that used lookahead to hold up steps

They now hold the steps' own thread, through the new hook `beforeNavigation`. Each keeps its assertions. The fault run takes away the guard that each one is about:

| Test | Its promise | Guard taken away |
|---|---|---|
| `aRetryWaitsForAPendingStep` | the old photo isn't read again while a step is pending | 37: the check in `rereadShown()` |
| `lateBaselineKeepsInFlightFolderOpen` | a late first look at the folder doesn't drop the open that is under way | 38: the check in `reconcileObservation()` |
| `aListingIsTakenAlsoIfAPhotoIsOpenedMeanwhile` | a listing that is ready isn't lost | 39: it is let go as soon as it is handed over |

## Tests

Both runs are in the Linux machine's line, at the code tip:

- **Main run:** `glancelot` and 17 test programs; tests `resource_ledger`, `io_scheduler`, `cache`, `fs_watch`, `late_baseline`, `step_without_listing`, `failed_open_ui`, `decode_client`, `decode_tier`, `reference_pin`, `monitor_output`, `thumbnails`, `meta_roles`, `metadata`, `animation`, `viewer_acceptance`, `image_canvas`. Log: `e1b-735d65d4.log`. Output: **pending**.
- **Fault run:** 39 entries, `e1b_fault_1` to `e1b_fault_39`. Each runs the tests it is about with one fix or guard taken away, and must fail. Log: `e1b-735d65d4-faults.log`. Output: **pending**.

A red entry alone proves little. For each fault the function and the line that failed have to be written down here. Fault 24 puts the scheduler back to the base, and all six of its functions must fail. Both functions of fault 25 must fail. Only fault 13 may end by its time limit. A test stops at its first failed check, so checks behind that one that no fault reaches have to be named.

Changed on purpose: `processLedgerEnforcesTodaysCeilings` now expects the 64 MiB of the thumbnails to be taken from the start.

## Failure and cancellation cases

Memory short before and during work; a limit that shrinks while jobs run; 300 rounds of memory released by another thread while a job asks; a receiver that destroys the ledger; shutdown with jobs under way; a hanging search for the next folder; cgroup v1, v2, both, `max`, unreadable, negative, over 64 bits, and a path that leaves the mount.

## Decisions taken

- **One thumbnail or file of tags at a time always goes on.** What fills the memory may be the photo on screen, which is never released, and the grid would stay empty.
- **The cache reserves as Foreground.** Its pictures exist already and are often the ones on screen. Refusing them frees nothing.
- **Under pressure the whole cache goes,** as it does today for an opened photo that needs the room.
- **Lookahead in a container** starts only if four times its picture fits beside what the app holds, because the system would end the app.
- **Limits under 64 MiB count as unreadable,** as the app can't start with so little.

## Files outside the row's grant

`git diff --name-only f4e12ffd..HEAD` names 24 files. Outside the row, each allowed by the lead: `src/app/resource_limit_probe.*`, its line in `CMakeLists.txt`, `app/main.cpp`, `src/app/decode_cache.*`, `src/app/decode_ladder.hpp`, `src/app/fs_monitor.hpp`, `docs/contracts/RESOURCE-LEDGER.md`. In `viewer_controller.cpp`, `stepPool` is the rider.

## Open questions for the lead

None.

## Unverified

- Everything until the runs are back, and all of Windows, above all `GlobalMemoryStatusEx` and the job object's limit. Tests cover only the choice between the job's two limits.
- The probe in a real container with a memory limit.
- `shutdownLetsRunningWorkEnd` has jobs under way, but no decoder process. That a retired process releases its job once is tested in `fs_watch` (`retiredWorkerReleasesAdmissionExactlyOnce`), without looking at the ledger.
- D1B and this branch joined: they merge as text, but nobody has built the result.
- Memory in use compared with what the ledger counts (F4's long run).
