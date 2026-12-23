# FAILED-OPEN-CLEAR review, round 3

**Verdict: APPROVED** at `22cfb8980476a83f92a447df6ac064495737762c`, see "Confirmation" at the end. The review below is of `58d84b7`, where the verdict was CHANGES REQUIRED (tests only; the shipped code needed no change).

| | |
| --- | --- |
| PR | 55, `claude/failed-open-clear` |
| Reviewed head | `58d84b7b2f995257ae5e79318afb51c015e0308c` |
| Fix diff | from `7311f1b208a4ea03d728a29af3c2f7ea71693afd`, first-parent commits only |
| Merge of `main` | `37895fd`. Its tree differs from a plain `git merge-tree` only in the three conflict-marker lines of `CMakeLists.txt`; both sides' lines are kept |
| Round 2 | `FAILED-OPEN-CLEAR-REVIEW-R2.md` |
| Reviewer | A fresh session that implemented none of this |

All three blocking findings of round 2 are fixed. I found no wrong photo or message, no hang and no crash that this PR causes. Three protections of the new memory rule have no working test. An edit that breaks one of them passes the whole suite of this packet, and the review probes show that the behaviour really changes.

## Blocking

### 1. Nothing tests that prefetching keeps the smaller allowance

`src/app/viewer_controller.cpp:698`, `startPrefetch`. The rule says that only the opened photo may use the larger allowance. That depends on one word here, `JobPriority::Prefetch`. `theProbeAsksForItsOwnPriority` tests `DecodeClient` with a request that the test builds itself, so it doesn't see this line.

With `JobPriority::Foreground` in its place:

```
failed_open_ui   85 passed, 0 failed
decode_client    18 passed, 0 failed
cache            crossFolderLookaheadPrefetch, lookaheadCancellationOnReversal: passed
fs_watch         prefetchWorkerSupersededOrTimedOut, lookaheadDiscoveryKeepsOnlyLatestPendingRequest: passed
```

A review probe set 200 MiB free on a 16 GiB PC, with a neighbour of 4000x3000:

```
shipped code   prefetches 1, cache bytes 9216       (refused, right)
with the edit  prefetches 1, cache bytes 48009216   (prefetched anyway)
```

**Fix:** a controller test like that one, with a second row where memory is ample and the neighbour is prefetched.

### 2. Nothing tests that a refused open waits for a visible window

`src/app/viewer_controller.cpp:811`, `reloadTold=true` in the memory branch of `fail()`. `retriesSlowDownAndOnlyRunForAVisibleWindow` covers only a photo that changed on disk. The retry after a refused *open* is new in this round.

Without that assignment the packet's suite passes, 85 of 85. In a review probe the hidden window then read the large photo twice in 9 seconds. The shipped code read it 0 times, hidden or minimised.

**Fix:** the same check after a refused open.

### 3. Nothing tests that each refused photo starts at the 2-second pace

`src/app/viewer_controller.cpp:806`, `if(!again)reloadTries=0;`. Without it the suite passes, 85 of 85. A photo refused after another one that had been retried a few times then opened by itself after 15.3 s, instead of 2.4 s.

**Fix:** one more step in an existing case.

## Fix in the same round

### 4. A memory case that runs alone doesn't use its figures

`tests/failed_open_ui_tests.cpp`. Several cases set `MemoryScope memory(...)` before `PHOTO_WINDOW` or `FIXTURE_WINDOW`. The first use of a shared window creates it, and `Shared::reset()` then clears `testMemory`. So a case that runs first uses the PC's own memory. In the full run another case has already created the window, so the full run is right.

```
the "opened photo" part of the rule removed, 48 MP row:
  run alone                                    passed   (should fail)
  after failsWhileTheBarsAreHidden             failed   (right)
shipped behaviour (review build, all switches off):
  theLargestPhotoNeedsExactlyTheWholeAllowance, run alone   failed
```

**Fix:** set the figures after the window, or don't clear them while the window is being created.

## Not blocking

- **The retry uses the larger allowance.** `rereadShown()` and the late-baseline check go through `decode()`, which always asks as the opened photo. That is right, because it is the same photo, and with the smaller allowance a refused photo could not open. The brief lists "retry" as background work, so the lead should know.
- **A photo of the largest size among many thumbnails.** With 60 thumbnails of 8192x8192 JPEGs being made, such a photo was refused at once, told twice, and opened by itself after about 8.2 s, not the 2 s the handoff names. The advice to close other programs is not true in this case. By calculation this concerns only photos above about 66.98 megapixels, because two running thumbnails take 512 KiB of the 256 MiB. Before this PR such a photo stayed refused. The fix belongs in `io_scheduler.cpp`.
- **Two decodes at once can use more than the rule allows,** by reading. A thumbnail process works on the source photo, but the scheduler counts only up to 256 KiB for it, and the rule doesn't count it at all. A cancelled decoder also lives for a moment longer; the scheduler keeps its bytes reserved until then. This doesn't block: at most two thumbnail processes run, their accounting is older than this PR, and `PERFORMANCE-STRATEGY.md` names it as open. A prefetch never runs beside the opened photo's decode.
- **An empty file can be called "not a photo" for a moment** when stepping every 350 ms. This is decision 7 in the handoff. It says the text then corrects itself, and `bothViewKeepsItsError` waits for that; the probe didn't.
- `RESOURCE-LEDGER.md`, "Foreground headroom", still says that 1 GiB fits the largest decode "as it does today". The opened photo may now have 1.25 GiB.
- The message's "loading" condition compares the file (`ui/Main.qml:100`). Removing that comparison is not caught. By reading, the message could then stay for the 120 ms before the next photo starts to open.
- When the window grows and the text no longer needs scrolling, the focus stays on the message. Tab leaves it, in both views.

## Not from this PR

**In the Both view, opening a photo in a folder that was visited before can show the folder's first photo.** Steps: Both view, keyboard in the grid, open `p2.png`, go to another folder, open `p2.png` again. The app ends on `p1.png`, in 3 of 3 repeats. The result is the same with `main`'s `ui` folder and this PR's C++. The grid model is unchanged from `main`, and nothing in the controller's diff touches a successful open. So, by reading, this PR is not the cause. `main` itself was not built. It needs its own task.

```
round 0: on p2.png, cursor p2.png, follows 1, focus photoGridView
round 1: on p1.png, cursor p1.png, follows 1, focus photoGridView
```

## Round 2 findings

| Finding | State |
| --- | --- |
| 1 the message over another item | Closed. Folder, other file and empty panel: hidden. It came back with its photo, without opening it again |
| 2 large photos after a save | Closed. 48, 60 and 67 MP open, reload and follow each other |
| 3 keyboard in the Both view | Closed, at 540x360 and 200% too |
| 4 six untested protections | Closed. I read their tests, and did not repeat those six changes |
| Notes: focus, scroll position, name and role, `reloadCanPass` | Closed |

## What was checked and holds

**Arithmetic.** `needed = 4 x photo + picture on screen`, against `min(1.25 GiB, max(40% of free, min(25% of total, 50% of commit)))`. The largest photo after another one needs exactly 1.25 GiB. With no memory or no commit left, the limits follow the rule. Unknown figures leave only the cap. With ample free memory and little commit, the 40% share still counts, as the lead's formula says.

**Fast steps through eight large photos** (real decoder, figures of a busy PC), 60, 250, 500 and 900 ms apart, 48 and 67 MP: 0 refusals. The last photo was there at most 0.8 s after the last step.

**After a refused open** (fixture decoder):

| Then | Result |
| --- | --- |
| Hidden 9 s, minimised 4.5 s | 0 reads; opened after the window was shown and memory was free |
| New tab, another photo | No read of the old file in 9 s; it opened when its tab came back |
| File deleted | The next photo, no error left |
| File replaced by a small one | It opened |
| Four times to the next photo and back | The right photo or error each time, and no read afterwards |
| The retry fails for another reason | The text changes, and there are no more reads |
| A folder without photos | No more reads |
| Grid cursor on a folder when it opens | The panel still shows the folder, and the cursor stays |

**Focus** from the message at 540x360 and 200%, in both views: Right, Grid view, change of view, larger window, smaller text, the file readable again, and a change of folder. The focus was always on something visible, and Tab went on from there.

**Both view while 120 files arrive and one goes** in a folder of 603 (incremental listing): the message didn't blink and never stood over another file.

**Fast steps through 12 bad and 4 good files**, three times there and back, at 0, 30, 120 and 350 ms, looked at about every millisecond: no error under another name, no old picture under an error. Only the wording named above differed.

**A folder that goes away and comes back:** the picture stays with "This file is no longer there", and the photo is readable again by itself.

**A failed open while a folder of 4,000 files is listed, then a step:** the right photo in the photo view. In the Both view the fault named under "Not from this PR" appears, with good files too.

**The button.** The changed-photo message and the error panel have no button, so there is none to reach.

**Batch 6.** The decoder's new error texts still match the reasons the viewer looks for. The logs add nothing to the files changed here. The build used its own TIFF plugin, with both source archives from the shared cache.

**`notEnoughMemory`.** The old case held a *foreground* job against a small photo. The new `theLargestPhotoWaitsForAThumbnail` holds a thumbnail against the largest photo, and also checks that it opens later. That is stronger. A refusal caused by another foreground job is no longer tested in the window; it takes the same path in the code.

## Test runs

Windows, offscreen, on performance cores, unmodified head:

```
failed_open_ui   85 passed, 0 failed, 0 skipped, 210207 ms
decode_client    18 passed, 0 failed, 0 skipped
```

Hosted CI on the head when this was written: `core`, `guard`, `fuzz-smoke` and `linux-viewer` passed. The Windows `viewer` job had not finished.

## Mutations

One change each unless noted. Most window tests ran after another case in the same shared window, with the switch for the C++ changes built in and off for the probes.

| Change | Result |
| --- | --- |
| Prefetch asks as the opened photo | **survived**, blocking 1 |
| A refused open doesn't wait for a visible window | **survived**, blocking 2 |
| The pace isn't reset for a new refusal | **survived**, blocking 3 |
| Cap of 1 GiB for the opened photo | caught, 60 and 67 MP |
| The commit limit is ignored | caught, 3 rows |
| Prefetch gets the opened photo's room in the formula | caught, 4 rows |
| The picture on screen isn't counted | caught |
| A refused open isn't retried | caught, 2 cases |
| Each retry is announced | caught |
| Coming back opens the photo again | caught |
| The message ignores what the preview shows | caught |
| Shift+Tab from the split handle skips the message | caught |
| Tab skips the message in the Both view | caught |
| Tab skips the message in the photo view | caught |
| The focus stays on the hidden message | caught |
| The message isn't reset after a good read | caught |
| The error ignores which file it is for | caught |
| The message ignores the file while loading | survived, see "Not blocking" |
| The refused file's name isn't cleared or compared (3 changes) | survived; other checks cover them, by reading and by one probe |
| A failed transfer buffer or copy isn't retried (2 changes) | survived; the tests have no way to make either fail |

The three blocking survivors, one of the name changes and the two transfer changes ran together in one full run, because all passed. The three blocking ones were then confirmed one by one with the probes.

## Not verified

- `fs_watch`, `input_ui`, `cache` and `folder_grid` as whole programs; only the four cases named above ran here.
- A PC that is really short of memory; the figures were set by the test hook.
- A network drive that goes away; a renamed folder stood in for it.
- A real GPU, a real screen reader and physical displays.
- The log files themselves; their code was only read where it meets this packet.

## Confirmation

**APPROVED** at `22cfb8980476a83f92a447df6ac064495737762c`. Only `58d84b7..22cfb89` was read. It changes `tests/failed_open_ui_tests.cpp` and the handoff, nothing else. The same reviewer confirmed it.

One review build, Windows, offscreen, with a switch for the changes below. With all switches off, both new tests pass (3 rows). Each change was then run alone:

| Change to the shipped code | Result |
| --- | --- |
| 1 Prefetch asks as the opened photo | caught by `prefetchingKeepsTheSmallerAllowance(little free memory)`: 2 cached, expected 1 |
| 2 A refused open doesn't wait for a visible window | caught by `eachRefusedPhotoStartsItsOwnRetries`: read while hidden |
| 2a Only the hidden condition removed | caught: read while hidden |
| 2b Only the minimised condition removed | caught: read while minimised, alone and after another case |
| 3 The pace isn't reset for a new refusal | caught by the same test: 15000 ms, expected 2000 |
| 4 The opened photo's part of the rule removed, 48 MP row run alone | caught; it passed before the fix |

So the minimised condition has its own working check, which the handoff left open.

**Finding 4 is closed.** The seven memory rows each pass when run alone, `theLargestPhotoNeedsExactlyTheWholeAllowance` included, which failed alone before.

**Retries:** the lead decided that they use the larger allowance. The handoff records it.

Not run here: the whole `failed_open_ui` on this head; the author reports 88 passed. Hosted CI had not finished: `guard` and `core` on Windows had passed, the other jobs were pending.
