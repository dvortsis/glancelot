# ANIMATION-STREAM review

**Verdict: CHANGES REQUIRED**

- **PR:** [dvortsis/glancelot#118](https://github.com/dvortsis/glancelot/pull/118)
- **Reviewed:** `git diff 3826c8ee2ff0b6470a05732ff9abd172086a8499 f750ca2fc0d2af913a4e55b39990b80ce7e39b5d`. The merge base is `3826c8ee`, and the merge commit `63bfeb67` has no conflict resolution of its own.
- **Reviewer:** fresh context, implemented nothing here. Windows 11, Qt 6.8.3, MSVC 2022, Release, 32 GB of memory.

Playback itself is right: every picture comes in order under its own number, the first one after about 35 ms, and nothing is read again for an animation that fits. Four things have to change first. Findings 1 to 3 break a promise of the packet or a rule of the project. Finding 4 needs a fix or a decision of the lead.

The review brief also asked about shared memory, slots and the decoder process. This packet has none of them: a worker thread of the viewer reads the pictures with `QImageReader`. The queue row D1B covers the move into the worker process. Those checks don't apply here.

## Findings that need a change

### 1. High: every window gets 512 MB, not one animation at a time

`src/app/animation_stream.hpp:269` (`chooseWhole`) and `:477` (`s_whole`)

The token is a static variable, so it holds within one process. Each window is a process of its own (`docs/contracts/CAPABILITY.md`, `docs/contracts/RESOURCE-LEDGER.md`), and `app/main.cpp` makes one `ViewerController` with one `AnimationController`. So nobody ever competes for the token in the program.

The same 64 pictures of 1920 x 1080, opened in two processes as two windows do:

```text
1 windows: private 510 MB, peak 519 MB, cpu 1%, reads 64
1 windows: private 510 MB, peak 519 MB, cpu 1%, reads 64
```

That is 1020 MB together. The handoff promises at most 768 MB, and each further window adds 512 MB. The check for 2 GB of free memory only looks at the moment of opening. `oneAnimationGetsMore` passes because it puts two controllers into one process, which the program never does.

**Fix:** a token between processes that the system gives back when a process ends or crashes, with a test that uses two processes. Or the lead accepts 512 MB per window; then the token goes, and the handoff and the comments say so.

### 2. Medium: a small file with very many tiny pictures keeps a core busy and makes the interface stutter

`src/app/animation_stream.hpp:266` (`room`), `:279` (`allFit`), `:282` (`ahead`), `:292` (`enoughAhead`), `:448` (the loop over all pictures)

The limit counts bytes of pixels only. A picture of 1 x 1 has 4 bytes, so 67 million of them fit, and `ahead()` has no upper limit once the number is known. After each picture the worker goes through all that are kept, with the mutex held. `state()` and `focus()` do the same on the interface thread. The work grows with the square of the number.

A GIF of 2.5 MB with 100,000 pictures of 1 x 1:

```text
t 4:  shown 247 of 100000,  reads 9418,  GUI gap 28 ms, cpu 102%
t 29: shown 1408 of 100000, reads 24995, GUI gap 62 ms, cpu 100%
t 54: shown 2480 of 100000, reads 33666, GUI gap 83 ms, cpu 99%
pause 0 ms; next 18 ms; clear 0 ms
```

The gap still grew when the run ended. With the old controller, a file with 300,000 such pictures gave gaps of 9 to 10 ms and 4 to 5% CPU. Memory isn't the problem at this speed: it was 12 MB, though that is about 70 times what the limit counts.

The same function adds the delays in an `int` (`:293`). Kept pictures with the longest delays overflow it: 129 of a WebP file or about 3,300 of a GIF. That is undefined behaviour from the contents of a file. I found this by reading and saw no visible effect.

**Fix:** a limit on the number of kept pictures, or a fixed cost for each one, and an end to `enoughAhead` as soon as 250 ms are reached. That also removes the overflow. Add a test with many tiny pictures that checks the number kept.

### 3. Medium: one stalled read holds up every later animation, and the end of the controller

`src/app/animation_controller.cpp:206` (destructor) and `:28`, `:49` (one thread)

`m_stop` ends a read only when the system returns from it. A share that has gone away can take far longer. With a read that takes 6 seconds, simulated through the test hook:

```text
destroying the controller while a read takes 6000 ms: GUI blocked 6002 ms
load call 0 ms, other animation shown after 6000 ms
```

So after a stalled file on a share, a local animation doesn't start either. The old code used the global pool, where another thread was free. The destructor has no time limit, while the other services give up after 1 to 5 seconds. The reason is written in `viewer_controller.cpp`, at the end of `~Private`: "a stalled thread can be abandoned rather than freezing window close". In the program the window is already gone by then, but its process and its window slot stay until the read returns. The old code also waited at the end of the process, but after the slot was free.

**Fix:** as in the other services: jobs that own what they use, a wait of about a second, then leave the thread behind. A new file gets a new thread if the old one doesn't come back.

### 4. Medium: an animation that doesn't fit is decoded for ever, also when nobody sees it

`src/app/animation_controller.cpp:142` (`showNext`)

100 dense pictures of 1920 x 1080, steady state:

```text
new: cpu 99%, reads 214, 451, 676, 902 (every 5 s)
old: cpu 0 to 2%
```

That is the accepted price while the animation is watched. But nothing pauses it when the window is minimised or covered, or when the grid is shown: `ui/Main.qml` only hides the bar. `docs/PERFORMANCE-STRATEGY.md` asks to suspend unnecessary timers of hidden windows and for near-idle behaviour there. Before this packet the cost was a timer; now it is a whole core and reading the file again and again. I found the missing pause by reading, not in a real window.

**Fix:** stop asking for pictures while the canvas isn't visible. If that needs `Main.qml` or `viewer_controller.cpp`, which aren't granted, the lead decides whether it is a follow-up with its own row.

## Smaller findings

**5. Low: five changes that break the code don't fail any test.** Each was built and passed all 56 tests, twice.

| Change | What isn't tested |
| --- | --- |
| `enoughAhead` always true | That playback waits for 250 ms of pictures. `slowReaderIsWaitedFor` looks at once, before the first picture's time is over |
| `chooseWhole` keeps the token when the animation turns out too large | That others get it then |
| `Identity` compares the size only | The time. The new file in `fileCanBeReplaced` has another size, although the comment there names both |
| `readData` never sets `m_failed` | That a read error in the middle isn't taken for the end of the file, which would shorten the animation |
| `readData` ignores `m_stop` | That a read ends early when another photo is opened |

**6. Low: `readsAgainOnlyWhatDoesNotFit` waits for exactly 20 pictures** (`tests/animation_stream_tests.cpp:380`). Pictures come every 10 ms and the test looks every 10 ms, so a poll that sees two of them misses 20 and fails after 20 seconds. It didn't happen in 24 repeats, 12 of them under load. Use `>= 20`.

**7. Low: the handoff should name the real upper limit.** Three pictures are always kept, however large. Eight pictures of 8000 x 8000 took 1226 MB at the peak and 493 MB in steady state, with the reader's own copies. The decision is sound; only the figure is missing.

**8. Note:** the first picture stays for 260 to 320 ms with large files, because playback waits for 250 ms of pictures. That is one longer picture per opening, not per loop.

## What was checked and is right

- **Counting:** `GifPictureCount` only moves forward, checks its bounds before each byte and ends at the end of the file. Sizes and distances are 64-bit. The reader's limit for one picture applies.
- **Stale results:** the serial number, not the generation, decides, and all of it runs on the interface thread. The worker holds a shared pointer, and pictures are freed on the worker. After `clear()`: 3 MB, no growth in handles over 60 steps beyond the first 8, and the file could be renamed.
- **Token within a process:** given back in `cancel()` and in the destructor, so also after errors.
- **Loop count:** the one in the file is ignored, as before.
- **Callers:** only `loadMetadata`, `cancel` and QML use the controller. Nobody but tests uses `loaded`. Thumbnails and still pictures use other code, which isn't changed.

## Measurements

302 pictures shown, about 16 ms each, performance cores, two runs each. Dense files of 1920 x 1080. "Late" is a gap of more than 25 ms.

| Pictures | | First picture | Peak memory | Rate, first loop | Rate, later loops | Late, later loops |
| --- | --- | --- | --- | --- | --- | --- |
| 64 | Before | 1152 to 1318 ms | 519 MB | 61 | 53 to 61 | 0 to 3 |
| | After | 31 to 34 ms | 519 MB | 46 to 50 | 62 to 63 | 0 |
| 40 | Before | 807 to 811 ms | 328 MB | 61 | 52 to 61 | 0 to 4 |
| | After | 30 to 31 ms | 328 MB | 43 to 45 | 62 to 63 | 0 |
| 100 | Before | 1160 to 1468 ms | 518 MB | 61 | 60 to 61 | 0 |
| | After | 33 to 35 ms | 155 to 162 MB | 39 to 49 | 30 to 51 | 0 to 64 |

- **After the first loop nothing is decoded** for 64 and 40 pictures: 0 reads in each later loop. The claim holds, and so does the accepted cost in the first loop.
- **100 pictures are better than before.** The old controller keeps the pace but stands still at picture 64 for the last 36 of each loop, while the counter goes on. The new one shows all 100 in order, at 35 and 50 per second overall.
- **Two animations in one process** peaked at 781 MB, which fits 768 MB and the readers' own copies.
- **Stepping** through two large files, 60 steps of 80 ms: 28 MB at the peak. 12 steps of 900 ms: 281 MB.

## Tests that were run

```text
animation_stream_tests   Totals: 56 passed, 0 failed, 0 skipped, 0 blacklisted, 26503ms
animation_tests          Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 1458ms
gif_clear_pixels_tests   Totals: 113 passed, 0 failed, 0 skipped, 0 blacklisted, 7141ms
animation_stream_tests, with 8 busy processes beside it
                         Totals: 56 passed, 0 failed, 0 skipped, 0 blacklisted, 38419ms
```

Two of my own changes failed as they should: the token is never given back (`oneAnimationGetsMore`), and one picture more is kept than allowed (`playsEveryPicture`, `readsAgainOnlyWhatDoesNotFit`). There are no fixed sleeps. The one wait of 500 ms checks that nothing changes, and says so.

## Not verified

- **Linux:** not built or run here. Please look at these there:
  - `sysconf(_SC_PHYS_PAGES)` gives the memory of the machine, not the limit of a container, and free memory is passed as not known. A small container on a large machine gets the full 256 and 512 MB.
  - `fileCanBeReplaced`, `endsWhileReading` and `oneAnimationGetsMore`.
  - The number of open file handles after many files.
- A real network share. The stalled read was simulated.
- A real window: minimised, covered, or with the grid shown.
- The other test programs that the handoff names, and the full suite.
- WebP and TIFF speed and memory with large pictures. Only their tests ran.
