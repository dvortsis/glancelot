# E1 part (a), resource ledger (PR 26): review, round 2

**Verdict: APPROVED.** No blocking findings. Notes R1 to R5 should be settled in part (b) (E1B), before anything uses these paths.

- Reviewer: fresh-context session that did not implement the packet or write round 1.
- Head: `3dd0917df292432d4eadbf1dda4ccaa64766bb18`. Previous review: `E1-REVIEW.md`, at `5ff64cf`.
- Scope: E1's own changes after `5ff64cf` (`0b4f2ec`, `ca1fdea`, `10605e8`, the resolutions in merge `6c3a21e`, and the lead's `3dd0917`). Changes that only came from `main` are left out.
- **Reproduced** means run on this PC (Windows 11, MSVC 2022, Qt 6.8.3, Release). **Read** means from the code only.

## Earlier findings

| Finding | Result | Evidence |
| --- | --- | --- |
| B1 pressure stays raised | Fixed (reproduced) | Real `QTimer`s, blocking event loop, 2000 ms cooldown: with the fix reverted, 40 of 120 ledger-cycles stuck; on the head, 0 of 120. At 50 and 200 ms the head had 0 of 180 each, but so did the reverted build in this run, so only the 2000 ms figure tells them apart |
| N1 removed reclaimer called | Fixed (reproduced) | Self-removal, retiring its own owner, and destroying the ledger from a reclaimer are clean under AddressSanitizer. So is a 4-thread churn of owners, reclaimers, reservations and pressure (512 reclaimer calls, nothing left live, level Normal) |
| N2 colour reservation | Fixed (reproduced) | 16 MiB with the real `PresentationWindow`: open, close by the user, reopen, close (temporary assertions in `monitor_output_tests`, exit 0). With a fake window: factory returning null, reopen inside `presentationClosed`, close inside `presentationActiveChanged`, destruction while open, and refusal at the live-reservation bound followed by recovery. Always back to 0 |
| N3 waiters on other ledgers | Fixed for `AggregateLimit` (reproduced) | A waiter that retries on every signal got 2 signals, not a loop. Two other refusals still lose the wake, see R1 |
| N4 `retainedImageBytes()` in handlers | Fixed (reproduced) | 3000 random sequences, 100,879 reads inside eight signals, plus one after every step: 0 differences from the independent local count, 0 ledger mismatches |
| N5 test gaps | Fixed (read), with the remaining gaps in R5 | |
| P1 handoff | Present and complete. Its hosted-result gap is closed below | |

## Blocking

None.

## Non-blocking

- **R1. Two refusals still lose their wake-up (reproduced).** Nothing consumes `capacityAvailable` in this PR.
  - `resource_ledger.cpp:200` (`joinBuffer`): when a share moves a charge to a more essential ledger, the ledger that lost the charge isn't signalled. With RetainedCache full at its ceiling, a refused 50-byte request would fit after CpuPixels shares the buffer, but no `capacityAvailable(RetainedCache)` comes. The same happens through `commit` onto an existing key, which signalled only CpuPixels. This is the planned decoded-cache and current-image case.
  - `:579`: a request refused with `TooManyReservations` is woken only by a release in its own ledger, although the bound is shared.
- **R2. A `DisplayManager` changed from inside a reclaimer is left uncharged (reproduced).** `:569` refuses every reservation made during a reclaimer, including those of `syncLedger()`. After such a pass the ledger showed 0 bytes while 4096 were held. The next `DisplayManager` change corrected it. The contract plans to run `enforceBudget` from reclaimers, so E1B needs to reconcile after the pass.
- **R3. `addReclaimer` accepts a retired or unknown owner (reproduced).** `:666` doesn't check the owner. Such a reclaimer is called, and `unregisterOwner` never removes it (`:476` returns early), only its token does. A service that registers late could leave a closure over freed memory. Return 0 instead.
- **R4. Destroying the ledger from a `capacityAvailable` handler is unsafe (read).** The loop at `:240` goes on emitting on the destroyed object when more than one ledger is pending. A control run confirmed that one posted call emits twice. AddressSanitizer can't see the access, because it is inside Qt. Production never destroys the ledger, so this affects tests only. A `QPointer` check would close it.
- **R5. Test gaps found by mutation.** The code is right in each case, but the suite wouldn't notice a break in:
  - the external level as the floor when pressure falls (`:274`), which is contract behaviour and the one most worth adding;
  - the wake after a raised limit, ceiling or quota;
  - closures destroyed outside the lock in `~ResourceLedger`;
  - a refused frame counted in `retainedImageBytes()`;
  - one timer at a time, instead of one per evaluation.
- **R6. Header wording.** `resource_ledger.hpp:98` says owners may be called from any thread, and the new `:129` says to unregister an owner on the ledger's thread. `~CanvasTextureAdmission` can unregister on a render thread, which is safe because it has no reclaimers. Suggested: "unregister an owner that has reclaimers on the ledger's thread". The lead's other comments and the contract line match the code.

For E1B: an external Critical signal while the aggregate is below `recoverAt` runs no reclaimer, because the target is negative (`:249`, read). That follows the contract's formula, but it means OS pressure alone frees nothing.

**Merge state.** `main` is now at `abf09e9`, and this head conflicts with it in `CMakeLists.txt`. This approval covers `3dd0917` only. The resolution makes a new head, and AGENTS.md asks for a reviewer when a conflict is resolved in code.

## Checked, no finding

- **Timer re-arming (reproduced).** 20,000 random sequences of rises, releases, cooldown changes, early fires, and clock jumps in both directions: none stuck, none spinning, no wait below 1 ms, at most 5 timers outstanding. 1000 quick rises leave one timer. 200 ledgers destroyed with a recheck pending were clean. A real suspend was not tested. The code re-arms on an early fire and accepts a late one.
- **Merge of `main` (read, from the remerge diff).** Both resolutions are right. Against `main`, `viewer_controller.cpp` differs only by E1's two granted lines.
- **GUI-thread cost (reproduced).** Reserve plus release takes about 135 ns, and the same with 4000 live. `updateImage` with a reference held costs about 0.6 us more with the output closed (0.83 against 0.26) and 1.1 to 1.3 us more with it open, compared with the same code with `syncLedger()` disabled. Nothing blocks and no user code runs under the lock. This isn't noticeable.
- **`reference_pin`.** 53.69 s here, 26.76 s hosted (24.31 s at `5ff64cf`). The added cost is about a microsecond per image change, so the change can't explain a run of over 240 s. The cause of that run is still unproven; load is likely.

## Tests

In build slots, on the clean head:
```
ctest -R '^resource_ledger$' --repeat until-fail:200
100% tests passed out of 1        Total Test time (real) =  60.24 sec

ctest -R '^(resource_ledger|viewport|monitor_output|monitor_customization|reference_pin)$'
3/5 Test #46: monitor_customization ............   Passed    9.40 sec
4/5 Test #52: reference_pin ....................   Passed   53.69 sec
5/5 Test #56: resource_ledger ..................   Passed    0.27 sec
100% tests passed out of 5        Total Test time (real) =  66.24 sec
```
Hosted CI, run 51009993748, attempt 1, on this head: all jobs passed. In `viewer`, `resource_ledger` started once and passed in 0.27 s, with no retry (59 of 59 passed). `linux-viewer`: 58 of 58.

## Mutations

16 of my own, each rebuilt, run against `resource_ledger_tests` and restored. 5 detected, 11 survived.

| Mutation | Result |
| --- | --- |
| A shorter cooldown doesn't replace a later recheck | detected |
| Reclaim target read once per pass | detected |
| `aggregateRefused` never cleared | detected |
| No signal for the released ledger | detected |
| Colour reservation kept after close | detected |
| No wake when the limit, a ceiling or a quota rises (3) | survived, R5 |
| External level ignored when falling | survived, R5 |
| `~ResourceLedger` destroys closures under the lock | survived, R5 |
| Refused frame left out of `retainedImageBytes()` | survived, R5 |
| A timer armed on every evaluation | survived, R5 |
| Wait may be 0 | survived; equivalent, the remainder is always at least 1 ms |
| Colour reservation never committed | survived; the charge is the same either way |
| Pass doesn't keep the core alive | survived; undefined behaviour, the real code is clean under AddressSanitizer |
| Pass doesn't hold the closure it calls | survived; undefined behaviour, as above |

## Not verified

- `cache` (budget test) was not run locally: the gate lock was in steady use. It is left to the gate.
- The full Windows and Docker gate, `reference_pin_native`, real device loss, several monitors, a real suspend and resume, and physical GPU memory.
- The cause of the November hosted retry (F-017) and of the single slow `reference_pin` run.
