# EN-12 handoff: one worker-session client for decode and prefetch

Written for: the lead and the fresh reviewer of EN-12. This was a cloud session on Linux.

| | |
| --- | --- |
| Branch | `claude/en-12-decode-client` |
| PR | [dvortsis/glancelot#33](https://github.com/dvortsis/glancelot/pull/33) |
| Base SHA | `15a8fe838ef0697fc3b33ceaf24c2a9b9508939c` (`origin/main` at start; also the merge base) |
| Code tip SHA | `9ae7f3062423fab1335a8edd49d94d798a12b1b5`. This handoff commit sits on top of it. Review with `git diff 15a8fe8 <branch tip>`. |
| Qt used | 6.8.3 `gcc_64` from `scripts/linux-bootstrap.sh` (aqt) |
| Docker / Windows | Not run. Windows coverage is the PR's hosted `viewer` job plus the lead's gate. |
| ui-design-skills | Not used: no UI changed. |

## What changed

| File | Change |
| --- | --- |
| `src/app/decode_client.hpp`, `.cpp` (new) | `glancelot::detail::DecodeClient` owns one decoder worker session (see below). It is internal to `src/app` and is not a shared header. |
| `src/app/viewer_controller.cpp` | `decode()` and `startPrefetch()` build a `Request` plus `Handlers` and call `decodeClient` / `prefetchClient`. Removed: `worker`, `prefetchWorker`, both leases, both `TransferSegment`s, both output buffers, both admitted-byte counters, both deadline timers, `workerGeneration`, `responseSourceToken`, and three now-unused includes. 2254 → 2120 lines. |
| `cmake/ViewerSources.cmake` | One `# EN-12` block adds `decode_client.{cpp,hpp}` to `GLANCELOT_VIEWER_SOURCES`. |
| `cmake/En12Tests.cmake` (new), `CMakeLists.txt` (+1 `include` line, granted) | The `decode_client` test target, labelled `process`. |
| `tests/decode_client_tests.cpp` (new) | 8 focused tests. The executable is also its own fake worker. |

Acceptance check:

```
$ grep -c readAllStandardOutput src/app/viewer_controller.cpp
0
$ grep -c readAllStandardOutput src/app/decode_client.cpp
1
```

### What `DecodeClient` owns

- **Process launch:** `glancelot-decoder` next to the app, or the test seam's program, with stderr sent to the null device.
- **Arguments:** `workerArguments(Request)` is the only place that maps a request to argv.
- **JSON-line protocol:** the 64 KiB cap (`kMaxControlBytes`) and the line split. It also handles these messages:
  - `error`;
  - `revision`, in `--source-revision` mode;
  - `probe`: geometry bounds (32768 px, 256 MiB), then the caller's headroom check, then I/O admission at the request's priority, then the `TransferSegment`, then the `{"key"}` reply;
  - `decoded`: the source token and geometry are validated, then the client returns an owned sRGB copy.
- **`acknowledge()`:** writes the `ok\n` reply.
- **Deadline:** 15 s by default, or set by `setDeadline`.
- **Crash or exit:** the lease and the segment are released, then the process.
- **Cancel:** through `retireIoProcess`, which holds the lease and the segment until the killed process stops.
- **Generation fence:** every handler runs only when the request's generation equals the caller's generation source *and* the signal comes from the session's own process. This is the old `token!=generation||process!=worker` check, unchanged.

`ViewerController` keeps everything that interprets a result:
- the failure texts (all unchanged, mapped from `DecodeFailure`);
- the perf spans;
- the cache insert and reuse;
- the status line, `notePosition`, `DisplayManager::updateImage`, lookahead and metadata.

### D1 extension point (DECODE-TIER)

`DecodeClient::Request` is the in-process request. D1 adds `tier`, `edge` and `refresh` there and maps them in `workerArguments()`. It then checks the echoed `tier`, `sourceWidth`, `sourceHeight` and `final` in the `probe` and `decoded` branches of `readOutput()` / `probe()`, and returns them through `Result`, which already carries the worker's full `message`. Decode and prefetch then both get tiers from one place. Tiers are not implemented here.

## Tests (actual output)

### New unit tests: `decode_client` (tip `9ae7f30`)

```
PASS   : DecodeClientTests::initTestCase()
PASS   : DecodeClientTests::decodesThroughTheTransferSegment()
PASS   : DecodeClientTests::malformedLineIsRejected()
PASS   : DecodeClientTests::oversizedLineIsRejected()
PASS   : DecodeClientTests::staleGenerationIsDropped()
PASS   : DecodeClientTests::staleDecodedResultIsDropped()
PASS   : DecodeClientTests::crashMidResponse()
PASS   : DecodeClientTests::deadlineExpiry()
PASS   : DecodeClientTests::decodeAndPrefetchDoNotCrossTalk()
PASS   : DecodeClientTests::cleanupTestCase()
Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 926ms
```

Stability: `ctest -R "^decode_client$" --repeat until-fail:20` passed 20 of 20 runs (18.3 s).

What each test covers:

| Test | What it covers |
| --- | --- |
| `decodesThroughTheTransferSegment` | Probe → key → segment → decoded. The pixels, size and sRGB colour space are the worker's. The token and `color` are passed through. Exit 0 proves the `ok` acknowledgement reached the worker. The launch lease and then the probe lease (`ioChanged` ×2) are taken, and the client is idle with 0 active jobs afterwards. |
| `malformedLineIsRejected` | A non-JSON line → `InvalidResponse`, and nothing else is delivered. |
| `oversizedLineIsRejected` | A 65,537-byte line → `ControlLimit`. The cap is checked before parsing. |
| `staleGenerationIsDropped` | Control: the current generation receives the revision token. When the generation moves on before the reply, no handler runs, `exited` included. |
| `staleDecodedResultIsDropped` | The generation moves on after the probe is admitted. The decoded pixels that follow, and the exit, are never delivered. |
| `crashMidResponse` | The worker writes a partial line and dies (exit 9). Only `exited(9)` is delivered, the partial line is never parsed, and the lease and segment are released. |
| `deadlineExpiry` | A hung worker → `timedOut`. Cancel kills it, the process object is released, and the lease returns. |
| `decodeAndPrefetchDoNotCrossTalk` | Two clients on one owner, as in the controller: concurrent sessions get their own pixels; a stale prefetch generation drops only the prefetch; cancelling the decode session leaves a live prefetch worker running, and it then exits 0 on its acknowledgement. |

### Fail-before evidence

Each variant deliberately broke `decode_client.{cpp,hpp}`. The script rebuilt the test, ran the named function, and restored the file. All 12 variants fail. The runs that ended at about 30 s are 10 s `QTRY` waits that timed out.

```
### variant no-acknowledge -> decodesThroughTheTransferSegment (exit 1)
FAIL!  : DecodeClientTests::decodesThroughTheTransferSegment() 'record.exitCode.has_value()' returned FALSE. ()
### variant no-srgb -> decodesThroughTheTransferSegment (exit 1)
FAIL!  : DecodeClientTests::decodesThroughTheTransferSegment() Compared values are not the same
### variant no-launch-lease -> decodesThroughTheTransferSegment (exit 1)
FAIL!  : DecodeClientTests::decodesThroughTheTransferSegment() Compared values are not the same
### variant no-control-cap -> oversizedLineIsRejected (exit 1)
FAIL!  : DecodeClientTests::oversizedLineIsRejected() Compared values are not the same
   Actual   (*record.failure)            : 1
   Expected (DecodeFailure::ControlLimit): 0
### variant parse-errors-ignored -> malformedLineIsRejected (exit 1)
FAIL!  : DecodeClientTests::malformedLineIsRejected() 'record.failure.has_value()' returned FALSE. ()
### variant no-generation-fence -> staleGenerationIsDropped (exit 1)
FAIL!  : DecodeClientTests::staleGenerationIsDropped() Compared values are not the same
   Actual   (stale.calls): 1
   Expected (0)          : 0
### variant no-generation-fence -> staleDecodedResultIsDropped (exit 1)
FAIL!  : DecodeClientTests::staleDecodedResultIsDropped() Compared values are not the same
   Actual   (stale.calls): 2
   Expected (0)          : 0
### variant exit-keeps-session -> crashMidResponse (exit 1)
FAIL!  : DecodeClientTests::crashMidResponse() '!client.active()' returned FALSE. ()
### variant partial-line-parsed-at-exit -> crashMidResponse (exit 1)
FAIL!  : DecodeClientTests::crashMidResponse() 'record.exitCode.has_value()' returned FALSE. ()
### variant no-deadline -> deadlineExpiry (exit 1)
FAIL!  : DecodeClientTests::deadlineExpiry() 'record.timedOut' returned FALSE. ()
### variant shared-fence-source -> decodeAndPrefetchDoNotCrossTalk (exit 1)
FAIL!  : DecodeClientTests::decodeAndPrefetchDoNotCrossTalk() 'current.exitCode.has_value()' returned FALSE. ()
### variant cancel-kills-all -> decodeAndPrefetchDoNotCrossTalk (exit 1)
FAIL!  : DecodeClientTests::decodeAndPrefetchDoNotCrossTalk() 'prefetch.active()' returned FALSE. ()
```

What the variants did:

- `shared-fence-source`: every client fences on the generation source of the last client constructed.
- `cancel-kills-all`: `cancel()` kills every other process the owner holds.
- `partial-line-parsed-at-exit`: the finished handler flushes leftover output as a final line.

The first version of the cross-talk test passed `cancel-kills-all`, because the prefetch finished before the decode was cancelled. Commit `9ae7f30` makes it deterministic.

### Targeted existing suites (tip `9ae7f30`, Linux offscreen, `-j4`)

```
 1/13 Test #52: reference_pin ....................   Passed   14.67 sec
 2/13 Test  #7: viewer_acceptance ................   Passed    4.87 sec
 3/13 Test #26: fs_watch_ui ......................   Passed    1.43 sec
 4/13 Test #25: late_baseline ....................   Passed    0.92 sec
 5/13 Test #55: decode_client ....................   Passed    0.93 sec
 6/13 Test #32: io_scheduler .....................   Passed    0.06 sec
 7/13 Test #38: format ...........................   Passed    0.02 sec
 8/13 Test #44: tabs_recovery ....................   Passed   52.55 sec
 9/13 Test #23: fs_watch .........................   Passed   69.97 sec
10/13 Test #24: fs_watch_budget ..................   Passed   17.28 sec
11/13 Test #54: stack_confirm_ui .................   Passed   96.28 sec
12/13 Test #42: recovery_controller ..............   Passed   12.08 sec
13/13 Test #31: cache ............................   Passed    2.36 sec

100% tests passed, 0 tests failed out of 13
```

`fs_watch`, `late_baseline` and `stack_confirm_ui` drive the real decode and prefetch paths through `fs_watch_decoder_fixture`. That includes the foreground and prefetch deadline hooks, `dieAt` crashes and the `workerStarted` seams. `viewer_acceptance` and `reference_pin` use the real `glancelot-decoder`. There is no separate decoder or worker ctest target; `format` and `thumbnails` exercise the decoder binary.

### Full offscreen suite (`d29e479`: the same product code as the tip; `9ae7f30` changes only the test file)

`ctest -j4 --output-on-failure`, all 55 tests:

```
100% tests passed, 0 tests failed out of 55
Total Test time (real) = 319.61 sec
```

Budget-labelled tests passed on the first run (`folder_grid` 148.57 s, `input_ui` 49.65 s, `window_slots` 14.77 s, `fs_watch_budget` 19.70 s), so there was nothing to rerun.

## Grant check

```
$ git diff --name-only origin/main...HEAD
CMakeLists.txt
cmake/En12Tests.cmake
cmake/ViewerSources.cmake
docs/handoff/EN-12-HANDOFF.md
src/app/decode_client.cpp
src/app/decode_client.hpp
src/app/viewer_controller.cpp
tests/decode_client_tests.cpp
```

All of these are granted by the brief. `CMakeLists.txt` has exactly one added line, `include(cmake/En12Tests.cmake) # EN-12 (lead grant)`. Untouched: `include/glancelot/*` (including `viewer_controller.hpp`), `docs/WORK-QUEUE.yaml`, `.github/*`, `scripts/ci/*` and `scripts/lead-*`. Code diff: 684 insertions and 245 deletions, about 930 lines. `pr_guard` reports `code=True, 0 error(s)`.

## Decisions taken

1. **Behaviour is preserved verbatim, quirks included.** The following match the old code and are flagged under the open questions below:
   - the deadline handler is not generation-fenced;
   - the `exited` path of the decode session stops the deadline only while `loading`;
   - `start()` neither retires a session that is still running nor clears `output`;
   - a normal exit does not clear the output buffer.
   
   *Alternative:* tidy these up now. Rejected, because the brief says no behaviour change.
2. **Handlers are a struct of `std::function`s, captured per request and held through `shared_ptr`.** A handler may then `cancel()` or `start()` the next request without destroying itself; the revision path's `cancel(); decode(file,token,true)` does exactly that. *Alternatives:* an abstract delegate interface, which needs two subclasses inside `Private`; or Qt signals, whose queued and direct ordering would differ from the inline code.
3. **The client is not a `QObject`.** It takes the controller (`q`) as owner, so processes keep `q` as their parent and connection context, and `retireIoProcess(…, q, …)` disconnects them exactly as before.
4. **The prefetch exit path:** the client now releases the lease and segment and calls `deleteLater` itself, and then `cancelLookahead()` runs. Before, `cancelLookahead()` called `retireIoProcess` on an already-stopped process, which disposes it immediately. The end state and the queued `ioStatsChanged` are the same.
5. **sRGB is tagged on the owned copy inside the client.** The decode path tagged it after the move and prefetch before the insert; the result is identical. It also gives D1 one place for contract invariant (b).
6. **Failure texts stay in `viewer_controller.cpp`,** mapped from `DecodeFailure`, so the translation sources and the strings tests compare against do not move.
7. **Tests use a self-hosted fake worker** (`decode_client_tests --fake-worker <scenario> [--source-revision] <file>`) rather than `fs_watch_decoder_fixture`. That fixture has no malformed, oversized or hang modes, and it belongs to FS-WATCH. The existing suites still cover the controller-level paths through that fixture.
8. **The cross-talk test runs its second session at `JobPriority::Thumbnail`.** `IoScheduler` refuses a `Prefetch`-priority probe while a foreground job is active (`io_scheduler.cpp:115`), and the controller never runs the two at once.
9. **`<windows.h>` stays in `viewer_controller.cpp`,** because other `Q_OS_WIN` code there may rely on it. Only `io_job_lease.hpp`, `transfer_segment.hpp` and `<QColorSpace>` were dropped; `decode_client.hpp` provides the first two.

## Open questions for the lead

1. **A pre-existing latent bug, preserved and worth fixing in D1 or a small follow-up.**
   - An EN-11 quiet refresh (`viewer_controller.cpp:417`) decodes with `loading == false`.
   - If that worker crashes or exits without an image, the `exited` handler sees `!loading`, so it neither stops the deadline nor reports anything, and `processError` is ignored too.
   - About 15 s later the still-running deadline calls `fail("Decoder timed out…")`, which clears `imageReady` on an image that is still shown.
   
   *Suggested fix:* stop the deadline in `exited` regardless of `loading`, or fence `timedOut` on an active session.
2. **Should the deadline be generation-fenced inside `DecodeClient`?** Today every caller cancels, which stops it, whenever the generation changes, so this is harmless. D1's per-tier refinement might not keep that invariant.

## Unverified

- Windows (MSVC build, `GlobalMemoryStatusEx` allowance in its new home, `.exe` program name): covered by the PR's hosted `viewer` job and the lead's gate, not run here.
- Docker build: not run (no Docker in this session).
