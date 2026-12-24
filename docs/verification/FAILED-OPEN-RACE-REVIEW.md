# FAILED-OPEN-RACE review

**Verdict: CHANGES REQUIRED**

| | |
| --- | --- |
| PR | 84, `claude/failed-open-race` |
| Reviewed head | `0a04d830ca5447488c00631fd754f241432e6004` |
| Base | `ae63f0558cf7a29762f4fbb64b61e964b8cfbe45`; it also merges cleanly with `main` at `03906e63a3ed10be4b44ec7eb5c38afbd370fcf1` |
| Compared for question 5 | PR 69 at `bf46dc5022fc74ddda08d82e3afa438abb565acf` |
| Reviewer | A fresh session that implemented none of this |

The approach works: the ordinary race is gone, without a message, a wrong photo or a crash. One case still ends in a needless error, later than before. Three protections have no working test.

"Lines" are those of the reviewed head. Probes and mutations ran in one review build of that head: each mutation is a switch, all off by default. The author's own tests also ran in an unchanged build.

## Blocking

### 1. The wait is for every stopped decoder, not for the memory

`src/app/viewer_controller.cpp:685` goes on only at `endingDecoders==0`. If a small stopped decoder hangs, as on a drive that is gone, a large photo keeps waiting although the memory it needs is free. After 5 s it is refused with "There isn't enough free memory".

Probe: the decoder of a small photo never ends. A 48 MP photo is opened twice, and its first decoder ends.

```
                          bytes still held   message          photo opened after
this PR                   3072               memory error     7115 ms
as on main (mutation 7)   3072               memory error     2277 ms
```

As long as the small one hangs, this happens at each large photo that meets the race.

The same missing check delays a true message. A thumbnail holds the memory, the photo is 67 MP, and a hanging small decoder has nothing to do with it: the message comes after 5153 ms.

**Fix:** use the size that was refused. Wait only if the photo fits once the stopped decoders have given back their shares, and go on as soon as it fits, whichever of them ended. Don't simply try again at every end: the refused decoder ends as well, so that starts one decoder after another (mutation 5). Add a test with a small decoder that hangs.

### 2. Nothing tests that a stopped prefetch is waited for

`src/app/viewer_controller.cpp:692`. The handoff says "prefetching ones included". With a plain `prefetchClient.cancel()` there, the whole file passes, 91 of 91. In a probe the next photo was then refused at once, with the message. The shipped code waited and opened it.

**Fix:** a test in which a large prefetch is stopped by opening a large photo, with the end held back.

### 3. Nothing tests that the 5 s stop when the wait ends well

`src/app/viewer_controller.cpp:685`, `endingWait.stop()`. Without it the whole file passes, 91 of 91. In the probes, the photo that had opened was then replaced by the memory error when the 5 s ran out. The same happened to a photo that was only being checked again.

**Fix:** after "it ends", check that the limit no longer runs. Set the timer off by hand, or look at it as `eachRefusedPhotoStartsItsOwnRetries` does, so that nothing has to wait 5 s.

### 4. Nothing tests that the refused decoder is stopped

`src/app/viewer_controller.cpp:1013`, `retire(decodeClient)`. Without it the whole file passes, 91 of 91. The next start then overwrites the pointer to a decoder that is still running, and nobody stops it. The probe run ended with `QProcess: Destroyed while process (...) is still running`.

**Fix:** check in the new test that the second process has ended before the third one starts.

## Fix in the same round

**5. The 5 s after a change of photo are tested only by luck.** `src/app/viewer_controller.cpp:702`, `endingWait.stop()` in `cancel()`. Without it `aPhotoWaitsForTheDecoderBeforeIt` passes. In the full file another case, `aRealShortageIsToldAndEndsByItself(open)`, fails, because the timer happens to run out there. In probes, the error took the place of another photo, an empty folder and a new tab. The "another photo" row should check it itself.

## Not blocking

- **After a hang the photo doesn't open at once.** When the process ended at last, the photo opened 12.3 s later, at the next retry (the pace of PR 55 goes up to 15 s). The end could trigger that retry.
- **"Close other programs" is not quite true** when the app's own decoder hangs. It is still clear, and the photo does open by itself.
- **`fresh` in the resumed decode, and clearing `afterEnding` in `cancel()`,** can each be broken without a test failing. No probe showed harm: `decode()` checks the photo again.
- **The other memory check has a similar gap,** by reading. A decoder on its way out also lowers what Windows reports as free, and a refusal by `fits` (`Headroom`) doesn't wait. This matters only on a PC that is nearly full.
- **The largest photos and thumbnails.** Two running thumbnails can still take 512 KiB of the freed share, so a photo above about 66.98 MP can be refused. This is known and has its own row, OPEN-BEFORE-THUMBNAILS.

## The questions of the brief

**1. The wait.** Only the viewer's own stopped decoders start it, but whether the photo would fit is not checked (finding 1). Another photo, a folder, a new tab and closing the viewer end it, and no old photo opened in the 6.5 s after. If the 5 s run out, the message comes once (after 5004 ms). Over 20 s of retries, never more than one process was alive beside the held one. 5 s is a sensible limit: an ordinary end takes milliseconds. "Opening ..." shows from the start.

**2. Who gets the share.** The opened photo. No prefetch starts while it loads, and one that starts during a quiet check is stopped when the check goes on. A lost wake-up is not possible: the share is given back, and the refusal is handled, on the same thread, and the notice comes after the share is back. No double start was seen.

**3. Memory.** By reading, `Retirement::disposed` and the shared lease give each share back once. In the probes nothing was left after 40 rounds of decoders that were killed, crashed or ended while being stopped, and 5 failed starts. The most held at once was 256 MiB, in 80 fast steps between photos of 48 and 67 MP.

**4. The test.** It holds the first decoder's end back, so it meets the race every time. With the new condition off, which is what `main` does, all 3 rows fail. The better failure text is correct.

**5. PR 69.** What it has to do when it takes this in:
- `viewer_controller.cpp` conflicts.
- It stops `decodeClient`, `fullClient` and `heldClient` with `cancel()` in many places. All must go through `retire()`, or they are not counted and the error is back.
- `afterEnding` holds one decode and must also carry its `step`.
- While a quiet check waits, no decoder is active and `loading` is false. Its `idle()` would then start a held photo, so a waiting decode must count as busy.
- Its own answers to a refusal (`refineWhenAdmitted()`, the pinned photo) must come first for a refinement.
- When the 5 s run out, `fail()` would take away a Fit that is on screen. A refinement needs `endRefinement()`.

None of this needs a change here, but finding 1 is easier to fix before there are four clients.

**6. Mutations**

| | Change | Packet's tests | Effect in a probe |
| --- | --- | --- | --- |
| 1 | a stopped prefetch isn't counted | pass, 91 of 91 | needless error |
| 2 | `cancel()` leaves the 5 s running | new test passes; full file 1 failure | error over another photo |
| 3 | a finished wait leaves the 5 s running | pass, 91 of 91 | error over the opened photo |
| 4 | `cancel()` keeps the waiting decode | pass (targeted) | none seen |
| 5 | go on at any end | 2 failures | not run |
| 6 | wait even without a stopped decoder | 1 failure | not run |
| 7 | never wait (as `main`) | 3 failures | needless error |
| 8 | the refused decoder isn't stopped | pass, 91 of 91 | process left running |
| 9 | no limit of 5 s | 1 failure | not run |
| 10 | no retry after the 5 s | 1 failure | not run |
| 11 | `fresh` turned round | pass (targeted) | none seen |

"Targeted" is five of the file's tests: the new one, the two for the largest photo, prefetching, and the real shortage.

## Output

Unchanged build, Windows, offscreen, on the performance cores:

```
failed_open_ui_tests   Totals: 91 passed, 0 failed, 0 skipped, 0 blacklisted, 193162ms
decode_client_tests    Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 1555ms
io_scheduler_tests     Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 173ms
aPhotoWaitsForTheDecoderBeforeIt + largePhotosOpenReloadAndFollowEachOther,
  8 runs beside 16 busy processes: 8 passed, 0 failed each time, 44 to 62 s
```

Finding 1, this PR and then mutation 7:

```
probeSmallOneHangsLargeOneEnds() bytes held 300 ms after the large one ended 3072
probeSmallOneHangsLargeOneEnds() opened after ms 7115
   Actual   (a.told.join("|")): "open-failed: There isn't enough free memory to open this photo. ..."
   Expected (QString())       : ""

probeSmallOneHangsLargeOneEnds() bytes held 300 ms after the large one ended 3072
probeSmallOneHangsLargeOneEnds() opened after ms 2277
   Actual   (a.told.join("|")): "open-failed: There isn't enough free memory to open this photo. ..."
```

**Rules.** No fixed sleep was added. The new cases add about 9 s, most of it the real 5 s. Only `viewer_controller.cpp`, `failed_open_ui_tests.cpp` and the handoff changed. The first two are granted according to the handoff; the queue on `main` had no row for this packet when I looked. The hosted checks are green on this head, `linux-viewer` included.

## Unverified

- That the failures on hosted Linux were this race. The handoff says so too.
- A real drive that hangs. The probes only hold back the notice that a process has ended.
- `main` itself was not built. Mutation 7 turns the new condition off instead.
- `fs_watch`, `late_baseline` and `cache` were not run here. The hosted `viewer` job ran the suite.
