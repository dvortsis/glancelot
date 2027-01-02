# OPEN-FASTER handoff: NO-NEEDLESS-RESTART, OPEN-BEFORE-THUMBNAILS, GRID-KEEPS-LIST, DECODER-AHEAD

- **Branch:** `claude/open-faster`, a draft pull request with base `lead/integrate-24`. The tip is the head of the pull request.
- **Base:** `b00fbeb8b96931e3ff33b4dda50512256800ddf2` (the head of `lead/integrate-24`), nothing stacked in between.
- **Commits:** one for each packet, in this order, so DECODER-AHEAD can be taken out without the others: `bfe7487c`, `ae1ffbd6`, `ff9c0773`, and for DECODER-AHEAD `b57dfeb9` and the one after the first handoff. What the others share with DECODER-AHEAD is only a neighbouring line in `cmake/OpenFasterTests.cmake` and `docs/contracts/DECODE-TIER.md`.
- **State:** nothing has been compiled, run or measured yet. The runs are queued, see "Runs".

## What a person notices

| Packet | Before | Now |
| --- | --- | --- |
| NO-NEEDLESS-RESTART | A photo in a folder whose drive answers slowly was decoded, and when the watcher had looked at the folder, decoded again from the start | It is decoded once. Only if the file did change in between is it read again |
| OPEN-BEFORE-THUMBNAILS | Thumbnails went on starting beside the photo that was being opened | None starts until the photo is there. If photos are opened without a pause for two seconds, thumbnails come one at a time |
| GRID-KEEPS-LIST | From Grid to Both the tiles went away and the folder was listed again | The tiles stay |
| DECODER-AHEAD | A photo that wasn't read ahead (picked in the grid or the filmstrip, a jump, steps faster than the reading ahead) waited until a decoder process had started and loaded its codecs | The decoder is ready from the second photo on. Measured earlier (D1A, on another base): the first picture 33 to 90 ms sooner |

## How it works

**NO-NEEDLESS-RESTART.** `lateLook` keeps what the late first look saw of the file. The decoder says at its end which revision it read (volume, file number, times, size). If the two differ, the picture is never shown, and the photo is read again. A file that couldn't be read is read once more too, because it may have been replaced meanwhile. No change in the worker.

**OPEN-BEFORE-THUMBNAILS.** `ThumbnailService::pump()` starts nothing while the I/O scheduler has a foreground job (`photoGoesFirst()`). What runs is finished, because stopping it would throw work away. The decoder says `takes` before it reads a file for which its codec holds more than 16 MiB, and the viewer counts that in E1B's resource ledger until the worker is done or has ended. It isn't booked in the I/O scheduler, so it can't keep a photo waiting. The case of the row (67 megapixels, 8 seconds) was for the most part solved by D1B already: 16 MiB always stay free for small jobs, a refused photo waits for its place, and large thumbnails give way.

**GRID-KEEPS-LIST.** On the way from one view to the other the grid is hidden and shown again in one go. It now lets go of its rows only if it is still hidden a moment later. That it is hidden at all was found by reading. If `of_fault_grid` passes, the cause is another one, and this commit should go.

**DECODER-AHEAD.** The gain is still there to be had at this base, by reading: every first scaled decode starts a process of its own, and D1B and E1B changed what it may take, not how it starts. `src/app/decoder_ahead.hpp`, used by `DecodeClient::start()`. The rules are in `docs/contracts/DECODE-TIER.md`, "Decoder ahead". It isn't what D1A's experiment did: that kept one for each `DecodeClient`, this keeps one in the whole app.

## Security and lifetime of the waiting decoder (for the reviewer)

- **What it can reach:** the same as every decoder: the same program, started by the same user with the same rights and the same library paths. There is no sandbox today, and this adds none and removes none.
- **What it knows:** no file and no path until a photo is opened. It opens no photo while it waits. It has loaded the codecs that ship with the app, nothing else.
- **What it accepts:** one line from the viewer's own pipe, at most 128 KiB, with the arguments of a scaled decode and an absolute path. Everything else is an error and its end. It never serves a second photo, so a file that corrupts it can't touch the next one. The mode can't start another mode.
- **Handles:** its input, its output and the null device. It inherits what any decoder that starts at that moment inherits. The lock file isn't inherited (`O_CLOEXEC`, no inheritance on Windows).
- **Bound:** one for all windows, by a lock file in the settings folder that the system frees when its holder ends or crashes. If the file can't be made, none waits. The lock is kept until a waiting process that was ended has really gone.
- **When it ends:** when its photo is done, when the window is no longer the active one, after five minutes without a new photo, when memory is short, when the viewer closes (it is ended) and when the viewer crashes (its input ends, and so does it). One that hangs while it loads its codecs is ended with the window, or by the limit of 15 seconds once a photo has been given to it.
- **Limits of jobs and containers:** it counts like any process. If it can't start, photos open as before, and after three in a row that ended by themselves no more are started.
- **Safe mode:** none is started.

## Decisions taken

| Decision | Why, and what else was possible |
| --- | --- |
| The two revisions are compared when the decode ends | It needs no new message. Telling the worker to stop early would save time only for a file that really changed |
| A file without a provable identity (some network drives, FAT) is decoded again, as before | Otherwise a changed file could stay unnoticed |
| No thumbnail starts beside a photo, for at most two seconds | With a held arrow key there is always a photo being opened, and the thumbnails would never come |
| The codec's memory is counted after the worker has read the header, and a refusal doesn't stop it | Nobody knows the amount earlier, and the work has begun |
| The grid waits a moment in `ui/PhotoGrid.qml`, not in the model | Tests of the model rely on it letting go at once |
| Only the first scaled decode of an opened photo takes the waiting decoder | If it dies there, the photo is decoded in full by another one, which the viewer does already. Full detail and reading ahead aren't what a person waits for |
| The next one starts 100 ms after the pixels of a photo are there | Starting a process holds up the interface for a moment, and would delay the very photo that is to come sooner |
| Only the active window has one | The memory is used where somebody is working. The first photo after a switch of windows has one only if this window had shown a photo before |
| 32 MiB as its share of memory | An estimate. To be replaced by the measured value |
| `kDecodeProtocolVersion` is 6 | The arguments of the worker have a new form |

## Failure and cancellation cases in the tests

| Test program (CTest) | Cases |
| --- | --- |
| `needless_restart` | same file; edited since; another file with the same size and time; unreadable at first; unreadable |
| `late_baseline` | the renamed `lateBaselineDuringDecodeReadsAnotherRevisionAgain`: the old picture is never shown |
| `thumbnail_order` | the order; the bound; memory until made and until stopped; a worker that says too much or says it twice is stopped; what the real decoder says |
| `grid_keeps_list_ui` | Grid, Both, Grid, Both without a listing, a reset or a new tile; Preview still lets go of the rows |
| `decoder_ahead` | 8 wrong or missing requests; one for two windows; a window that isn't active; not enough memory; the waiting one dies with the photo |

`thumbnails`: `aLargePhotoGivesWay` is unchanged, but its thumbnail now looks at the header only after the bound of two seconds.

## Runs

Linux machine, at the tip that the log names.

| Run | Log | Expected |
| --- | --- | --- |
| Every test program that compiles a changed file or starts the decoder | `open-faster-<sha>-all.log` | green |
| The fixes taken back, one at a time (`OF_FAULT`), and as a control `needless_restart`, `late_baseline`, `thumbnail_order` and `decoder_ahead` from the same build without a fault | `open-faster-<sha>-faults.log` | each `of_fault_*` red, the four others green |
| Windows, plain and faults | the lead's plan | not started |

| Fault | Test that must fail |
| --- | --- |
| `restart`: the late look starts the decode anew | `aLateFirstLook`, "the same file" |
| `stale`, `stale2`, `stale3`: nobody compares | "edited since", "another file with the same size and time", `lateBaselineDuringDecodeReadsAnotherRevisionAgain` |
| `once`, `once2`: a refused file isn't read once more | "unreadable at first", "unreadable" |
| `first`, `forever`, `together`: no order, no bound, more than one beside a photo | `thePhotoGoesFirst`, `butNotForEver` (both) |
| `uncounted`, `trusting`, `silent` | `itsMemoryCounts`, `aWorkerThatCountsWrongIsStopped`, `theDecoderSaysWhatItTakes` |
| `grid`: lets go at once | `theGridKeepsItsRows` |
| `unused`, `unused2`, `each`, `idle`, `atonce` | `oneWaitsForAllWindowsAndServesOnePhoto`, `theNextPhotoUsesIt` |
| `greedy`, `loose`, `loose2`, `dead` | `noneWithoutMemory`, `theWorkerTakesOnlyAScaledPhoto` ("a whole photo", "no full path"), `theNextPhotoUsesIt` ("it dies") |

## To measure, on a quiet machine with a screen

1. **The waiting decoder's gain.** As D1A measured its first step ("A decoder started ahead of time" there). `tools/perf/replay.py` doesn't show it: it steps without a pause, so the waiting decoder hasn't loaded its codecs yet, and its way back comes from the cache. Builds of `ff9c0773` and of the tip, in turns, each with a folder of 12 JPEGs of 24 MP and the window active:
   `glancelot --perf-report <file> --no-resume <folder>/p01.jpg`, then pick every third photo in the filmstrip, one each two seconds, and close. None of them was read ahead or is in the cache.
   Compare the medians of `decode` without the first photo, for views of 2048 and 3840. If the gain is under about 20 ms, the packet isn't worth its process: take out both DECODER-AHEAD commits.
2. **Its memory.** One photo open, then on Linux `grep -E 'VmRSS|RssAnon|VmHWM' /proc/$(pgrep -f 'glancelot-decoder --ahead')/status`, on Windows `Get-Process glancelot-decoder | Select-Object Id,PrivateMemorySize64,WorkingSet64`. Put the private part into `kCountedBytes`.
3. **A 67 MP photo beside 60 thumbnails.** Builds of `bfe7487c` and `ae1ffbd6`, a folder with 60 JPEGs of 24 MP and one of 67 MP that sorts last. `glancelot --perf-report <file> --show-grid <folder>`, open the large one while the tiles are still coming, close. Compare its `decode` with the same photo alone in a folder. The row allows a quarter longer.

## Grant check

`git diff --name-only b00fbeb8..HEAD`. In the grant: `viewer_controller.*`, `thumbnail_service.*`, `decode_client.*`, the new `decoder_ahead.hpp`, `io_job_lease.hpp`, the tests, `cmake/OpenFasterTests.cmake` and its line in the root `CMakeLists.txt`. In the public headers only additions: `ThumbnailService::setPhotoFirstMs()` and `ViewerController::keepDecoderReady()`. Outside of it, or at its edge:

- `app/main.cpp`, one line: it switches the waiting decoder on. In the controller itself it would be on in every test that counts processes.
- `src/worker/main.cpp` also for OPEN-BEFORE-THUMBNAILS: only the worker knows what its codec holds.
- `ui/PhotoGrid.qml`, one call site.
- `tests/late_baseline_tests.cpp`, one test: it asked for the restart that this packet takes away.
- `docs/contracts/DECODE-TIER.md`: the rules above.

## Where it meets other open changes

Checked with `git merge-tree` on January 1, 2027.

- **PR 166 (CLOUD-FILES).** No photo may be downloaded because something looks ahead. "Online only" has to be asked in `startPrefetch()` and `startLookahead()` in `viewer_controller.cpp`, and for thumbnails in `ThumbnailService::pump()` before a job goes to a worker. The waiting decoder needs no question of its own: it gets a path only from `decode()`, for the photo that is being opened, after whatever `open()` has asked. Both sides raise `kDecodeProtocolVersion`: take a number above both. Conflicts also in `app/main.cpp`, `viewer_controller.cpp`, `src/worker/main.cpp` and `ui/PhotoGrid.qml`; part of them are with the base.
- PR 163 (D3): none in the files of this branch except the include line in `CMakeLists.txt`.
- PR 184 (grid-look): only the include line in `CMakeLists.txt`; `ui/PhotoGrid.qml` merges by itself.
- PR 183 (BUILD-ONCE): merges without a conflict.

## Unverified

- Everything until the runs are back, and every time in this document at this base.
- By reading only: a photo from the cache whose late first look differs; a real slow share; the end of the waiting decoder when the viewer crashes (the test closes its input instead); two real windows side by side (the test has two holders of the lock in one process).
- The ui-design-skills weren't applied: the change in `ui/PhotoGrid.qml` has nothing that is drawn.
- No text in the interface changed, so the translations are as they were.

## Open questions for the lead

None that holds up the review. The measurement under 1 decides whether DECODER-AHEAD stays.
