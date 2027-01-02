# E1B, IoScheduler behind the resource ledger and the system's limit (PR 153): second review

**Verdict: APPROVED, by reading.** B1 and B2 of the first review are fixed, and there is no new blocking finding. Nothing of this packet has been compiled or run yet, so the two queued runs still have to show what the handoff expects of them (see "Before the merge").

- Reviewer: a fresh-context session that worked neither on the packet nor on the first review.
- Reviewed: `d3d5429d..756a911f` (code tip `5ceed9a7`, 11 files), and the merge `d3d5429d` with `lead/integrate-19` (`a38fd11a`). The rest was read in `E1B-REVIEW.md` (at `fcc1add6`).
- Method: reading only. The author's list of 45 faults was read too, for 34, 35 and 40 to 45.

## Not blocking

- **R2-1. In a container, a large thumbnail can be given up for something that is over in a moment.** `memoryFor()` (`src/app/thumbnail_service.cpp:155`) compares with everything that the ledger holds, and that includes jobs that are about to end: a photo being read ahead, or the thumbnail process that was just stopped to give way and hasn't ended after 500 ms. Before this change such a thumbnail started beside that job, or waited in the queue if both together were over the scheduler's 256 MiB. Now `pump()` drops it, and its tile stays empty until it is asked for again. This needs a container that is nearly full, and nothing gets stuck. A fix would be to drop it only if it wouldn't fit without the scheduler's `admittedBytes()` either, and else to leave it in the queue.
- **R2-2. Only one of the three rows of `aContainerLeavesAPhotoAtASmallerStep` can show N2.** In the two rows that end with "fit", the try for full detail empties the cache anyway, as it did before. Only "its format has no smaller step" has a single decode. So fault 41 must fail in that row, at `decodedCacheCount()<=1`. The handoff should say so, as it does for faults 43 and 44.
- **R2-3. Two details in the contract's section.**
  - Pictures of an open animation aren't in the ledger either (up to 512 MiB, with a limit of their own in `animation_stream.hpp`). So they aren't compared with a container's limit, and they lower the app's own limit as an uncounted photo does. The section doesn't name them.
  - "At the next sample that raises the pressure, 2 to 10 seconds later": it can also be sooner, because any reservation that succeeds looks at the pressure too. "Within about 10 seconds" is right.

## The points that were asked about

**B1, `noWakeUpIsLost`.**
- *It finds a lost wake-up.* The ledger counts the refusal inside `tryReserve`, while the other thread still holds the scheduler's lock. The test releases the memory after that. If the refusal were noted only after that lock, the receiver could run first, find nothing noted, and no signal would come. The signal of `release(1)` is taken within its own round, and it is posted after the ledger's own, so nothing is left over that could hide a loss in the next round.
- *It doesn't fail on a slow machine without a fault.* Every wait has 10 seconds and ends on a condition. Once the refusal has been counted, `admitted` is false whatever the timing. Exactly one signal per refusal is right: the first one of the ledger takes the note, and a second one finds none.
- *It can't hang.* The loop has a deadline, the main thread holds no lock in `join()`, and no check returns while the thread runs.
- *Fault 45* drops the lock, waits 20 ms, and notes the refusal after that. That is the error that the test is named for. The 20 ms only make it likely in each round, and the handoff says so.

**J2, the trial admission.**
- *It takes nothing from an opened photo.* Trial and release are one expression on the GUI thread, where photos are admitted too, and lookahead isn't tried while a photo is being decoded or waits. A reader of tags on another thread can be refused in that instant; it tries again by time.
- *It doesn't stay booked.* The lease gives it back in every case.
- *There is no circle.* A trial that fails releases nothing, so it wakes nobody. One that succeeds wakes the others once and forgets the refusal. `admissionAvailable` starts no lookahead. The trial can't raise the pressure by itself: lookahead gets at most half of a limit up to 2 GiB, and above that it would take several GiB held.
- *No photo ahead is passed over for good.* It is tried again each time lookahead is due. As before this packet, nothing makes lookahead due just because memory came free. What can't be decoded at all stays refused until the file changes, as in D1B.
- `Admission` comes only after `fits`, so the remembered need is always that of this photo.

**N2, the cached photos go first.** For the first step, `most` is the system's allowance, as before, so there is no new refusal. For full detail both numbers are the same, so nothing changes there. `cache.clear()` doesn't touch the photo on screen, which `image` holds. For a photo that is in the cache, the first step only looks at the revision and never gets to this check. Full detail after a cached smaller step does, as before.

**J1, large thumbnails.** No deadlock: what has no room fails at once, and the loop goes on with the next one. Giving way doesn't use this check. An empty tile isn't asked for again by itself, so there is no loop either. See R2-1.

**N1, no free memory.** With `MemAvailable: 0` the limit is what the ledger holds, less 64 MiB. Then:
1. The pressure goes to Critical. The cached photos are dropped, and the photo before the current one if the output doesn't show it. Nothing new is kept.
2. Lookahead stops. Thumbnails and tags go on one at a time.
3. An opened photo is decoded as before, without a reservation where the ledger refuses one.
4. The next sample with free memory raises the limit, which wakes who was refused. The pressure ends once the app holds less than 65 % of the limit.

The app stays usable, and each step reads its photo again. The 64 MiB of the thumbnails are always held, so even right after the start, with a limit of 0, the pressure is Critical and the result is the same. A missing line, no number, and more than there is are still "unknown".

**The merge and D1B.**
- The one conflict, in `app/main.cpp`, is resolved rightly: the probe comes after the controller, so it also ends before it.
- `DecodeCache` keeps D1B's facts beside the reservation. `openAllowance`, `strictAllowance`, the early full decode and the decode of a pinned photo respect the container through `DecodeLadder::allowance`. `decode_client.*` and `animation_controller.*` are exactly as in batch 19.

**The texts** say what the code does, apart from R2-3.

**Compile errors and rules.** None found by reading, and no name that Windows defines as a macro. No short deadline was added, and the one wait that asserts that nothing starts carries its `sleep-ok`. `git diff --name-only a38fd11a..756a911f` names the 26 files of the handoff, and `pr_guard` against that base reports 0 errors.

## Before the merge

- The main run and the fault run at `5ceed9a7` have to be back. For each fault the handoff then names the function and line that failed, above all 41 (R2-2) and 43 to 45.
- Batch 19 has to be on `main` first, because this branch contains it.

## Not verified

- Everything that needs a build or a run, on Linux and on Windows.
- A real container or Windows job with a limit, and a PC that really has no free memory.
