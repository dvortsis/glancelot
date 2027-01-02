# E1B, IoScheduler behind the resource ledger and the system's limit (PR 153): review

**Verdict: CHANGES REQUIRED.** Two blocking points, both in tests: one can't find what it is for, and one doesn't compile on Windows. The app code has no blocking finding.

- Reviewer: fresh-context session that did not work on the packet.
- Reviewed: `f4e12ffd..fcc1add6` (code tip `735d65d4`), all 24 files, against the E1B row, PERF-04, `docs/contracts/RESOURCE-LEDGER.md` with its section "What 1.0 does", and R1 to R6 of `E1-REVIEW-R2.md`.
- Method: reading only. Nothing was compiled or run. The packet's own runs are still queued.

## Blocking

**B1. `noWakeUpIsLost` can't find the lost wake-up it is named for** (`tests/io_scheduler_tests.cpp`). There are two reasons:

- *The race can't happen in it.* The ledger emits `capacityAvailable` from a call posted to its own thread, which is the test's main thread. `tryAgain` runs on the main thread too. So the scheduler's receiver can never run in the middle of `tryAdmit`, whatever the other thread does. If `ledgerRefused_` were set after the scheduler's lock had been dropped, the test would still pass.
- *From the second round on, another signal covers a loss.* Each round ends with `sched.release(1)`, which always queues an `admissionAvailable` of its own. No events are processed before the next round asks, so that signal arrives inside the next round's `QTRY_VERIFY2_WITH_TIMEOUT`. By then the memory is free, and the job is admitted.

It also passes if no round was ever refused. The code itself is right. In the app the race can do little today: thumbnails ask on the main thread, and the reader of tags, which asks on threads of its own, also tries again by time. So either of these is enough: remove the test and its claim in the handoff (`aJobThatWasHeldBackIsWoken` covers the plain wake-up), or make it find the race:
1. Ask on another thread, while the main thread releases the memory and processes events. After a refusal, wait for `admissionAvailable` and only then ask again.
2. Deliver what `release(1)` has queued before the next round starts.
3. Count the rounds that were refused, and require at least one.
4. Show that it fails when `ledgerRefused_` is set after the lock has been dropped, and not only when the connection is taken away.

**B2. `cache_tests` doesn't compile on Windows** (`tests/cache_tests.cpp:384`). `theLedgerCountsWhatIsKept` names a variable `small`. The file includes `fs_monitor.hpp`, which includes `fs_revision.hpp` and with it `<windows.h>` without `WIN32_LEAN_AND_MEAN`. That reaches `rpcndr.h`, which has `#define small char`. GCC doesn't notice, so the queued Linux runs won't show it. This is the known cause `windows-macro-as-a-name` in `docs/RED-RUNS.yaml`. Rename the variable. I searched the other added lines for the names on that list and found no other.

## Not blocking

- **N1. No free memory at all counts as "unknown".** `headroom()` in `resource_limit_probe.cpp` returns `kUnknown` for `available == 0`, and the limit then becomes the fallback of 1 GiB. Linux does write `MemAvailable: 0 kB` when memory is at its shortest. At that moment the limit would rise, and lookahead would be let go on. The opened photo isn't affected. Tell a missing line from a 0, and add a row to `theProbeReadsFreeMemory`.
- **N2. In a container, the first step leaves the cache in place.** `forFirstStep` hides the container's limit from the whole check in `decode()`, so the check also doesn't drop up to 128 MiB of cached photos when only the container is short. Dropping them refuses nothing and makes it less likely that the system ends the app.
- **N3. The container's limit is compared with pictures only.** The app's own memory besides them isn't subtracted (`overheadBytes` stays 0, and only the 64 MiB reserve is). In a container of 1 GiB a photo of about 50 MP still passes the check, and the system could end the app. The handoff's "Before, the system could end the app" says more than this. Subtract the process's own use, or name the gap.
- **N4. Nested Windows jobs.** `QueryInformationJobObject` with no handle describes only the innermost job, so the limit of an outer job isn't seen. Add this to "Unverified".
- **N5. For C3.** The handoff's claim holds for admission: 448 MiB already held, four whole photos of 24 MP (366 MiB) and one transfer (92 MiB) make 906 MiB of 1024. But that is 88 %, so the pressure level rises and the app drops its photo cache. The claim is also only tested at the fallback limit. Starting from the same 448 MiB, a PC needs about 1.3 GB free. With less, the last pane is refused, although that photo alone would open. C3 needs a message for that.
- **N6. An opened photo that the ledger refuses isn't counted at all.** `tryReserve` returns a refusal before it looks at the pressure, and `chargeLocked` then lets the photo through without a reservation. `DisplayManager` does the same with the photo on screen (`unaccountedBytes`). This has two results. The refusal itself doesn't make the app drop its cached photos, which happens only after a later sample, up to 10 seconds on. And the probe sees the memory that the photo took but doesn't add it back, so that photo does lower the app's own limit, which the contract's new section says can't happen. The app gets slower, not stuck. `memoryPressureDropsWhatIsKept` covers only a photo that still fits. Either start the reclaimers on such a refusal, or say so in the contract's section.

## Together with D1B (`0a52f319`) and batch 19

- E1B and D1B merge without a text conflict. Read at the joined tree: the wrapper around `handlers.fits` takes D1B's new arguments, and `openAllowance`, `strictAllowance` and `startEarlyFull` respect the container.
- "Give way" still works. It starts from `admissionThrottled` for an opened photo, which comes only from the scheduler's own 256 MiB, and the ledger never refuses such a photo. A place of 0 bytes isn't charged and doesn't stop the rule that one thumbnail at a time goes on.
- **J1, for after the merge:** D1B's `memoryFor()` in `thumbnail_service.cpp` asks `DecodeClient::memoryAllowance` directly, without the container's limit. A thumbnail that is decoded alone can need more than 1 GiB, so in a container it could get the app ended. Lookahead has a check for this in `IoScheduler`, and thumbnails don't.
- **J2:** D1B remembers a neighbour that was refused, so that no decoder starts for it again. It does so only for a refusal in `fits`. A refusal by the ledger or the container comes later, as `Admission`, so with little memory a decoder starts and is refused each time lookahead is scheduled. It costs time only.
- The branch conflicts with `lead/integrate-19` (`a38fd11a`) in `app/main.cpp`: both add one line after `ViewerController viewer;`. Both lines stay.

## Checked, no finding

- **The opened photo.** No answer of the probe refuses it or makes it wait. For `Foreground`, `chargeLocked` returns false only after `shutdown()`, which nothing calls. Its one wait, for the 256 MiB of all reads together, is the same as on `main`.
- **Locks.** The order is scheduler, then ledger, everywhere. The ledger emits and runs reclaimers without its lock. A refusal is noted under the scheduler's lock, which the receiver of `capacityAvailable` also takes, so the code itself loses no wake-up. The one refusal that isn't noted is lookahead's check against a container, and nobody waits for that one. A refused job asks again only after a change, so there is no busy loop.
- **R1 to R4.** Fixed as described. The signal loop stops when a receiver destroys the ledger. `DisplayManager` reserves once more after a reclaimer, and only once.
- **Reservations.** Each is held by its job and given back when the job is erased, once, also on cancel and after a killed process has ended. Cache entries give theirs back on eviction, and the owner goes with the cache.
- **The probe.** One thread, one sample at a time, every 2 or 10 seconds, never on the UI thread. Closing waits for a sample under way, which reads a few small system files. cgroup v1, v2, both, nested, `max`, vanished and unreadable files are right. The Windows calls, flags and sizes match the documentation I know.
- **The 40 % rule with the app's own memory added.** It can't grow without bound: each byte that the app takes raises the limit by 0.6 byte at most, so with almost none free the limit is about 64 MiB below what the app holds (for exactly 0, see N1). It does swing: the decoder's own buffers aren't counted, so a sample taken during a decode is lower, and the next one recovers. On a PC that is short of memory this can drop the cached photos and stop lookahead for some seconds. It never touches the photo on screen.
- **"Above about 3.3 GB nothing changes".** The calculation is right: 40 % of it covers the 1 GiB kept for an opened photo, the 64 MiB reserve and 256 MiB of reads. The limit follows with a delay of 2 to 10 seconds, so a burst can be held back for that long.
- **A busy PC with 4 or 8 GB.** With 600 MB free, a 24 MP photo on screen and an empty cache, thumbnails still run as usual. With more held they come one at a time and lookahead stops. Nothing gets stuck, because one job always goes on and every release wakes the others.
- **F-123.** Nothing changeable is shared between the two threads: orders are constant, serials atomic, and the reader of sort keys has locks. Stale results are still dropped by token. Both pools share the one second at closing.
- **The three changed tests** still check their promise, now by holding the steps' own thread. `processLedgerEnforcesTodaysCeilings` still proves 64 MiB exactly: that much is held, and one more byte is refused.
- **Compile errors.** None found by reading except B2, `#ifdef Q_OS_WIN` and the other tests included.
- **Grant.** The files outside the row are the ones that the lead allowed. `pr_guard` reports 0 errors. No fixed sleep or short deadline was added.

## Not verified

- Everything that needs a build or a run: the 17 test programs, the 39 faults and all of Windows. The handoff must show which function and line each fault failed at before this packet is approved.
- A real container or Windows job with a limit, and the free memory of a real PC under load.
- The joined tree of E1B and D1B, beyond reading it.
