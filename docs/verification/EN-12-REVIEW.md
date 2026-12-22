# EN-12 review: one worker-session client for decode and prefetch (PR 33)

**Verdict: APPROVED.** Nothing blocking. Six non-blocking notes, best handled in D1.

| | |
| --- | --- |
| Reviewed head | `0bc7dbed8543f60f4ba23975ff926580d66e0b6e` (`claude/en-12-decode-client`) |
| Base | `15a8fe838ef0697fc3b33ceaf24c2a9b9508939c` (also the merge base with `main`) |
| Reviewer | Fresh context, did not write the packet |
| Platform | Windows 11, MSVC 2022, Qt 6.8.3, full build of the head succeeded |

## Behaviour equivalence

I compared `startPrefetch` and `decode` at the base with `DecodeClient` plus the new handlers, by reading both.

| Area | Result |
| --- | --- |
| Generation fence | Same. `current()` is the old `token==generation && process==worker` test, at the same points: after each admission, and on `started`, `readyRead`, `errorOccurred` and `finished`. |
| Protocol | Same order and limits: 64 KiB cap before parsing, parse error, `error` phase, revision, probe, decoded, unknown phase. |
| Probe | Same order: bounds, headroom (decode still clears the cache first), admission, lease, segment, key reply. |
| Deadline | Same: 15 s, started just before the process, not fenced, stopped by cancel and by a decoded image. Prefetch keeps its own timer. |
| Admission | Same. Decode takes a zero-byte lease before launch; prefetch does not. |
| Result order | Same for decode, revision (cache hit and miss) and prefetch, including where `ok` is written relative to the signals. |
| Error text | All 11 protocol failure texts, the timeout, the two process errors and the two exit statuses are unchanged. |
| Cancel and destructor | Same. The lease and segment go to `retireIoProcess` and are held until the process stops. The non-Windows destructor still waits on both processes. |
| R3-B2 hang | Not reintroduced. `transfer_segment.hpp` is unchanged, and the segment is dropped only after the process has stopped or through `retireIoProcess`. |
| Threads | Same. Everything runs on the owner's thread as before; decoding stays in the worker process. |

Two small differences have no user-visible effect. When a prefetch worker exits by itself, the client now releases the lease, segment and process
directly, where `retireIoProcess` used to do it for the already-stopped process. The end state is the same. And when launch admission is refused, the diagnostic trace
(`GLANCELOT_TRACE_FILE`) now still writes `decode:started`, where the old code returned first.

## Defect hunt

- **Lifetime:** the clients are members of `Private`, and `q` is initialised before them. `~Private` cancels both, which disconnects
  the processes from `q`. A process that already ended is fenced by `process==nullptr`. I found no use after free.
- **Re-entrancy:** the running handler set is held by `shared_ptr`, and `readOutput` touches no member after a handler that ends the
  session. The revision path's `cancel(); decode(...)` is safe.
- **Double finish, lost prefetch, cross-talk:** none found. Each client has its own process, buffer, segment, lease, timer and
  generation source.

## Other checks

- `include/glancelot/` has no change.
- `readAllStandardOutput` does not occur in `src/app/viewer_controller.cpp`.
- All changed files are in the row's `granted_files`, plus the required handoff. `CMakeLists.txt` gains one line.
- The tests have no fixed sleeps, and every wait has a 10 s deadline.
- D1 can add tier fields to `Request`, map them in `workerArguments()` and read the echo from `Result::message`, with no second copy.

## Findings (all non-blocking)

1. **Existing bug, preserved: a failed quiet refresh later reports a timeout.** `src/app/viewer_controller.cpp:902`, with `:417`.
   An EN-11 quiet refresh decodes with `loading == false`. If its worker exits without an image, the `exited` handler does not stop
   the deadline, so up to 15 s later `fail("Decoder timed out...")` clears `imageReady` for an image that is still shown. The base
   does the same, so it is outside this PR. I confirmed it by reading, not with a test. *Fix, in D1 or a small follow-up:* stop the
   deadline in the client's `finished` handler, and add a test.
2. **The handler comment overstates the fence.** `src/app/decode_client.hpp:62-64` says every handler runs only for the current
   request. `timedOut` is not fenced, and `outputReady` runs before the fence. *Fix:* name both exceptions, or fence `timedOut`.
3. **Two preconditions are not written down.** `src/app/decode_client.cpp:55` and `:66`, `:161`. `start()` assumes that no session is
   running; otherwise it orphans the old process, and a leftover segment makes the next probe fail. `ioChanged` must not call
   `cancel()` or `start()`, because the code goes on using the session after it. Both hold today. *Fix:* document them and add
   `Q_ASSERT(!process)` to `start()`.
4. **`revision` and `decoded` are called without a null check.** `src/app/decode_client.cpp:126` and `:143`. The other handlers are
   checked. Both callers set the ones they need. *Fix:* check them, or say in the header that they are required.
5. **Some branches have no focused test.** `tests/decode_client_tests.cpp` does not cover a worker `error`, invalid probe bounds, a
   headroom or admission refusal, invalid decoded geometry, or an unknown phase. `crashMidResponse` ends with `_Exit(9)`, so it
   covers a non-zero exit and not `QProcess::CrashExit`. The packet did not ask for these. *Fix:* D1 adds them as it changes those
   branches.
6. **`acknowledge()` writes to the current session, not the one that decoded.** `src/app/decode_client.cpp:100` and
   `src/app/viewer_controller.cpp:939`. The old code wrote `ok` to the captured process. Between the result and the
   acknowledgement, `notePosition` can emit `tabsChanged` synchronously (`clearUnavailable`, `:215`). If a listener ever started
   another decode there, `ok` would go to the new worker, which is waiting for its key. No listener does so today: the ones in
   `ui/Main.qml` are bindings, `slideshowObserve` (flags and timers only) and a `Qt.callLater`. *Fix:* acknowledge before
   `notePosition`, or have the call name its session.

## Test output (Windows, reviewed head)

```
 1/10 Test  #7: viewer_acceptance ................   Passed   11.30 sec
 2/10 Test  #8: thumbnails .......................   Passed    6.46 sec
 3/10 Test #25: late_baseline ....................   Passed    2.20 sec
 4/10 Test #26: fs_watch_ui ......................   Passed    4.44 sec
 5/10 Test #32: io_scheduler .....................   Passed    0.26 sec
 6/10 Test #38: format ...........................   Passed    0.13 sec
 7/10 Test #44: tabs_recovery ....................   Passed   66.74 sec
 8/10 Test #52: reference_pin ....................   Passed   52.16 sec
 9/10 Test #55: stack_confirm_ui .................   Passed  186.62 sec
10/10 Test #56: decode_client ....................   Passed    1.64 sec
100% tests passed out of 10
```

Budget-labelled suites, under the gate lock, first run:

```
1/3 Test #23: fs_watch .........................   Passed  124.90 sec
2/3 Test #31: cache ............................   Passed    7.79 sec
3/3 Test #42: recovery_controller ..............   Passed   15.60 sec
100% tests passed out of 3
```

`ctest -R '^decode_client$' --repeat until-fail:10` also passed. There is no separate decoder or worker target; `format` and
`thumbnails` use the decoder binary.

### Fail-before evidence, repeated on Windows

I broke `decode_client.cpp` in four ways in the review worktree, rebuilt the test and restored the file:

| Break | Tests that failed |
| --- | --- |
| No generation fence | `staleGenerationIsDropped`, `staleDecodedResultIsDropped`, `decodeAndPrefetchDoNotCrossTalk` |
| No control cap | `oversizedLineIsRejected` |
| Deadline never started | `deadlineExpiry` |
| Exit keeps the session | `decodesThroughTheTransferSegment`, `crashMidResponse`, `decodeAndPrefetchDoNotCrossTalk` |

The handoff's other eight breaks were not repeated.

## Not covered here

- `folder_grid` and `input_ui` were skipped: the lead reports that they fail on this PC for an unrelated reason.
- The full suite, the Docker build and a Linux run. The PR's `ci-ok` is green on this head; the full gate is still needed before merge.
