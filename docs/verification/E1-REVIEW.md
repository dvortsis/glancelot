# E1 part (a), resource ledger (PR 26): review

**Verdict: CHANGES REQUIRED** (one blocking code finding, B1, and the missing handoff, P1)

- Reviewer: fresh-context session that did not implement the packet.
- Head: `5ff64cf14b2805cde88505e673ed15c3abae164e` (`claude/e1-resource-ledger`).
- Base: `15a8fe838ef0697fc3b33ceaf24c2a9b9508939c` (`git merge-base origin/main 5ff64cf`). `main` was at `aba84eb`; `git diff 15a8fe8 aba84eb` changes nothing in `src`, `include`, `app`, `ui`, `tests`, `cmake` or root `CMakeLists.txt`.
- Scope: `git diff 15a8fe8 5ff64cf`, 8 files, +1345/-7. It is part (a) of two stacked PRs. `IoScheduler`, `probeSystemLimits`, OS and cgroup limits, reclaimer registration and the decode-path tests (crash after reserve, cancel during transfer, late completion) are not counted against it.
- Evidence labels: **reproduced** means run on this PC (Windows 11, MSVC 2022, Qt 6.8.3, Release). **Read** means from the code only.

## Blocking

### B1. Pressure can stay raised after the cooldown, and that ledger then never rechecks again (reproduced)

`src/app/resource_ledger.cpp:241-259`, callback at `:252-256`.

The recheck timer clears `recheckAt` only when `Clock::now() >= recheckAt`. Qt timers can fire early. When one does:

1. `recheckAt` keeps its value.
2. `evaluatePressureLocked` sees `elapsed < cooldownMs`, and `deadline < recheckAt` is false because the two are equal. No timer is queued.
3. `recheckAt` is now in the past, so every later rise has a later deadline and never queues a recheck either. The loss is permanent for that ledger. It is not one missed tick.

The level then falls only if some later reserve, release or setter evaluates after the cooldown. A refused request does not: `tryReserve` returns at `:560-565`, before `evaluatePressureLocked`.

A scratch probe compiled the packet's `resource_ledger.cpp` unchanged, raised and cleared external pressure, and ran an event loop well past the cooldown:

```
raw timer: 7 of 100 fired early (cooldown 50 ms), worst 0.350 ms early
ledger: 6 of 100 stuck above Normal long after the cooldown
raw timer: 6 of 10 fired early (cooldown 2000 ms), worst 5.323 ms early
ledger: 6 of 10 stuck above Normal long after the cooldown
```

2000 ms is the default `Thresholds::cooldownMs`. A second probe checked the consequences:

```
packet: cooldown 50 ms:   4 of 60 instances stuck; Background refused in 4; all 3 later raise/clear cycles stuck in 4
packet: cooldown 200 ms:  7 of 60 instances stuck; Background refused in 7; all 3 later raise/clear cycles stuck in 7
packet: cooldown 1000 ms: 1 of 20 instances stuck; Background refused in 1; all 3 later raise/clear cycles stuck in 1
callback clears recheckAt unconditionally: 0 of 60, 0 of 60, 0 of 20 stuck
```

**What a user would notice.** In this PR alone, nothing. Only `presentation` CpuPixels counts toward the aggregate, at most 256 MiB of quota against the 1 GiB fallback limit, and nothing in production calls `notifyExternalPressure`. Once part (b) enables limits and pressure, a short spike could leave prefetch refused (Elevated) or thumbnails and prefetch refused (Critical) after memory has recovered, until some other ledger activity happens. An idle window with only refused requests would not recover by itself.

**Why it blocks anyway.** Falling after the cooldown is contract behaviour ("Pressure with hysteresis") that this PR implements. It fails often at the shipped default, part (b) builds on it, and the fix is small.

**Fix.** Clear `recheckAt` unconditionally in the callback, so an early fire re-arms for the remainder. Add a regression test that fails before the fix. The existing test does not catch this (see below), so force the early case: for example, a clock or timer seam in the `.cpp`, or a loop over many ledgers in a blocking event loop.

**Relation to the hosted retry (F-017).** Run 43328658766 failed `resource_ledger` once after 37.56 s and passed on retry in 0.26 s. The log has no output from the failed attempt.

- A failed `QTRY_*_WITH_TIMEOUT(..., 10000)` polls for a further 20 s in Qt 6.8.3 (`QTRY_TIMEOUT_DEBUG_IMPL`), so **one** stuck wait costs about 30 s. B1 at `tests/resource_ledger_tests.cpp:315` or `:322` fits that.
- `thread->wait(30000)` at `:427` would also cost 30 s. I found no deadlock by reading.
- I did not reproduce the suite failure: 50 of 50 full repeats and 1500 of 1500 runs of the pressure test passed. The sleeping poll inside `QTRY_*` probably hides most early fires.

B1 is therefore a plausible cause, not a proven one. The implementer should record the investigation in the handoff.

## Required before merge (process)

### P1. `docs/handoff/E1-HANDOFF.md` is missing

The queue row requires it, and the PR body promises it "in a follow-up push". The PR has no comments. The body gives the base, a scope summary, the lead-owned files and "29 cases". Still to supply:

- fail-before evidence for the new assertions;
- the grant check as actual command output;
- targeted `ctest` output and the full offscreen suite result, with baseline failures named;
- "Decisions taken" and "Open questions for the lead";
- failure and cancellation cases covered, and which contract acceptance tests move to part (b);
- anything unverified, and the F-017 investigation.

## Non-blocking

- **N1. A removed reclaimer can still be called (reproduced; fix before part (b) registers any).** `resource_ledger.cpp:286-311` copies all callbacks, then runs them without checking that each is still registered. The probe removed a later-tier reclaimer from an earlier one, and it still ran. If an earlier reclaimer closes a pane whose own reclaimer captured `this`, the later call uses freed memory. Recheck the token under the lock before each call. No production reclaimer exists yet.
- **N2. The 16 MiB colour atlas is not reserved (read).** The contract's `CanvasTextureAdmission` row asks for it as a fixed owned reservation, and `presentation_window.*` is untouched. Add it, or defer it explicitly in the handoff.
- **N3. Cross-ledger waiters are not woken (read).** `releaseLocked` (`:281`) signals only the released handle's ledger. A Thumbnails request refused with `AggregateLimit` gets no `capacityAvailable(Thumbnails)` when Transfer frees the space. `setLimitSources` (`:486-487`) does signal every member. No consumer exists yet; settle it in part (b).
- **N4. `retainedImageBytes()` lags inside signal handlers (read).** `LedgerSync` runs at scope exit, so a slot on `referenceShed`, `referenceChanged` or `imageRouted` reads the count from before the change (`display_manager.cpp:180`, `:877`). Only tests call it today.
- **N5. Test gaps.**
  - `textureAdmissionKeepsItsArithmeticAndHoldsReservations` never reaches a ledger refusal, because the local check refuses first. **Reproduced:** with the `setOwnerQuota` line removed from `canvas_texture_admission.hpp`, it still passes.
  - `configureProcessLedger()` and its two ceilings have no assertion (read).
  - `twoWindowsOnOneSourceChargeOnceAndCloseInAnyOrder` clears the reference when it closes index 2, which its own comment calls the presentation window; the reference is index 1 (`:528`, `:536`). It also uses bare admission objects, not windows.

## Checked, no finding (read unless noted)

- **Accounting.** Release is idempotent under the lock. Commit shrink, commit onto an existing key and charge migration balance. Overflow is checked before any sum. Several slots on one `QImage` charge its pixels once; each allocated texture is charged separately.
- **Threading and lifetime.** The order is always the admission mutex, then the ledger mutex, and no user code runs under either. Handles keep the core alive, so late render-thread releases are safe. The process ledger is deliberately leaked.
- **User-visible behaviour.** `enforceBudget`, `admitPin` and `setReferenceImage` still decide with the same numbers, and the ledger result never changes which image is kept. A current frame above the budget is still shown and counted in `unaccountedBytes`. Texture admission checks the same local limit first; a new ledger refusal would need 4096 live reservations, and running out of owners falls back to the local check.
- **OS headroom.** Nothing queries it in this PR. In `effectiveLimit`, unknown sources are ignored, a known zero gives a limit of 0 (all aggregate requests refused, as the contract says) and very large values do not overflow. Part (b) must not report a failed probe as 0.
- **Performance.** Each presentation change adds at most six short reservations on the GUI thread. A texture reservation happens only when a texture is created, not per frame. No OS memory query was added.
- **Tests.** No fixed sleeps.
- **Grants.** The root `CMakeLists.txt` source block and `include` line, and the budget construction in `viewer_controller.cpp` (one include, one constructor line), are granted by PHASE3-CYCLE1. `display_manager.*` and `canvas_texture_admission.hpp` are E1's. The frozen header is unchanged.

## Test output

Run through `scripts/build-slot.ps1`, in `build-review-e1`. Other sessions were building at the same time.

```
resource_ledger, ctest --repeat until-fail:50:
1/1 Test #56: resource_ledger ..................   Passed    0.29 sec
100% tests passed out of 1

resource_ledger_tests: Totals: 29 passed, 0 failed, 0 skipped, 0 blacklisted, 233ms
pressureRisesAtOnceAndFallsOnlyBelowRecoverAfterCooldown alone: 0 failures in 1500 runs

1/6 Test #17: viewport .........................   Passed    0.15 sec
2/6 Test #31: cache ............................   Passed   14.00 sec
3/6 Test #39: monitor_output ...................   Passed    2.91 sec
4/6 Test #46: monitor_customization ............   Passed   10.05 sec
5/6 Test #52: reference_pin ....................   Passed   48.44 sec
6/6 Test #53: reference_pin_native .............   Passed   59.63 sec
100% tests passed out of 6
```

`cache` is a budget test. It ran in a build slot, not under the gate lock, and passed first time. The 29 includes QTest's `initTestCase` and `cleanupTestCase`.

## Not verified

- The cause of the hosted `resource_ledger` failure.
- Linux behaviour, including B1 there.
- Real device loss, multi-monitor output and physical GPU memory use.
- The full suite, `folder_grid`, `input_ui` and the full gate (not run, by instruction). Hosted `ci-ok` is green on this head, with the retry described above.

## Re-review

The fix diff for B1 plus the handoff. N1 to N5 may be fixed here or carried to part (b) in the handoff.
