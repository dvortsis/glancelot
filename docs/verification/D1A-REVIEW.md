# D1A review, part 1: decode tiers behind a switch (PR 67)

**Verdict: CHANGES REQUIRED.** I found no defect in what the user gets with the ladder off. One new test fails about four times in ten on unchanged code, and part of the packet's acceptance is neither tested nor named as open.

- Reviewed head: `b82a48d6cd7cb9d0cb430d250961c0cd8720838c` (`claude/d1a-decode-tier`)
- Base: `4f2775846c4784236226554d2b0d89fba46438cf` (merge base with `origin/main`)
- Reviewer: fresh context, no part in the packet. Windows, MSVC 2022, Qt 6.8.3, offscreen, generated files only.

## Must be fixed

### B1. A new test fails about 40% of the time

`tests/decode_tier_tests.cpp:566`, `aLateBaselineRefreshesWithoutGoingDown (Full on screen)`. In 20 runs of this test alone on unmodified product code it failed 8 times, each time with:

```
FAIL!  : DecodeTierTests::aLateBaselineRefreshesWithoutGoingDown(Full on screen) Compared values are not the same
   Actual   (bench.overlaps): 1
   Expected (0)             : 0
```

It also failed in one of two unmodified runs of the whole program (49 passed, 1 failed). This would fail the gate.

The test releases the folder scan as soon as the Full is on screen. The decoder that delivered it may still be ending. `viewer_controller.cpp:439-442` waits for the old decoder only while a refinement is pending; otherwise it runs `cancel();refresh();` and starts the next one at once. The base did the same, so this is not a regression. But the handoff says "A refresh waits until the Full it replaces is gone, so two decodes of one photo never overlap", and that is not true with a Full on screen. The contract asks for a test that no two decodes of one generation overlap, so wait in both cases in the product. Relaxing the test instead needs the lead's decision and a corrected handoff.

My build of the test decoder had one extra branch, which runs only when a script asks for it; this test does not.

### B2. Acceptance that is neither tested nor named as open

The D1A row asks for the contract's groups Fencing, Refresh and Phase 1 state, among others. I found no test for these items in this PR or, by reading, in `claude/d1a-fit-first` at `ca5ccdc`, and the handoff does not list them as open:

| Item of the contract | State |
| --- | --- |
| A reference pinned at Fit refines to Full | **Not implemented.** My test with the ladder on: the reference stays 1024 pixels wide after the Full arrives. |
| The controller drops an equal-tier result that arrives twice | Works (my test), but `mayApply` can return `true` always and the tier, client and cache tests do not notice. |
| The controller drops a late Fit after the Full | Only the `DisplayManager` half is tested. |
| A new generation shows a new Fit although the Full of the old revision was shown | Not tested. |
| A file rewritten repeatedly starts at most one refresh per observation | Not tested. |
| `controllerLateCoalescedBaselineDecodesOnce` with the ladder off and on | Off only in this PR. |
| A slideshow step during refinement | Not tested. |

The handoff also lists "the shared decode memory taken by background jobs" as covered. The background jobs in that test hold 1 KiB each, so memory is never short. Replacing `refineWhenAdmitted()` with giving up is not noticed by those three programs either.

Add the tests, or have the lead move the ladder-only items to part 2 by name. The pinned reference needs code before the ladder is switched on for users.

## Follow-up that PR 69 closes

**The orientation row has no orientation in its file.** `tests/decode_tier_tests.cpp:214`, "JPEG, orientation 6, Display P3". `QImageWriter` turns the pixels of a JPEG and writes no orientation tag:

```
written by QImageWriter with Rotate90 from 400x300: stored 300x400, transformation 0
```

With `const bool turned = false;` in `src/worker/main.cpp` all three rows still pass, although that decoder then reports the wrong size for every photo turned by 90 degrees. The author reported this too. PR 69 at `ca5ccdc` writes real EXIF data and tests all eight orientations (read, not run), and the coordinator asked to treat this as a follow-up, so it does not block here. The product code is right: see "Orientation" below.

## Not blocking

1. **`DecodeClient::start` from inside `raiseToFull` or `fits`** (`decode_client.cpp:189-195`). If such a handler starts a new session and then returns false, `probe()` calls `fail(Headroom)` before it checks `owns(candidate)`, and the *new* session's `failed` handler gets the error. The header promises "safe at any time, also from inside a handler". The controller does not do this today. Check `owns(candidate)` between the handler and `fail`.
2. **A decoder that repeats its Fit and then hangs** (`viewer_controller.cpp:1053`, ladder on only). The dropped second result stops the deadline, so the photo stays scaled and `imageFinal` stays false until the user steps away. Fix before part 2 lands: do not stop the deadline while a refinement is pending.
3. **`DecodeClient::cancel(released)` drops the callback when no process is live** (`decode_client.cpp:110-118`). `endRefinement` called from `exited` therefore never schedules the lookahead. Ladder on only.
4. **`refineWhenAdmitted`** (`viewer_controller.cpp:919`) reads `admittedBytes()` before it connects to `admissionAvailable`. If the last other job is released on another thread in between, nothing wakes it. From reading, not reproduced. Ladder on only.
5. **Handoff, "What it does", item 3:** the decoder does not accept `--tier full`; the PR's own test expects an error. `--tier preview` is missing from the list.
6. **"Nothing changes" has one small exception, an improvement:** a late baseline now compares the token of the picture on screen, not of the cache entry, so a photo too large for the cache is no longer decoded a second time.
7. **Checks whose removal the tier, client and cache tests do not notice** (removed together, no other program run): `final` in `decoded`, the size of a Full against the probe, the tier of a pending frame in `DisplayManager`, the tier passed in `currentImageRequested`, and the Preview tier of a RAW prefetch. My probes show the first two and the last work.
8. A Fit may come back with its sides swapped against its probe (same number of bytes). It stays inside the admitted buffer, so this is only a wrong picture from a broken decoder.
9. A line that is a JSON array is reported as another version, not as an invalid response.

10. **A Fit published again to the presentation** keeps its tier and source size by reading, but no test covers it, and `sourceSize` has no effect in `DisplayManager` yet.

## What I ran

**The PR's programs** (unmodified product code):

```
decode_tier_tests    first run  Totals: 50 passed, 0 failed    last run  Totals: 49 passed, 1 failed (B1)
decode_client_tests  Totals: 16 passed, 0 failed
cache_tests          Totals: 15 passed, 0 failed
late_baseline_tests  Totals: 6 passed, 0 failed
```

**Base against head, decoder and client, ladder off.** 111 generated files: JPEG, PNG and WebP with orientation 0 to 9; TIFF in four compressions with orientation 1 to 8; BMP, TGA, ICO, GIF, animated and multi-page files, CMYK, grey; RAW with orientation 1, 6 and 8; truncated, empty and wrong files. Size, pixels, colour text and error text are the same for all 111 (82 pictures, 29 errors). The eight JPEG-compressed TIFFs fail in both, so for TIFF only the other three compressions say anything about pixels.

**Orientation.** JPEGs with a real EXIF tag 1 to 8, Fit at 512 against Full scaled down: same source size and right orientation for all eight, mean difference 0.335 of 255 at most.

**Client against a scripted decoder**, 32 answers: protocol as text, 1.5 and 4294967297; negative, fractional and huge numbers; sizes that wrap in 32 bits; a false byte count; over 256 MiB; swapped sides, a huge stride, results larger than admitted; `decoded` before the probe or the reply; a second probe; half a line. Every answer that lies about size or bytes is refused before memory is mapped or copied, with two harmless exceptions that stay inside the admitted buffer: item 8, and a Fit larger than the photo it claims to come from.

**A new session started from inside each handler**, 13 cases: 11 pass, 2 fail (item 1).

**100 rounds each** of replacing before the probe, after admission and in `decoded`, crash, timeout, and garbage: no process, `QProcess` or lease left, and the number of handles is the same before and after (176, then 182), so no mapping is left either.

**Viewer, ladder off:** RAW open, step and return from the cache; RAW and JPEG prefetch; late baseline on both; RAW published again to the output; a second result dropped. All pass.

**Fencing:** 150 random steps back and forth over 8 photos, each in its own colour, with prefetch, cache and a file replaced on disk, ladder off and on. No picture under another file's name. The replaced file kept its colour and token, so this run could not show stale pixels of the same file.

**Mutations**, each relinked, then put back:

| Taken out | Result |
| --- | --- |
| Seven at once: `mayApply`, `final`, size of a Full, tier in `currentImageRequested`, tier of a pending frame, tier of a RAW prefetch, waiting for shared memory | **not noticed** by the tier, client and cache tests (one failure, the one of B1) |
| Orientation in the decoder | **not noticed** (see the follow-up) |
| Proof of the pixels on screen | caught |
| Deadline stopped when a session ends | caught |
| Leftover output cleared | caught |
| Bucket compared in the cache | caught |
| Unproven result leaves the cache | caught |
| `start` retires a live session (handoff) | caught |
| Protocol version (handoff) | caught |
| Tier floor of `DisplayManager` (handoff) | caught |

**Speed.** Not measured, see "Unverified".

**Scope.** The changed files match the grant and the lead's answers. The extra header `decode_ladder.hpp` is declared. No fixed sleeps beyond the marked ones. Nothing outside the tests switches the ladder on.

## Merging (`git merge-tree`)

- **Batch 6, `684df8c` (PR 58 `ace02e7` and PR 61 `ccd6997`):** `CMakeLists.txt`, keep both include lines. `src/worker/main.cpp`, take this PR's side, **then carry two lines into its new `main()`**: `diagnostics::Session` before the `QCoreApplication`, and `setLibraryPaths` right after it. Taking one side silently drops the crash report or the plugin protection. The revision answer must use `reply`, not `send`; without the version the viewer says that Glancelot must be installed again.
- **PR 55 (`claude/failed-open-clear`, `ffbca08`):** `CMakeLists.txt`, keep both. `decode_client.cpp`, keep the raise and the `owns` checks, with `memoryAllowance(request.priority)`. `viewer_controller.cpp`:
  - keep both groups of members, and reset `refinementPending` and `rereading` in `cancel`;
  - set `shownPath` in `show()`, and clear `rereading` in `decoded`;
  - the new switch over `DecodeFailure` needs `ProtocolMismatch` (its own text) and `InvalidTier`;
  - keep the `refine`, `scaled` and `refinementPending` branches ahead of that PR's `fail(...)` in `failed`, `timedOut`, `processError` and `exited`, or a failed Full clears a good Fit;
  - in `fits`, keep `DecodeLadder::allowance`.

  This is a conflict resolution in code, so it needs a reviewer.

## Unverified

**Speed with the ladder off.** Free memory was 2.4 GB when the machine was quiet, below the 3 GB the measurement needs, and a second attempt was given up to leave the machine to the batch 6 gate. The handoff has no comparison of base and head with the ladder off either.

Rename during a decode (by reading, it goes through `open()` and a new generation), and 100 rounds of a crash, hang or timeout before the probe. The full suite, `fs_watch_tests` and `format_tests` were not run here; the hosted jobs were green at this head. Linux, real camera files, hard disks and a real second display were not tested. The scaled picture's shift and everything in part 2 are reviewed separately.
