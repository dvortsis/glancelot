# OPEN-FASTER handoff: NO-NEEDLESS-RESTART, OPEN-BEFORE-THUMBNAILS, GRID-KEEPS-LIST, DECODER-AHEAD

- **Branch:** `claude/open-faster`, a draft pull request with base `lead/integrate-24`. The tip is the head of the pull request.
- **Base:** `b00fbeb8b96931e3ff33b4dda50512256800ddf2` (the head of `lead/integrate-24`), nothing stacked in between.
- **Commits:** one for each packet, in this order, so DECODER-AHEAD can be taken out without the others: `bfe7487c`, `ae1ffbd6`, `ff9c0773`, and for DECODER-AHEAD `b57dfeb9`, `9c62264e` and `abb4bef9`. After the review came `9b739d5e` (the opened photo isn't held open) and the measuring tool, `Task: OPEN-FASTER`. Both stay whatever happens to DECODER-AHEAD. What the others share with DECODER-AHEAD is only a neighbouring line in `cmake/OpenFasterTests.cmake` and `docs/contracts/DECODE-TIER.md`.
- **State:** the runs are queued, see "Runs". Nothing has been measured yet.

## What a person notices

| Packet | Before | Now |
| --- | --- | --- |
| NO-NEEDLESS-RESTART | A photo in a folder whose drive answers slowly was decoded, and when the watcher had looked at the folder, decoded again from the start | It is decoded once. Only if the file did change in between is it read again |
| OPEN-BEFORE-THUMBNAILS | Thumbnails went on starting beside the photo that was being opened | None starts until the photo is there. If photos are opened without a pause for two seconds, thumbnails come one at a time |
| GRID-KEEPS-LIST | From Grid to Both the tiles went away and the folder was listed again | The tiles stay |
| DECODER-AHEAD | A photo that wasn't read ahead (picked in the grid or the filmstrip, a jump, steps faster than the reading ahead) waited until a decoder process had started and loaded its codecs | The decoder is ready from the second photo on. Measured earlier (D1A, on another base): the first picture 33 to 90 ms sooner |

## After the review (`docs/verification/OPEN-FASTER-REVIEW.md`)

- **B1, the opened photo stayed locked.** `Navigator::open` checks that the photo can be read, and kept it open until the folder was listed. It now closes it at once; a photo that can't be read is refused as before. `main` has the short form of this fault too: there the photo can't be renamed or deleted on Windows while its folder is listed, and a decoder that starts meanwhile holds it until its photo is done. The test `listingLeavesTheOpenedPhotoFree` (`navigation`) holds the listing with a reader of sort keys, a hook that was there already, and renames and deletes the photo meanwhile. Only Windows can show the fault. The list of handles that the review names as the other way isn't built (the lead's decision).
- **N1, a waiting decoder that is dead when it is taken.** The same scaled request goes to a fresh decoder, once (`DecodeClient::replaceWaiting`). The loss is counted when the fresh one answers; if that one ends without an answer too, it was the file. Only a picture from a decoder that had waited sets the count back. Test: `aDeadOneIsReplaced`.
- **M1:** the measuring plan is new, see "To measure".
- **N2 and N3** wait until it is decided whether DECODER-AHEAD stays. N4 and N5: see the decisions below and "To measure".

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
| No thumbnail starts beside a photo, for at most two seconds. That includes its full detail, pinned photos and a comparison | With a held arrow key there is always a photo being opened, and the thumbnails would never come |
| The codec's memory is counted after the worker has read the header, and a refusal doesn't stop it | Nobody knows the amount earlier, and the work has begun |
| The grid waits a moment in `ui/PhotoGrid.qml`, not in the model | Tests of the model rely on it letting go at once |
| Only the first scaled decode of an opened photo takes the waiting decoder | If it dies there before its first answer, a fresh one gets the same request; later, the photo is decoded in full, which the viewer does already. Full detail and reading ahead aren't what a person waits for |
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
| `decoder_ahead` | 8 wrong or missing requests; one for two windows; a window that isn't active; not enough memory; the waiting one dies with the photo; it is dead when it is taken; three losses in a row, and a photo served in between |
| `navigation` | the opened photo is renamed and deleted while its folder is listed (Windows) |

`thumbnails`: `aLargePhotoGivesWay` is unchanged, but its thumbnail now looks at the header only after the bound of two seconds.

## Runs

| Run | Log | Expected |
| --- | --- | --- |
| Linux: this bundle's tests, `navigation`, `fs_watch`, `diagnostics`, `decode_client`, `decode_tier`, `thumbnails`, `perf_trace`, `path_writes`, and the app | `open-faster-<tip>-plain.log` | green |
| Linux: the fixes taken back, one at a time (`OF_FAULT`), and four programs of the same build without a fault | `open-faster-<tip>-faults.log` | 24 `of_fault_*` red, `needless_restart`, `late_baseline`, `thumbnail_order` and `decoder_ahead` green |
| Linux: the measurement | `of-speed-<tip>-speed.log` | the table |
| Windows: plain, the old `Navigator::open`, faults | the lead's plan | `plain` green, `before` red in `navigation`, `faults` as on Linux |
| Windows: the measurement, in two halves (build, then on the desktop) | the lead's plan | the table that decides |

| Fault | Test that must fail |
| --- | --- |
| `restart`: the late look starts the decode anew | `aLateFirstLook`, "the same file" |
| `stale`, `stale2`, `stale3`: nobody compares | "edited since", "another file with the same size and time", `lateBaselineDuringDecodeReadsAnotherRevisionAgain` |
| `once`, `once2`: a refused file isn't read once more | "unreadable at first", "unreadable" |
| `first`, `forever`, `together`: no order, no bound, more than one beside a photo | `thePhotoGoesFirst`, `butNotForEver` (both) |
| `uncounted`, `trusting`, `silent` | `itsMemoryCounts`, `aWorkerThatCountsWrongIsStopped`, `theDecoderSaysWhatItTakes` |
| `grid`: lets go at once | `theGridKeepsItsRows` |
| `unused`, `unused2`, `each`, `idle`, `atonce` | `oneWaitsForAllWindowsAndServesOnePhoto`, `theNextPhotoUsesIt` |
| `greedy`, `loose`, `loose2` | `noneWithoutMemory`, `theWorkerTakesOnlyAScaledPhoto` ("a whole photo", "no full path") |
| `dead`, `endless`, `strict`: no fresh one, losses not counted, never set back | `aDeadOneIsReplaced` |
| Windows only: the old `Navigator::open` | `navigation`, "the opened photo couldn't be renamed during the listing" |

## To measure, on a quiet machine

`tools/perf/first_picture.py` does all of it in one call and prints one table (`tools/perf/README.md`, "How soon an opened photo is there"). It builds this commit and the same commit without the three DECODER-AHEAD commits, and measures in turns: 5 rounds, each 16 photos in both builds, so 20 for each size and view. Between a picture and the next step it waits 1.5 seconds.

- **Time to the picture:** from the start of a photo's first `decode_queue` to the end of its first `decode` that made a picture, for 24 and 45 megapixels at views of 2048 and 3840. No photo was read ahead or cached.
- **Interface pause:** the longest one in the second after the picture.
- **First of all** it looks for a `glancelot-decoder --ahead`: one must wait in the build with the change and none in the other, or it stops. It reads the memory of that process there. That number goes into `kCountedBytes`, 32 MiB today.
- **67 megapixels:** the same time for such a photo alone and while 60 thumbnails are being made, in this build. The row allows 1.25 times.

**The lead's rule:** DECODER-AHEAD stays if on Windows the median gain is 20 ms or more and the longest pause doesn't grow by more than 4 ms. Otherwise its three commits go: `b57dfeb9`, `9c62264e`, `abb4bef9`. Linux has no screen in that run, so its pauses say little.

## Grant check

`git diff --name-only b00fbeb8..HEAD`. In the grant: `viewer_controller.*`, `thumbnail_service.*`, `decode_client.*`, the new `decoder_ahead.hpp`, `io_job_lease.hpp`, the tests, `cmake/OpenFasterTests.cmake` and its line in the root `CMakeLists.txt`. In the public headers only additions: `ThumbnailService::setPhotoFirstMs()` and `ViewerController::keepDecoderReady()`. Outside of it, or at its edge:

- `src/core/navigation.cpp`: the lead's word after the review.
- `src/app/perf_replay.hpp`, `tools/perf/*` and the place of one include in `app/main.cpp`: the measurement. The driver does nothing without its environment variable.
- `app/main.cpp`, one line: it switches the waiting decoder on. In the controller itself it would be on in every test that counts processes.
- `src/worker/main.cpp` also for OPEN-BEFORE-THUMBNAILS: only the worker knows what its codec holds.
- `ui/PhotoGrid.qml`, one call site.
- `tests/late_baseline_tests.cpp`, one test: it asked for the restart that this packet takes away.
- `docs/contracts/DECODE-TIER.md`: the rules above.

## Where it meets other open changes

Checked with `git merge-tree` on January 1, 2027.

- **PR 166 (CLOUD-FILES).** No photo may be downloaded because something looks ahead. "Online only" has to be asked in `startPrefetch()` and `startLookahead()` in `viewer_controller.cpp`, and for thumbnails in `ThumbnailService::pump()` before a job goes to a worker. The waiting decoder needs no question of its own: it gets a path only from `decode()`, for the photo that is being opened, after whatever `open()` has asked. Both sides raise `kDecodeProtocolVersion`: take a number above both. It also changes the check in `Navigator::open`: keep its question about photos that are only online, and close the file at once, as both sides do. Conflicts also in `app/main.cpp`, `viewer_controller.cpp`, `src/worker/main.cpp` and `ui/PhotoGrid.qml`; part of them are with the base.
- PR 163 (D3): none in the files of this branch except the include line in `CMakeLists.txt`.
- PR 184 (grid-look): only the include line in `CMakeLists.txt`; `ui/PhotoGrid.qml` merges by itself.
- PR 183 (BUILD-ONCE): merges without a conflict.

## Unverified

- Everything until the runs are back, and every time in this document at this base.
- By reading only: a photo from the cache whose late first look differs; a real slow share; the end of the waiting decoder when the viewer crashes (the test closes its input instead); two real windows side by side (the test has two holders of the lock in one process).
- The ui-design-skills weren't applied: the change in `ui/PhotoGrid.qml` has nothing that is drawn.
- No text in the interface changed, so the translations are as they were.

## Open questions for the lead

None that holds up the review. The measurement on Windows decides whether DECODER-AHEAD stays.
