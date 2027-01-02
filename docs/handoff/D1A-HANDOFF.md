# D1A handoff: decode tiers

Packet D1A comes as two stacked pull requests. This is part 1, PR 67. Part 2 (PR 69, branch `claude/d1a-fit-first`) switches the ladder on and adds its own section here.

## Part 1: decode tiers behind a switch (PR 67)

- **Branch:** `claude/d1a-decode-tier`. Code and tests as of `91ac1f5`; what follows it only adds this document.
- **Base:** `4f2775846c4784236226554d2b0d89fba46438cf` (`main` after batch 5; not stacked). `main` at `55f646d` (batch 6) is merged in as `64cfe66`; see "The merge of `main`".
- **What changes for the user:** nothing. `DecodeLadder::enabled` is false, and one full decode runs per photo as before. One new message exists for a viewer and a decoder of different versions, which happens only in a broken installation.

### What it does

1. `DecodeClient::start` retires a session that is still live, also when it is called from inside the decoded handler.
2. The protocol between viewer and decoder has a version, which is checked before anything else.
3. The decoder accepts `--tier fit --edge <bucket>` and `--tier preview`. The whole photo has no tier argument. It says before it decodes how large the photo is and whether its codec scales. The viewer may raise a Fit to Full in its reply, never the other way round, and checks memory again for the full size.
4. The cache key names the tier and the bucket. A higher tier meets a lower request, and an insert never replaces a higher tier of the same photo.
5. The controller asks for a Fit, shows it, then asks for the Full. Generation, source revision and tier decide whether a result may be shown. `DisplayManager` refuses a lower tier of the same generation too.
6. A Full that fails leaves the Fit on screen with the reason in the status. A Fit that fails goes on to the Full.

### Files

`git diff --name-only 55f646d..91ac1f5` against the grant:

| Files | Grant |
| --- | --- |
| `src/worker/main.cpp`, `src/app/decode_cache.*`, `src/app/decode_client.*`, decode region of `src/app/viewer_controller.cpp`, `tests/*`, `cmake/DecodeTierTests.cmake`, one include line in `CMakeLists.txt` | packet |
| `include/glancelot/display_manager.hpp`, `include/glancelot/viewer_controller.hpp` | packet, the diffs frozen in the contract |
| `src/app/display_manager.cpp`, `translations/glancelot_en_XA.ts`, Amendment 1 in `docs/contracts/DECODE-TIER.md` | the lead's answers |
| `src/worker/decode_protocol.hpp` | packet (`src/worker/*`); included by the client as well |
| `src/app/decode_ladder.hpp` | **not named in the grant.** A new header with the switch and the rule for when two decodes pay. Without it both would sit in `viewer_controller.cpp`, where a test can't reach them. |

### Test output

Built and run on Windows, offscreen, one program at a time: the first at `91ac1f5`, the others at the merge `64cfe66`, after which only a test was added to the first.

```
decode_tier_tests           Totals: 55 passed, 0 failed, 0 skipped, 0 blacklisted, 48684ms
cache_tests                 Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 7853ms
decode_client_tests         Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 12331ms
late_baseline_tests         Totals: 6 passed, 0 failed, 0 skipped, 0 blacklisted, 1786ms
fs_watch_tests              Totals: 82 passed, 0 failed, 0 skipped, 0 blacklisted, 118781ms
format_tests                Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted, 10249ms
diagnostics_tests           Totals: 125 passed, 0 failed, 0 skipped, 0 blacklisted, 36006ms
own_plugins_tests           Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 30603ms
```

`decode_client_tests` failed once in between: `startFromTheDecodedHandlerLeavesNoWorker` counted the leases a moment before the event loop had given the last one back. It waits for that now.

No baseline failures in these programs. The whole suite was not run here; the hosted `viewer` and `linux-viewer` jobs run it on the pull request.

### Fail-before evidence

Thirteen protections were taken out of the code one at a time. Each time the test program was rebuilt and run, and the code put back:

| Taken out | First test that failed |
| --- | --- |
| A new start ends the live session | `startRetiresALiveSession` |
| Check of the protocol version | `anotherProtocolVersionIsNamed` (two rows) |
| Tier floor of `DisplayManager` | `theOutputNeverGoesDownATier` |
| A refresh waits for the Full it replaces | `aLateBaselineRefreshesWithoutGoingDown` (Fit on screen) |
| Tier named in `probe` | `theClientChecksWhatTheWorkerSays` (another tier) |
| Tier named in `decoded` | `theClientChecksWhatTheWorkerSays` (raised, but still Fit) |
| Decoder: only a Fit may be raised | `theAdmissionMayOnlyRaiseAFit` |
| Decoder: the edge must be a bucket | `onlyTheContractsArgumentsAreARequest` (two rows) |
| The ladder needs a codec that scales | `theLadderPaysOnlyForLargePhotosThatScale` |
| A failed Fit goes on to the Full | `aFailedFitGoesOnToFull` |
| A Full of another size than the Fit's photo is refused | `aFailedFullKeepsTheFit` (another size under the same token) |
| Cache: an insert never goes down | `insertNeverGoesDown` |
| Cache: nothing without a source token | `anotherTokenMissesAndIsReplaced` |

The tier named in `probe` was not noticed at first, because the check of `decoded` caught the same decoder later. The test now also requires that no memory is asked for. These thirteen cover the rules of the contract, not every single assertion; the remaining new assertions (facts of the colour, sizes in `probe`) check values that did not exist before.

### Failure and cancellation cases covered

A step away while the Fit or the Full is decoding, and thirty quick steps; a failing Fit, a failing Full, and both; a decoder of another version; answers with the wrong tier, size or facts; a session replaced from inside its own handler, and output that arrives after its end; a source file that changes between the tiers; a late baseline while the Full runs; the shared decode memory taken by background jobs.

### Numbers

Time from the request to the photo's pixels in the viewer process, with generated photos already in the disk cache and the gate lock held. Medians of 9 in ms, lowest and highest in brackets. These are for the ladder as this part has it, one tier after the other:

| JPEG, view | Today, full | Fit | Full after the Fit |
| --- | --- | --- | --- |
| 24 MP, 4096 | 451 (427-570) | 334 (315-449) | 884 (792-1045) |
| 48 MP, 4096 | 925 (834-991) | 480 (452-553) | 1368 (1300-1620) |
| 12 MP, 2048 | 271 (247-325) | 187 (154-197) | 491 (464-543) |
| 24 MP, 2048 | 493 (452-604) | 203 (170-229) | 698 (601-791) |
| 48 MP, 2048 | 903 (796-968) | 280 (267-353) | 1170 (1046-1363) |

Part 2 shortens the last column, moves the copying of the pixels off the interface thread, and has the numbers from the viewer itself.

### Decisions taken

- **The ladder runs only where it pays:** the codec scales while it decodes (JPEG), and the photo has at least twice the pixels of the Fit. Otherwise the decoder that is already running is told to decode the full photo. The alternative, always two decodes, does the work of a PNG or a small photo twice.
- **Every tier of the photo on screen runs at `Foreground`** (agreed with the lead, Amendment 1). At `Visible` it would stay scaled while two background jobs run.
- **A refresh waits until the decoder before it has ended,** in every case, so two decodes of one photo never overlap. Until the review this held only while a Full was still decoding: a decoder that had just delivered its picture could still be ending (see "After the review").
- **The tests set the memory allowance themselves,** through `DecodeLadder::memoryLimit`, so that they don't depend on what else runs on the PC.

### After the review

`docs/verification/D1A-REVIEW.md` on `claude/review-d1a` asked for changes at `b82a48d`.

| Point | What was done |
| --- | --- |
| B1, `aLateBaselineRefreshesWithoutGoingDown` fails in 8 of 20 runs | **The product was wrong.** The refresh started while the decoder that had delivered the Full was still ending. It now waits for that one too. 8 of 20 runs failed before (the review), 25 of 25 are clean after it, and 60 of 60 on a second round, each a process of its own, while other builds ran on the PC. |
| B2, open acceptance | The list of the whole contract, item by item, is in part 2 (PR 69), where the ladder is on. New here: a result that comes twice (`aResultThatComesTwiceIsDropped`). |
| 1, a refusal reaches a session started meanwhile | Fixed. `aRefusalNeverReachesTheSessionStartedMeanwhile` |
| 2, 3 and 4, only with the ladder on | Part 2 |
| 5, arguments of the decoder | Corrected above |
| 6, a late baseline spares a photo too large for the cache a second decode | True, and meant so. It is the one difference with the ladder off, besides the wait in B1. |
| 7, checks that no test noticed | `final` and the size of a Full: new rows of `theClientChecksWhatTheWorkerSays`. The others are in part 2. |
| 8, a Fit with its sides swapped | Refused now: the picture must have the sides that the probe named. New rows. |
| 9, a line that is a JSON array | An invalid response now. `aLineThatIsNoObjectIsRejected` |
| 10, a Fit that is published again | Part 2 |

B1 also has a test that doesn't depend on luck now: in `aRefreshWaitsForADecoderThatHasDelivered` the old decoder has delivered its picture and lives on. It fails without the fix, and passed 15 of 15 times with it.

### The merge of `main`

`64cfe66` merges `main` at `55f646d`. Two files conflicted:

- `CMakeLists.txt`: both include lines are kept.
- `src/worker/main.cpp`: this branch's decoder is kept. In its new `main()`, `diagnostics::Session` comes before the `QCoreApplication`, and `setLibraryPaths` right after it. These two lines and their includes are all that `main` had changed in the file.

Each line was taken out once, and the decoder rebuilt:

| Taken out | First test that failed |
| --- | --- |
| `diagnostics::Session` | `theAppAndTheDecoderAreCovered` in `tests/diagnostics_tests.cpp` (all 5 rows of the decoder) |
| `setLibraryPaths` | `decoder` in `tests/own_plugins_tests.cpp` (3 failures) |

### Open questions for the lead

None.

### Known limits and unverified

- **A file that hangs.** The refresh starts when the old decoder has ended, and Windows ends a process only when its read is over. On a network drive that doesn't answer, the refresh waits as long as that takes.
- **Position of a scaled JPEG.** If the width or height is not a multiple of eight, the Fit is out of place by up to one pixel at the far side (measured: 0.47 pixels for 3997 by 2999 at 2048). Nobody sees it with the ladder off. Part 2 corrects it, and has the test.
- **Merging.** PR 55 lands before this one and conflicts in `CMakeLists.txt` and `viewer_controller.cpp`, so `main` has to be merged once more.
- **Not run:** the full gate, and anything on a hard disk or on a real camera's files. All photos were generated.

## Part 2: a photo at the size of the window first (PR 69)

- **Branch:** `claude/d1a-fit-first`, stacked on `claude/d1a-decode-tier` at `91ac1f5`. `main` at `55f646d` came in through it with the merge `7201e1e`: the only conflict was in the include lines of `src/worker/main.cpp`, and all of them were kept. `5e338ad` merges one more test of part 1, without a conflict. Code and tests as of `0f78d22`; what follows it only adds this document. The older sections below describe `a983b2d`, and "After the second review" what has changed since.
- **What the user sees:** a large JPEG or RAW preview appears at the size of the window, then its full detail arrives without a visible change. Zooming past the first picture sharpens it in place.

### What it does

1. The ladder is on. A JPEG with at least twice the pixels that the window needs, and the JPEG inside a RAW file, come in two steps. Everything else is decoded once, as before.
2. The canvas measures zoom, position and rotation in pixels of the photo, not of the picture it holds. It keeps the first picture as long as that has a pixel for every physical pixel on screen, and takes the full one in the next frame when it does not: zoom, loupe, rotation, a larger window, a denser monitor.
3. The full decode runs beside the first step, once the photo has been the current one for 150 ms, if there is memory for both and the photo is not on a hard disk. Otherwise it runs after the first step. A step to another photo cancels both.
4. Copying the picture waits for full detail and says so. If the user moves on or full detail fails, nothing is copied and the status says why.
5. If memory is short, the scaled photo stays, the status says why, and the viewer tries again by itself.
6. Pixels over 8 MiB are copied out of the decoder's buffer on a thread of their own.
7. A photo that is pinned while it is still scaled (reference window, pin of the output, a held output, a comparison) gets its full detail also after the user has gone on. The photo on screen goes first, then the pinned one, then prefetched neighbours. A step stops that decode twice at most; after that it runs on beside the steps. Zooming the pinned photo puts it first.

### Files

Against the grant (`git diff --name-only 91ac1f5..`): the canvas files, `display_manager.cpp`, the three header additions, the image binding in `ui/Main.qml`, the translations and Amendment 2 were granted by the lead's answers; the rest is in the packet. `src/app/decode_ladder.hpp` is explained in part 1. `tests/picture_compare.hpp` and `tests/photo_canvas_tests.cpp` are new.

The old `image` property of the viewer is gone; its only user in QML was the binding in `Main.qml`. The C++ accessor `image()` stays: copying, the first-frame trace in `app/main.cpp` and tests use it.

### Acceptance, item by item

The list "Acceptance tests D1 must pass" of the contract, with the additions of the D1A row. Tests are in `tests/decode_tier_tests.cpp` unless a file is named. "Part 1" means that the test is also in PR 67; everything else is only here, because it needs the ladder.

| Item | State |
| --- | --- |
| **Identity:** orientation, difference, hue, colour text and size of the source, JPEG and PNG | `tiersShowTheSamePicture`; `aScaledDecodeStaysInPlace` for all eight EXIF orientations. In part 1 the first of them has no orientation in its file |
| **Fencing:** a late Fit after the Full is dropped | `theOutputNeverGoesDownATier` for `DisplayManager` (part 1). It can't reach the controller: a session has one tier, and one that was replaced delivers nothing (`aReplacedSessionNeverDeliversItsCopy`) |
| A Fit of the photo before is dropped | `aStepAwayStopsTheTierInHand` (part 1) |
| An equal tier that comes twice is dropped; publishing it again is accepted | `aResultThatComesTwiceIsDropped` (part 1), `aFitThatComesTwiceAndNeverEnds`; `theOutputNeverGoesDownATier`, `aFitPublishedAgainIsStillAFit` |
| A Full without a token refines and is not cached | `anUnprovenFullRefinesAndIsNotCached` (part 1) |
| New contents start with a new Fit after the old Full | `aRewrittenFileStartsOverOncePerObservation` |
| **Refresh:** `controllerLateCoalescedBaselineDecodesOnce`, ladder off and on | Unchanged in `tests/fs_watch_tests.cpp`: it runs with the ladder off in part 1 and on here |
| A late baseline with the Full or the Fit on screen, never lower | `aLateBaselineRefreshesWithoutGoingDown` (part 1), here also side by side |
| Fit under one token, Full under the next; new dimensions | `aNewerRevisionInFullReplacesTheFit` (part 1) |
| At most one refresh per observation | `aRewrittenFileStartsOverOncePerObservation` |
| A late baseline that proves the Fit leaves the refinement alone | `aLateBaselineThatProvesTheFitLeavesFullRunning` (part 1) |
| **Colour** facts | `colourFactsFollowTheAppliedTier` (part 1) |
| **Phase 1 state:** ready, final, navigating | `fitFirstThenFull` (part 1) |
| A slideshow step during refinement | `aSlideshowStepDuringRefinement`: the conditions of `slideshowStep()` in `Main.qml` and its call. The timer itself with the ladder on is not tested |
| A reference pinned at Fit refines, and stays if the budget refuses | `aPinnedPhotoGetsItsFullDetail` and the tests after it, up to `heldPhotosTakeOnlyTheirOwnPixels` |
| **Cancellation:** away during Fit and Full; the worker killed | `aStepAwayStopsTheTierInHand`, `besideAStepAwayLeavesNothing`, `aFailedFullKeepsTheFit` |
| **Failure:** wrong tier, too large, other dimensions | `theClientChecksWhatTheWorkerSays`, `aFailedFullKeepsTheFit`, `aFailedFitGoesOnToFull` (part 1) |
| A photo over the limit gets no Fit, and the refusal text | `aPhotoOverTheLimitGetsNoTier`, with a BMP and not a PNG |
| A Fit that is published again keeps its tier and size | `aFitPublishedAgainIsStillAFit` |
| Full without memory: the Fit stays, labelled scaled | `fullDetailRefusedForMemoryIsSaidAndTriedAgain` |
| Full over 256 MiB: the Fit stays, labelled scaled | **D1B** by its row (over 64 MP). Such a photo is refused, as before this packet |
| A truncated JPEG: corrupt or unsupported | **D1B** by its row. That both tiers fail and the photo is refused: `bothTiersFailing` (part 1) |
| **Cache:** key, dominance, no downgrade, eviction, token, capacity | five tests in `tests/cache_tests.cpp` (part 1) |
| **Memory:** decodes of one photo never overlap (here: only a Full with its own Fit) | the `overlaps` count in the tests of the ladder; `besideOnlyWithMemoryForBoth` |
| **D1A row:** a decode started from the decoded handler, 100 rounds | `startFromTheDecodedHandlerLeavesNoWorker` in `tests/decode_client_tests.cpp` (part 1) |
| Another protocol version is named | `anotherProtocolVersionIsNamed`, same file (part 1) |
| Launch, probe, decode and copy measured | "Numbers" in both parts measure the whole way from opening to pixels, and the copy. **Launch and probe were not measured apart** |
| Persistent worker behind a switch | Not taken up; measured as a decoder started ahead, packet DECODER-AHEAD |

Nothing that a user would notice was moved. The two D1B items behave as they did before.

### After the review of part 1

| Note of the review, only with the ladder on | What was done |
| --- | --- |
| 2, a decoder that repeats its Fit and hangs | Its deadline stays. `aFitThatComesTwiceAndNeverEnds` |
| 3, no prefetch after a refinement whose decoder had ended by itself | Fixed. No test of its own |
| 4, a wake-up lost between two reads | It listens before it looks. No test: the moment can't be forced |
| 7, memory taken by other jobs | `fullWaitsForTheMemoryOfOtherJobs` takes it for real; the older test had jobs of 1 KiB |
| 7, tier of a pending frame, and of a RAW prefetch | `aFitPublishedAgainIsStillAFit` covers publishing. A pending frame, and a prefetched RAW file, have no test of their own |
| 10, a Fit published again | `aFitPublishedAgainIsStillAFit` |

### A pinned photo

- **The file changed since it was pinned:** the scaled pixels stay, and nothing from the new file replaces them (`aPinnedPhotoWhoseFileChangedStaysAsItWas`). The app has no sign for an outdated pin, and none was added.
- **Files that Windows can't prove unchanged** (several hard links, some network drives) are compared by path, size and time of change, which the decoder now reports as `fileStamp`. Without that, such a pin would have stayed scaled for ever.
- **No memory or budget:** it stays scaled, zooming says so with the usual message, and it is tried again after 2 seconds, then less and less often, and at every step (`aPinnedPhotoWaitsForMemory`).
- **Headers:** `DisplayManager::scaledHeld`, `DisplayManager::refineHeld`, `PhotoImage::sourceToken`, agreed with the lead. `scaledHeld` returns a small struct with a third field, `fits`, so that a photo without room is known before it is decoded.
- **Limit:** on a hard disk, a pinned photo that is decoded beside the steps slows them down. That was not measured.

### No visible jump

Position, flat colour and edges are measured apart, because only edges may differ between two ways of scaling.

| Pair | Largest shift | Flat areas | Largest change of a 16 by 16 pixel block |
| --- | --- | --- | --- |
| Real decoder, JPEG scaled to 1024 or 2048 against the full decode scaled down; three sizes, all eight EXIF orientations | 0.016 pixel | 0 of 255 | not limited |
| Canvas at 100, 125 and 200 %, photo filling the window, upright and turned | 0.012 pixel | 0 | 4 |
| Canvas at the moment of the swap, zoom 0.51, 0.75 and 1.0, at 100, 125 and 200 % | 0.010 pixel | 0 | 4 |
| Real decoder and real canvas together, 24 MP JPEG and 45 MP RAW, at rest | the same picture, bit for bit | | 0 |
| The same, zoomed in at the moment of the swap | seen side by side: no shift | | 1 |

Limits in the tests: a quarter of a physical pixel, 1 of 255, and 10 (20 when zoomed) for a block. The canvas test also shows that a shift by one pixel is measured as one pixel.

This found a real shift: for a JPEG whose sides are not multiples of eight, the codec rounds the scaled size up, so the picture was 0.47 pixels off at the far side at 2048 (3997 by 2999). The decoder now corrects it, in all eight orientations.

If a file's identity can't be proven, as with a file that has several hard links or lies on some network drives, the full picture replaces the first at once, even at rest: it might show other contents. It has the same place and colour, and slightly different edges.

### Numbers

In the viewer controller, from opening a photo to its pixels being ready to draw. Generated photos in the disk cache, gate lock held, performance cores, the ways in alternation, memory allowance fixed. Medians of 5 in ms, lowest and highest in brackets.

| Photo, longest side of the view | Before (one full decode) | First step | Full, one after the other | Full, side by side |
| --- | --- | --- | --- | --- |
| 12 MP, 2048 | 326 (306-336) | 224 (200-231) | 521 (497-644) | 379 (366-402) |
| 24 MP, 3840 | 422 (374-501) | 316 (259-368) | 757 (678-801) | 497 (435-572) |
| 24 MP, 2048 | 548 (472-624) | 248 (194-271) | 727 (686-787) | 569 (531-621) |
| 48 MP, 3840 | 825 (738-915) | 426 (388-509) | 1241 (1151-1360) | 828 (760-940) |
| 48 MP, 2048 | 883 (855-903) | 353 (338-459) | 1213 (1189-1238) | 1079 (992-1153) |
| RAW with 45 MP JPEG, 3840 | 670 (625-823) | 378 (352-466) | 1129 (985-1296) | 814 (759-1006) |
| RAW with 45 MP JPEG, 2048 | 827 (815-870) | 324 (285-334) | 1118 (1085-1197) | 918 (910-939) |

A 12 MP JPEG in a 3840 view is decoded once, as before. The last two columns were measured without the settling time. The first step is 6 % faster to 9 % slower side by side than one after the other; the table shows it side by side.

**Settling time** (another run: time to full detail at a view of 3840; then the processor time of twenty steps through 24 MP photos at a view of 2048, median of 2):

| Settling time | 24 MP | 48 MP | RAW 45 MP | Step every 170 ms | Step every 250 ms | Step every 400 ms |
| --- | --- | --- | --- | --- | --- | --- |
| 0 | 477 (440-665) | 866 (769-1276) | 747 (695-892) | 7.1 s, 78 processes | 11.2 s, 80 | 17.4 s, 80 |
| **150 ms** | 597 (505-702) | 888 (860-1264) | 828 (774-928) | 6.0 s, 42 processes | 9.5 s, 80 | 15.3 s, 80 |
| 250 ms | 681 (602-871) | 1054 (944-1208) | 932 (884-1038) | 6.1 s, 40 processes | 8.1 s, 40 | 12.8 s, 80 |
| 350 ms | 779 (742-975) | 1140 (1022-1389) | 1082 (1008-1159) | 5.8 s, 40 processes | 8.2 s, 40 | 10.8 s, 62 |

The lowest count of processes, 40, is two per step; each full decode seems to add up to two. At a view of 2048 the times of this run spread too widely to compare 0 with 150 ms.

**A decoder started ahead of time** was built and measured, and is not in this pull request (packet DECODER-AHEAD). The code is in this branch's history: `c26dbad` is the last commit that has it. First step, without it and with it:

| Photo | View of 3840 | View of 2048 |
| --- | --- | --- |
| 12 MP | 273 (217-321), 183 (171-220) | 191 (147-214), 114 (103-145) |
| 24 MP | 346 (267-362), 274 (235-308) | 206 (204-325), 150 (123-174) |
| 48 MP | 451 (428-461), 391 (347-401) | 248 (243-305), 215 (191-226) |
| RAW with 24 MP JPEG | 327 (297-462), 265 (260-313) | 204 (175-251), 126 (116-165) |

Full detail stays within 24 ms, except where the photo is decoded once anyway. The memory that a waiting decoder holds was not measured.

**Interface thread:** the longest pause while a photo opens (medians of all runs) is 11 to 13 ms for 12 MP, 20 to 32 ms for 24 MP and 39 to 63 ms for 48 MP. Copying the pixels there took about 95 ms at 48 MP. What is left may be the release of the large buffers; that was not looked into.

### Test output

Built and run on Windows, offscreen, one program at a time: the first at `5e338ad`, the others at the merge `7201e1e`, after which only tests in the first were changed:

```
decode_tier_tests           Totals: 111 passed, 0 failed, 0 skipped, 0 blacklisted, 180093ms
photo_canvas_tests          Totals: 23 passed, 0 failed, 0 skipped, 0 blacklisted, 5377ms
decode_client_tests         Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 11752ms
cache_tests                 Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 9412ms
late_baseline_tests         Totals: 6 passed, 0 failed, 0 skipped, 0 blacklisted, 2068ms
fs_watch_tests              Totals: 82 passed, 0 failed, 0 skipped, 0 blacklisted, 119322ms
monitor_output_tests        Totals: 40 passed, 0 failed, 2 skipped, 0 blacklisted, 2570ms
canvas_tests                Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 10ms
reference_pin_tests         Totals: 19 passed, 0 failed, 2 skipped, 0 blacklisted, 56972ms
resource_ledger_tests       Totals: 38 passed, 0 failed, 0 skipped, 0 blacklisted, 249ms
acceptance_tests            Totals: 21 passed, 0 failed, 0 skipped, 0 blacklisted, 11389ms
monitor_customization_tests Totals: 36 passed, 0 failed, 0 skipped, 0 blacklisted, 8888ms
window_slot_tests           Totals: 38 passed, 0 failed, 0 skipped, 0 blacklisted, 32987ms
format_tests                Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted, 8761ms
diagnostics_tests           Totals: 125 passed, 0 failed, 0 skipped, 0 blacklisted, 37986ms
own_plugins_tests           Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 31371ms
```

The four skipped tests need a real display or graphics card. No baseline failures in these programs. The hosted jobs run the whole suite on the pull request.

### Fail-before evidence

Twenty-seven protections were taken out one at a time, and every one was noticed. The first twenty-two ran shortly before `e6ba1be`, with the experiment still in the code; the last five, for the points that had not been noticed at first and the position of the JPEG, after it was gone.

| Taken out | First test that failed |
| --- | --- |
| The rules of part 1 that still apply (output floor, refresh waits, tier in `probe`, bucket limit in `probe`, only a scaled request may be raised, the codec must scale, live session, protocol) | eight tests, as in part 1 |
| Correction of the scaled JPEG's position | `aScaledDecodeStaysInPlace` (8 rows) |
| The side it is measured from when the photo is turned | `aScaledDecodeStaysInPlace` (4 rows) |
| Full waits for the settling time, beside the first step | `fullWaitsForTheSettlingTime`, `quickStepsStartNoFull` |
| Full waits for the settling time, after the first step | `quickStepsStartNoFull` (both ways) |
| Memory for both decodes at once | `besideOnlyWithMemoryForBoth` |
| A step cancels the full decode | `besideAStepAwayLeavesNothing` |
| First step without memory for the whole photo | `aSmallAllowanceStillShowsAPhoto` |
| Message when zooming without memory for full detail | `fullDetailRefusedForMemoryIsSaidAndTriedAgain` |
| Trying again when there is memory | `fullDetailComesByItselfOnceThereIsMemory` |
| RAW preview in two steps | `aLargeRawPreviewComesInTwoSteps` |
| Copying waits for full detail | `copyWaitsForFullDetail` |
| No copy when there is no full detail | `aCopyThatNeverGetsFullDetailLeavesTheClipboard` |
| A waiting copy survives a late check of the file | `aLateBaselineRefreshesWithoutGoingDown` |
| A replaced session never delivers its pixels | `aReplacedSessionNeverDeliversItsCopy` |
| Both steps count as the same contents | `fitFirstThenFull` |
| The canvas keeps its picture at rest | `theSwapDoesNotShow` (6 rows) |
| The canvas takes the full picture when zoomed | `zoomTakesTheFullPhoto` (9 rows) |
| The view carries over within a photo | `theLoupeStaysOpen` |
| Changed contents are drawn at once | `changedContentsShowAtOnce` |

Four were not noticed at first. Two tests were made stricter, and one check that the code made twice is now made once. The fourth test had a wrong premise: `QImageWriter` turns the pixels and writes no EXIF orientation, so no test had an orientation in the file. **That also holds for the row "JPEG, orientation 6" in part 1.** The tests now write the EXIF entry themselves, and pass.

**After the review of part 1** twenty-four more were taken out, and every one was noticed. The first eight ran at `bb9198e`, the rest at `7201e1e` and `5e338ad`. Three were not noticed at first: a new try when memory is short, the end of the decode of a released photo, and the wait for a decoder that is still ending. The first two tests are strict now, and the third has a test of its own that doesn't depend on luck.

| Taken out | First test that failed |
| --- | --- |
| The pinned photo goes before the neighbours | `thePinnedPhotoGoesBeforeTheNeighbours` |
| A step stops its decode twice at most (never stops it, always stops it) | `thePinnedPhotoGetsThereBetweenSteps` |
| Zoomed, it goes first (waits, or is stopped by a step) | `zoomingThePinnedPhotoPutsItFirst` |
| Contents, size and time stamp of the pinned file are compared; one that changed isn't tried again | `aPinnedPhotoWhoseFileChangedStaysAsItWas` |
| Message and new try when memory is short | `aPinnedPhotoWaitsForMemory` |
| The photo on screen takes the memory back | `thePhotoOnScreenTakesTheMemory` |
| Only the pixels of a pinned photo change, and only within the budget | `heldPhotosTakeOnlyTheirOwnPixels` |
| The decode of a photo that is no longer pinned stops | `aReleasedPhotoIsNotDecodedToTheEnd` |
| Deadline of a decoder that repeats its Fit | `aFitThatComesTwiceAndNeverEnds` |
| An equal result is dropped | `aResultThatComesTwiceIsDropped` |
| A refresh waits for a decoder that is still ending | `aRefreshWaitsForADecoderThatHasDelivered` (part 1) |
| Full waits for the memory of other jobs | `fullWaitsForTheMemoryOfOtherJobs` |
| The size of the picture is the one that was admitted | `theClientChecksWhatTheWorkerSays` |
| A refusal belongs to the session that asked | `aRefusalNeverReachesTheSessionStartedMeanwhile` |
| A line that is no JSON object | `aLineThatIsNoObjectIsRejected` |
| `diagnostics::Session` in the decoder's `main()` | `theAppAndTheDecoderAreCovered` in `tests/diagnostics_tests.cpp` |
| `setLibraryPaths` in the decoder's `main()` | `decoder` in `tests/own_plugins_tests.cpp` |

A fifth problem was in a test only: `aCopyThatNeverGetsFullDetailLeavesTheClipboard` failed on hosted Linux, because its scripted full decode was refused at once and not after the test let it go on.

### After the second review

`docs/verification/D1A-REVIEW-R2.md` on `claude/review-d1a-r2` approved part 1 and asked for changes here at `a983b2d`. Every test in the first table failed on the code before the fix.

| Point | What was done |
| --- | --- |
| B1, a photo pinned at the first step is lost, or stays soft on the output, when its own full detail comes (61 MP) | The holders take the new pixels where the budget has room for them (see "After the third review"). `aPinSurvivesItsOwnFullDetail`, `testPinnedOutputTakesItsOwnFullDetail` |
| B2, two decoders read from a detected hard disk | `effectiveStorageType(file)` is asked now. `aHardDiskHasOneReader` |
| B4, a scaled picture on the clipboard | It checks once more after the new attempt. `aCopyWithoutADecoderLeavesTheClipboard` |
| 1, a reference stays scaled while the output is held or has its own timing | It takes the full detail there too. `testReferenceTakesFullDetailBesideAWaitingOutput` |
| 3, the wrong message after the photo was loaded again | The copy goes on waiting, because the user never left the photo. `aCopyWaitsForThePhotoThatIsLoadedAgain` |
| 7, a blank canvas when the graphics card has no room at the swap | The first step stays until the full picture has its texture. It tries again ten times by itself, 100 ms apart, then whenever the view changes. If two canvases wait for the same memory, only one of them may try by itself; the other follows with its next frame. `aFullPhotoWithoutRoomYetLeavesTheScaledOne` in `tests/photo_canvas_tests.cpp` |

B3, protections without a working test. The code was right, so each was taken out once:

| Taken out | Test that failed |
| --- | --- |
| A step away forgets a whole photo that is ready | `besideAStepAwayForgetsAFinishedFull` (the next photo is no longer decoded side by side) |
| The same, and the check of the photo in `takeEarlyFull` | the same test (the next photo shows the pixels of the one before) |
| Without a proven identity, the full picture counts as another one | `anUnprovenFullIsAnotherPicture` |
| The decoder's exit waits until its picture is copied | `aDecoderThatDiesDuringTheCopyDeliversFirst` |
| The other decoders count in the memory check of a pinned photo | `aPinnedPhotoCountsTheOtherDecoders` |
| The sides of the correction are swapped for turned photos | `aScaledDecodeStaysInPlace` (4000 by 2999, all four turned orientations, 0.47 pixels) |
| A reference goes with the frame whose pixels it shares | `testReferenceGoesWithTheFrameItShares`, replaced after the third review |

The full detail that waits for its first step also knows its photo now, and is thrown away for any other.

Recorded, not changed:

- **2:** done with the merge of PR 55, see below.
- **4:** a whole photo that waits for its first step is counted by no memory check once its decoder has ended. It is one photo at most, for as long as the first step takes.
- **5:** a decoder of the early whole photo that has delivered and never ends has no deadline. Until the next step it keeps neighbours and pinned photos from being decoded. One decoder behaved the same way before.
- **6:** `DisplayManager` compares only the rank of the tier, so by itself it would take a scaled RAW preview after the whole one. The controller stops that earlier.
- **8, the full detail of a 24 MP JPEG comes later than with one decode:** the design stays (the lead's decision). It is to be measured again on a quiet PC, also with a settling time under 150 ms. Done, see "After batch 9".

Test output after these changes (Windows, offscreen):

```
decode_tier_tests           Totals: 126 passed, 0 failed, 0 skipped, 0 blacklisted, 141892ms
photo_canvas_tests          Totals: 24 passed, 0 failed, 0 skipped, 0 blacklisted, 5364ms
monitor_output_tests        Totals: 44 passed, 0 failed, 2 skipped, 0 blacklisted, 2649ms
reference_pin_tests         Totals: 19 passed, 0 failed, 2 skipped, 0 blacklisted, 48408ms
decode_client_tests         Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 14147ms
resource_ledger_tests       Totals: 38 passed, 0 failed, 0 skipped, 0 blacklisted, 243ms
monitor_customization_tests Totals: 36 passed, 0 failed, 0 skipped, 0 blacklisted, 11325ms
window_slot_tests           Totals: 38 passed, 0 failed, 0 skipped, 0 blacklisted, 44813ms
late_baseline_tests         Totals: 6 passed, 0 failed, 0 skipped, 0 blacklisted, 3165ms
acceptance_tests            Totals: 21 passed, 0 failed, 0 skipped, 0 blacklisted, 14489ms
canvas_tests                Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 9ms
cache_tests                 Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 7047ms
fs_watch_tests              Totals: 82 passed, 0 failed, 0 skipped, 0 blacklisted, 110916ms
```

### The merge with PR 55

`main` at 32cd4c5 is merged, with PR 55 (FAILED-OPEN-CLEAR). Conflicts, and how they were solved:

| File | Solution |
| --- | --- |
| `CMakeLists.txt`, `decode_client.hpp` | Both sides |
| `decode_client.cpp` | The raise to full detail and its checks stay; the allowance is PR 55's `memoryAllowance(request.priority)` |
| `viewer_controller.cpp` | PR 55's `fail()`, its reasons and retries, for the steps that show the opened photo. A refused or failed full detail after a first step never gets there: the photo stays, scaled |

- **The strict memory number** holds for the full decode beside the first step and for a pinned photo (`strictAllowance()`), although both have the priority of the photo on screen. The first step, the full detail that follows it, and every new try of that use the larger number.
- **A quiet check that fails** (PR 55 keeps the photo then) had also stopped the full detail of a scaled photo. That now starts again, and a waiting copy goes on waiting.
- **One message is new:** "There isn't enough free memory for full detail. Close other programs, and it will appear by itself." It shows when somebody zooms into a photo that is scaled for lack of memory. PR 55 replaced the old text, "Insufficient memory headroom for this image…", everywhere else.

New tests, and what was taken out to see each one fail:

| Test in `decode_tier_tests` | Fails when |
| --- | --- |
| `besideOnlyInSpareMemory` | the decode beside the first step gets the larger number |
| `aPinnedPhotoTakesOnlySpareMemory` | the check before a pinned photo's decode, or the one in it, gets the larger number |
| `aBusyPcShowsTheFirstStepAndThenFullDetail` | the new try gets the strict number; the message is not replaced |
| `aPhotoWithoutRoomForItsFirstStepOpensLater` | there is no new try |
| `aScaledPhotoWhoseFileChanges` | the photo on screen isn't known to be the file that changed |
| `aRefreshThatFailsLeavesFullToCome` | full detail is not started again; a decoder that dies in such a check is ignored |

### After the third review

`docs/verification/D1A-REVIEW-R3.md` on `claude/review-d1a-r3` asked for two changes at `3f93aaa`.

| Point | What was done |
| --- | --- |
| C1, a reference is lost to its own full detail when both don't fit | The budget is counted with the whole photo in place of its first step, shared pixels once, and only then does a holder take it. Without room it keeps its first step, and it is never closed to make room for its own full detail. When room is freed (the output is unpinned or follows again), it gets the full detail by itself; one case was missing, see "After the fourth review" |
| 341 of 256 MiB held after a pin went (note 1) | A reference that shared the pixels of that pin goes too |
| C2, two protections of the canvas without a test | `aFullPhotoThatWaitsTriesAgainByItself`, `aTextureTheCardRefusesCostsNothing`. The second has a switch in `ImageCanvas` that only this test program is built with |
| A copy that waits while the photo is loaded again and that fails | It ends, and the status says that nothing was copied. The clipboard isn't touched later either |
| 3, the copy of a photo that comes from the cache again | It goes on waiting, like one that is decoded again |

- **One photo on screen may still be larger than the budget by itself.** Beside it, a reference of the same photo keeps its first step, which comes on top.
- **One text is new:** "The reference shows a smaller version of this photo. There isn't enough image memory for full detail." It goes away with the reason for it.

What was taken out, once each, to see the tests fail:

```
taken out                                                 failed
a first step may be closed for its own full detail        testReferenceKeepsItsFirstStepWithoutRoom (4 of 4), testBudgetHoldsInAnyOrder, 10 cases in all
a holder takes full detail without counting               testReferenceKeepsItsFirstStepWithoutRoom, testPhotoLargerThanTheBudgetStaysAlone, 5 cases in all
the reference of a pin that goes stays                    testReferenceOfAPinThatGoesIsNotKeptBeyondTheBudget, testBudgetHoldsInAnyOrder, 6 cases in all
the canvas doesn't try again by itself                    aFullPhotoThatWaitsTriesAgainByItself
the memory of a refused texture isn't given back          aTextureTheCardRefusesCostsNothing
the message that nothing was copied                       aCopyEndsWithAFailedReload
the copy of a photo from the cache                        aCopyWaitsForThePhotoFromTheCache
the note about the smaller reference                      aReferenceKeepsItsFirstStepBesideTheOutput (2 of 2)
```

One removal went unnoticed: `fail()` clearing a waiting copy before `cancel()` does. The clipboard is safe without it, because `cancel()` drops the copy as well; only a wrong message would come later. `aCopyEndsWithAFailedReload` now checks for that message too. The removal was tried again after the fourth review, and it fails then.

`own_plugins_tests`, `perf_enum_tests`, `translation_coverage_ui_tests` and `command_handlers_ui_tests` were not finished here for the same reason; the hosted `viewer` job runs them.

Test output after these changes and the merge (Windows, offscreen):

```
decode_tier_tests           Totals: 143 passed, 0 failed, 0 skipped, 0 blacklisted, 223624ms
photo_canvas_tests          Totals: 26 passed, 0 failed, 0 skipped, 0 blacklisted, 6557ms
monitor_output_tests        Totals: 69 passed, 0 failed, 2 skipped, 0 blacklisted, 3303ms
reference_pin_tests         Totals: 19 passed, 0 failed, 2 skipped, 0 blacklisted, 56534ms
failed_open_ui_tests        Totals: 88 passed, 0 failed, 0 skipped, 0 blacklisted, 285727ms
decode_client_tests         Totals: 26 passed, 0 failed, 0 skipped, 0 blacklisted, 14243ms
cache_tests                 Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 10599ms
late_baseline_tests         Totals: 6 passed, 0 failed, 0 skipped, 0 blacklisted, 2710ms
fs_watch_tests              Totals: 82 passed, 0 failed, 0 skipped, 0 blacklisted, 121651ms
window_slot_tests           Totals: 38 passed, 0 failed, 0 skipped, 0 blacklisted, 34402ms
acceptance_tests            Totals: 21 passed, 0 failed, 0 skipped, 0 blacklisted, 10937ms
resource_ledger_tests       Totals: 38 passed, 0 failed, 0 skipped, 0 blacklisted, 235ms
monitor_customization_tests Totals: 36 passed, 0 failed, 0 skipped, 0 blacklisted, 9166ms
format_tests                Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted, 9431ms
diagnostics_tests           Totals: 125 passed, 0 failed, 0 skipped, 0 blacklisted, 39932ms
```

### After the fourth review

`docs/verification/D1A-REVIEW-R4.md` on `claude/review-d1a-r4` asked for two changes at `bf46dc5`. `main` with batch 8 (`ae63f05`) is merged too, without a conflict.

| Point | What was done |
| --- | --- |
| 1, a reference stays soft after its own photo is pinned on the output | Whole pixels that one holder has serve every holder of that photo (`sharePixels()`): when a photo is pinned, taken as the reference, or arrives. `testWholePixelsServeEveryHolder`, `aReferenceGetsFullDetailWhenThereIsRoom`; `testBudgetHoldsInAnyOrder` checks it after each random step |
| 2, `heldChanged()` in `fail()` has no test | `aPinnedPhotoBesideOneThatFails`, the reviewer's probe |

None of the points that don't block was a matter of a line or two, so they stay as the review describes them. While the output is closed but keeps its pin, the reference can stay soft (note 5).

Sharing when a photo arrives was taken out later, and the whole `decode_tier` was run again: see "After batch 9".

What was taken out, once each:

```
taken out                                      failed
sharing when a photo is pinned                 testWholePixelsServeEveryHolder and random runs, 13 cases; aReferenceGetsFullDetailWhenThereIsRoom (pin the photo on screen)
sharing when a photo becomes the reference     testWholePixelsServeEveryHolder and random runs, 15 cases
heldChanged() in fail()                        aPinnedPhotoBesideOneThatFails
fail() ending a waiting copy (round 3)         aCopyEndsWithAFailedReload, 2 rows
```

Test output (Windows, offscreen):

```
monitor_output_tests  Totals: 72 passed, 0 failed, 2 skipped, 0 blacklisted, 2868ms
photo_canvas_tests    Totals: 26 passed, 0 failed, 0 skipped, 0 blacklisted, 5011ms
decode_tier_tests     Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 15899ms   (only the new cases and two older ones)
```

### After batch 9

`main` with batch 9 (`f2a0a39`) is merged; the one conflict was two include lines in `CMakeLists.txt`, and both stay. So was FAILED-OPEN-RACE (PR 84) at `0a04d83`; its approved version came later, see "After batch 10".

| Point | What was done |
| --- | --- |
| A photo refused while a stopped decoder ends | Every decoder the controller stops now goes through PR 84's `retire()`: the first step, full detail, the early full detail, pinned photos and prefetching. The first step and full detail both wait for the last of them and start once, when it has ended |
| The end doesn't come | The first step gives up after 5 s and says so, as in PR 84. Full detail waits on without a message, because the first step is on screen |
| Early full detail and pinned photos | Refused, they say nothing, as before. Full detail then follows the first step, and a pinned photo is tried again after a while |
| `photo_canvas_tests` wrote a pipeline cache to the account's folders | Under `ctest`, the per-test home of GATE-HERMETIC turns that cache off. A run by hand didn't have that, so the program now turns it off itself. After such a run, the old cache file had not been written again |

New test: `aStepWaitsForTheDecoderBeforeIt` in `decode_tier_tests`, for both decodes, when the old decoder ends and when it hangs. The test holds back the end, so nothing depends on speed. The one fixed wait (6 s) checks that nothing is said about full detail. A photo that failed is tried again only in a window that is shown, so that part stays with `failed_open_ui_tests`.

What was taken out, once each:

```
taken out                                               failed
the wait of the first step                              aStepWaitsForTheDecoderBeforeIt (the first step, 2 rows)
full detail waiting without a limit                     aStepWaitsForTheDecoderBeforeIt (full detail, and it hangs)
counting the decoder of the photo that was left         aStepWaitsForTheDecoderBeforeIt (the first step, 2 rows)
sharing when a photo arrives (round 4)                  testWholePixelsServeEveryHolder (photo) and random runs, 12 cases
```

Test output (Windows, offscreen, whole programs):

```
decode_tier_tests     Totals: 154 passed, 0 failed, 0 skipped, 0 blacklisted, 196401ms
failed_open_ui_tests  Totals: 91 passed, 0 failed, 0 skipped, 0 blacklisted, 374815ms
fs_watch_tests        Totals: 82 passed, 0 failed, 0 skipped, 0 blacklisted, 128056ms
late_baseline_tests   Totals: 6 passed, 0 failed, 0 skipped, 0 blacklisted, 3951ms
cache_tests           Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 17764ms
decode_client_tests   Totals: 26 passed, 0 failed, 0 skipped, 0 blacklisted, 17797ms
format_tests          Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted, 8530ms
reader_limits_tests   Totals: 72 passed, 0 failed, 0 skipped, 0 blacklisted, 3396ms
reference_pin_tests   Totals: 19 passed, 0 failed, 2 skipped, 0 blacklisted, 36654ms
window_slot_tests     Totals: 38 passed, 0 failed, 0 skipped, 0 blacklisted, 30902ms
photo_canvas_tests    Totals: 26 passed, 0 failed, 0 skipped, 0 blacklisted, 5596ms
monitor_output_tests  Totals: 72 passed, 0 failed, 2 skipped, 0 blacklisted, 3260ms
acceptance_tests      Totals: 21 passed, 0 failed, 0 skipped, 0 blacklisted, 11078ms
diagnostics_tests     Totals: 125 passed, 0 failed, 0 skipped, 0 blacklisted, 39470ms
```

**Speed of the merged code** against `main` at `f2a0a39`: from opening a generated JPEG to its pixels in the viewer controller. Gate lock held, performance cores, 6.4 GB free, all ways in alternation, one warm-up round and 10 that count. Medians in ms, lowest and highest in brackets. The photo is in the disk cache.

| Photo, view, settling time | First picture | Full detail |
| --- | --- | --- |
| **24 MP, `main`** | 342 (320-493) | 342 (320-493) |
| 24 MP, 2048, 150 ms | 166 (154-271) | 495 (476-759) |
| **24 MP, 2048, 75 ms** | 174 (159-242) | 424 (406-612) |
| 24 MP, 2048, 0 | 174 (163-267) | 404 (367-527) |
| 24 MP, 3840, 150 ms | 277 (242-366) | 554 (473-663) |
| **24 MP, 3840, 75 ms** | 260 (222-463) | 435 (386-709) |
| 24 MP, 3840, 0 | 280 (249-522) | 399 (366-726) |
| **61 MP, `main`** | 683 (663-1423) | 683 (663-1423) |
| 61 MP, 2048, 150 ms | 261 (248-683) | 900 (846-1697) |
| **61 MP, 2048, 75 ms** | 277 (242-490) | 854 (767-1508) |
| 61 MP, 2048, 0 | 280 (258-472) | 786 (735-1328) |
| 61 MP, 3840, 150 ms | 369 (345-445) | 1109 (995-1358) |
| **61 MP, 3840, 75 ms** | 378 (348-430) | 1064 (995-1333) |
| 61 MP, 3840, 0 | 391 (344-566) | 1180 (995-1441) |

- **Against `main`, at 75 ms:** the first picture comes 24 to 59 % sooner. Full detail comes later: 82 to 93 ms at 24 MP, 171 to 381 ms at 61 MP.
- **Against `main`, at 150 ms, which is what ships:** the first picture comes 19 to 62 % sooner. Full detail comes later: 153 to 212 ms at 24 MP, 217 to 426 ms at 61 MP.
- **75 ms was taken instead of 150 at first,** and taken back after the tapping was measured ("After batch 11"). Compared round by round, full detail comes 58 to 98 ms sooner (medians) in three of the four cases; at 61 MP in the 3840 view there is no clear difference. The first picture was later in 22 of 40 rounds and its median moved by -17 to +17 ms, so no delay shows, but one of a few ms can't be excluded.
- **0 was not taken:** the first picture was later in 28 of 40 rounds, by 9 to 24 ms (medians), and every step of a held key would start a full decode.
- **The price of 75 ms:** a held key still decodes first steps only, but tapping about six times a second starts a full decode for each photo. The older run above has 7.1 s of processor time for twenty such steps with 0, and 6.0 s with 150 ms. 75 ms was not measured there, but later: see "After batch 11".

- **61 MP in the 3840 view gains nothing from a shorter wait,** probably because both decodes together (242 + 39 MB) are over the 256 MiB limit, so they run one after the other. That is calculated, not looked at.
- **These numbers don't depend on how a stopped decoder is waited for** (PR 84): each run opens one photo in a fresh viewer and never leaves it.

The tests were run again at 75 ms: see "After batch 10".

### After batch 10

Merged, in this order:

| What | Commit | Conflicts |
| --- | --- | --- |
| FAILED-OPEN-RACE (PR 84), approved | `6c9791ee451224d496dfea71cc72b4ebcc931349` | see the merge commit `34aaf901` |
| Integration batch 10 | `0b3bdfe562ddb70904efe2b262b9fa841f5f04c6` | none |
| FORMAT-GAPS (PR 85), approved | `4196be2e741d406d209cec57bbdaf22705d48918` | `src/worker/main.cpp`: this branch's structure, with PR 85's `failDecode()` and `detail::transformation()`. `docs/SUPPORTED-CAPABILITIES.md`: both sides |

| Point | What was done |
| --- | --- |
| Every stop goes through `retire()`, and every decode ends the wait | As in PR 84, for all four clients. `cancel()` and `decode()` both call `stopWaiting()` |
| A photo that waits counts as busy | `decoding()` says so in one place, and everything that starts a decode asks it |
| Full detail refused for lack of room | It waits through `refineWhenAdmitted()`, without a limit and without a message |
| A file that changes after its size is announced | The three failures behind the decode go through `failDecode()`, for images and RAW previews, in both steps |
| The orientation of a PNG | Read with `detail::transformation()` before the size is announced, so both steps have it |

New tests:

| Test | What it covers |
| --- | --- |
| `aLateLookEndsTheWait` in `decode_tier_tests` | The watcher's first look comes while a photo waits, and it is read again. The old wait starts no second decoder |
| `tiersShowTheSamePicture`, PNG with orientation 6 | Size, place and colour of a turned PNG in both steps |
| `failedDecodeNamesTheNewRevision` in `fs_watch_tests`, "first step" rows | A file that is cut off, changed or not, in the first step too |
| `aStepWaitsForTheFullBesideIt` in `decode_tier_tests` | A photo waits for the full decode that ran beside the first step of the photo before it |

What was taken out, once each:

```
taken out                                               failed
stopWaiting() dropping the photo that waits             aLateLookEndsTheWait
the wait of the first step                              aStepWaitsForTheDecoderBeforeIt (the first step, 2 rows)
counting the full decode beside the first step          aStepWaitsForTheFullBesideIt
full detail waiting without a message                   aStepWaitsForTheDecoderBeforeIt (full detail, and it hangs)
the orientation of a PNG                                tiersShowTheSamePicture (PNG, orientation 6, Display P3)
failDecode() for a picture that can't be decoded        failedDecodeNamesTheNewRevision ("changed", 4 rows)
```

- **The first removal needs `stopWaiting()` itself.** `cancel()` and `decode()` both call it, so taking out one call alone is not expected to fail.
- **Two gaps showed up on the way.** `aLateLookEndsTheWait` first looked only once whether the watcher had started, and failed there with the first removal, which proved nothing; it waits for that now. The third removal had gone unnoticed, so `aStepWaitsForTheFullBesideIt` was added. Both removals were tried again after that.

Test output (Windows, offscreen, whole programs, performance cores, per-test home). `decode_tier_tests` ran again after the two gaps were closed; the others ran before that, and only that test file changed since:

```
decode_tier_tests     Totals: 157 passed, 0 failed, 0 skipped, 0 blacklisted, 338328ms
failed_open_ui_tests  Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted, 323373ms
late_baseline_tests   Totals: 6 passed, 0 failed, 0 skipped, 0 blacklisted, 2273ms
fs_watch_tests        Totals: 90 passed, 0 failed, 0 skipped, 0 blacklisted, 105481ms
format_tests          Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted, 11573ms
format_gaps_tests     Totals: 100 passed, 0 failed, 0 skipped, 0 blacklisted, 1279ms
format_fixture_tests  Totals: 192 passed, 0 failed, 0 skipped, 0 blacklisted, 16422ms
metadata_tests        Totals: 78 passed, 0 failed, 0 skipped, 0 blacklisted, 346ms
animation_tests       Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 851ms
cache_tests           Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 9036ms
decode_client_tests   Totals: 26 passed, 0 failed, 0 skipped, 0 blacklisted, 12661ms
reader_limits_tests   Totals: 72 passed, 0 failed, 0 skipped, 0 blacklisted, 4865ms
reference_pin_tests   Totals: 19 passed, 0 failed, 2 skipped, 0 blacklisted, 43615ms
window_slot_tests     Totals: 38 passed, 0 failed, 0 skipped, 0 blacklisted, 36092ms
photo_canvas_tests    Totals: 26 passed, 0 failed, 0 skipped, 0 blacklisted, 6255ms
monitor_output_tests  Totals: 72 passed, 0 failed, 2 skipped, 0 blacklisted, 3486ms
acceptance_tests      Totals: 21 passed, 0 failed, 0 skipped, 0 blacklisted, 15079ms
diagnostics_tests     Totals: 125 passed, 0 failed, 0 skipped, 0 blacklisted, 49438ms
```

### After batch 11

`main` at `a3df49fc` is merged, with batch 11 (`b336cac6`, which has PR 84 and PR 85) and PR 99. No conflicts.

**The settling time is 150 ms again.** Tapping was measured: 12 steps, one every 167 ms, through 13 copies of a generated JPEG, with four settling times in alternation. Gate lock held, performance cores, 9.3 GB free, one warm-up round and 7 that count.

| Photo, view, settling time | First pictures before the next tap, of 77 | First picture of the last photo, ms | Rounds in which that was later than with 150 ms | Full detail of the last photo, ms | Full decodes started in 12 steps |
| --- | --- | --- | --- | --- | --- |
| 24 MP, 2048, 75 ms | 25 | 175 (142-306) | 4 of 7 | 446 | 12 |
| 24 MP, 2048, 100 ms | 25 | 180 (161-303) | 2 of 7 | 480 | 7 |
| 24 MP, 2048, 125 ms | 31 | 161 (143-199) | 1 of 7 | 490 | 5 |
| **24 MP, 2048, 150 ms** | 37 | 182 (169-198) | | 522 | 1 |
| 24 MP, 3840, 75 ms | 0 | 308 (255-451) | 1 of 7 | 478 | 11 |
| 24 MP, 3840, 100 ms | 0 | 294 (276-430) | 3 of 7 | 512 | 7 |
| 24 MP, 3840, 125 ms | 0 | 273 (236-350) | 2 of 7 | 519 | 5 |
| **24 MP, 3840, 150 ms** | 0 | 331 (268-447) | | 593 | 2 |
| 61 MP, 2048, 75 ms | 0 | 316 (288-482) | 7 of 7 | 1157 | 12 |
| 61 MP, 2048, 100 ms | 0 | 299 (256-430) | 5 of 7 | 1126 | 9 |
| 61 MP, 2048, 125 ms | 0 | 280 (236-313) | 4 of 7 | 987 | 4 |
| **61 MP, 2048, 150 ms** | 0 | 268 (236-370) | | 992 | 2 |
| 61 MP, 3840, 75 ms | 0 | 399 (357-428) | 3 of 7 | 1172 | 12 |
| 61 MP, 3840, 100 ms | 0 | 406 (326-469) | 5 of 7 | 1144 | 9 |
| 61 MP, 3840, 125 ms | 0 | 426 (396-578) | 7 of 7 | 1218 | 5 |
| **61 MP, 3840, 150 ms** | 0 | 386 (368-407) | | 1148 | 2 |

Medians, lowest and highest in brackets. The last photo is the one the user stops at.

- **75 ms is slower,** so the rule excludes it: fewer photos appear while tapping (25 against 37), and the last one of 61 MP in the 2048 view came later in every round, by 64 ms (median).
- **100 and 125 ms are not clearly free of that either:** fewer photos in time (25 and 31), and in the 61 MP, 3840 case the last one was later in 5 and 7 of 7 rounds. With seven rounds the differences between neighbouring settings are uncertain, and some cases go the other way, mostly at 24 MP. 150 ms is the only one of the four without a sign of a delay in the first pictures.
- **What that costs:** full detail of a single photo comes later. "After batch 9" has 58 to 98 ms (medians) in three of four cases.

Test output with all of this merged and 150 ms (Windows, offscreen, whole programs, performance cores, per-test home):

```
decode_tier_tests     Totals: 157 passed, 0 failed, 0 skipped, 0 blacklisted, 250692ms
failed_open_ui_tests  Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted, 322005ms
late_baseline_tests   Totals: 6 passed, 0 failed, 0 skipped, 0 blacklisted, 2455ms
fs_watch_tests        Totals: 90 passed, 0 failed, 0 skipped, 0 blacklisted, 118174ms
cache_tests           Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 10339ms
decode_client_tests   Totals: 26 passed, 0 failed, 0 skipped, 0 blacklisted, 13088ms
format_tests          Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted, 10430ms
format_gaps_tests     Totals: 100 passed, 0 failed, 0 skipped, 0 blacklisted, 1365ms
reader_limits_tests   Totals: 72 passed, 0 failed, 0 skipped, 0 blacklisted, 4168ms
reference_pin_tests   Totals: 19 passed, 0 failed, 2 skipped, 0 blacklisted, 42664ms
window_slot_tests     Totals: 38 passed, 0 failed, 0 skipped, 0 blacklisted, 30090ms
photo_canvas_tests    Totals: 26 passed, 0 failed, 0 skipped, 0 blacklisted, 9719ms
monitor_output_tests  Totals: 72 passed, 0 failed, 2 skipped, 0 blacklisted, 3926ms
acceptance_tests      Totals: 21 passed, 0 failed, 0 skipped, 0 blacklisted, 10314ms
diagnostics_tests     Totals: 125 passed, 0 failed, 0 skipped, 0 blacklisted, 33444ms
```

`format_fixture_tests`, `metadata_tests` and `animation_tests` were not run again after batch 11, nor were the tests that batch 11 and PR 99 bring; the hosted `viewer` job runs them.

### After the fifth review

`docs/verification/D1A-REVIEW-R5.md` on `claude/review-d1a-r5` asked for one change at `852094b4`.

**The point:** a first step that is refused and starts again after a wait could lose the memory to its own full decode, because the timer of the first try was still running. The user then read that there isn't enough memory, over a good photo. `decode()` now stops that timer and forgets the first try before every step (`forgetEarly()`), and so does `cancel()`. The timer is a named one now, so there is never more than one.

New tests in `decode_tier_tests`:

| Test | What it covers |
| --- | --- |
| `theFullNeverGoesBeforeItsFirstStep` | The point above, from the reviewer's probe, for a first step refused beside a stopped decoder and beside a pinned photo that is being decoded. The test sets the timer off itself, so nothing depends on speed |
| `nothingStartsBesideAPhotoThatWaits` | While the photo on screen waits, a pinned photo and other jobs that end start nothing |
| `aFullInsteadOfAFailedStepWaits` | The first step fails and the whole photo has to wait: afterwards only that is decoded, not the failed step again |
| `tiersShowTheSamePicture`, 3 new rows | CMYK with and without Adobe's marker, and grey |

What was taken out, once each:

```
taken out                                           decode_tier_tests                                       failed_open_ui_tests
forgetting the first try before a first step        theFullNeverGoesBeforeItsFirstStep (2 of 2)             not tried
decoding() counts a photo that waits                nothingStartsBesideAPhotoThatWaits                      not noticed
startHeld() yields to a photo that waits            nothingStartsBesideAPhotoThatWaits                      not noticed
the wait remembers its step                         aFullInsteadOfAFailedStepWaits                          not noticed
idle() looks at refinementPending                   nothingStartsBesideAPhotoThatWaits                      not noticed
decode() retires a live decoder itself              no test                                                 no test
```

- **The last one has no test because nothing gets there.** Every caller of `decode()` has stopped the decoder before, or asks `decoding()` first (by reading). With a program that ends itself at that line if a decoder is alive, `decode_tier_tests` passes whole (164). `failed_open_ui_tests` never ended itself there either, but that run is incomplete: the PC was busy, three tests of large photos ran into time limits, and the run was stopped after 560 s with 44 passed. The line stays as a safeguard.
- **No adaptive wait here.** It becomes its own task.

Test output:

```
decode_tier_tests     Totals: 164 passed, 0 failed, 0 skipped, 0 blacklisted, 286194ms   (the program with the extra stop in decode(), which never came)
new tests and rows    Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 14268ms     (the code as it is; with the older rows of tiersShowTheSamePicture)
```

- **The other programs were not run again on this PC with the code as it is.** All seven hosted jobs passed on `46439b03`, the last commit with code, `viewer` and `linux-viewer` with the full suite among them. The run itself is listed as cancelled, because it was cancelled when its jobs were done.

### After batch 13

Batch 13 at `3b15f713` is merged (`d3cef4eb`). The one conflict was in `src/worker/main.cpp`: this branch's structure stays, and the message about supported formats is batch 13's, with ICO.

**Icons and cursors** (`.ico`, `.cur`) needed nothing else. Both steps choose the picture through `selectFormat()`, which gives the reader the largest one only, and the limits are those of every format that the decoder doesn't scale by itself. New tests in `decode_tier_tests`, each for an icon and a cursor with a large picture between two small ones: two rows in `tiersShowTheSamePicture`, and `aSmallIconIsTheSameInBothSteps` for the usual size, pixel by pixel. All four cases fail if the decoder takes the first picture instead of the largest.

Test output on the merged code (Windows, offscreen, whole programs, performance cores, per-test home):

```
decode_tier_tests     Totals: 168 passed, 0 failed, 0 skipped, 0 blacklisted, 218980ms
failed_open_ui_tests  Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted, 269258ms
format_tests          Totals: 169 passed, 0 failed, 0 skipped, 0 blacklisted, 25323ms   (with the ICO tests)
format_fixture_tests  Totals: 192 passed, 0 failed, 0 skipped, 0 blacklisted, 32388ms
format_gaps_tests     Totals: 100 passed, 0 failed, 0 skipped, 0 blacklisted, 1928ms
reader_limits_tests   Totals: 72 passed, 0 failed, 0 skipped, 0 blacklisted, 8342ms
decode_client_tests   Totals: 26 passed, 0 failed, 0 skipped, 0 blacklisted, 17982ms
fs_watch_tests        Totals: 90 passed, 0 failed, 0 skipped, 0 blacklisted, 128302ms
cache_tests           Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 10302ms
```

The hosted jobs have not run on this merge; they run once, on batch 14's head.

### Failure and cancellation cases covered

Those of part 1 with the ladder on, and: thirty quick steps that start no full decode, side by side and one after the other; a step while both decodes run; a full decode that fails beside its first step; no memory for both, or only for the first step, and memory that comes back; a copy that waits while the user moves on, while full detail fails, and while the file is checked again; a result that is still being copied when its photo is gone.

### Decisions taken

- **150 ms settling time.** 75 ms was tried after batch 9 and taken back by the lead's rule: a shorter wait is taken only if it doesn't delay the first picture, and while somebody taps, it does ("After batch 11" has the numbers). 150 ms covers a held key and quick tapping, and full detail still comes 21 to 28 % sooner than one after the other in the 3840 view, compared across two runs. 250 ms would also cover four steps a second and save about 15 % of the processor time there, but costs 84 to 166 ms on every photo.
- **RAW in two steps,** both labelled `preview`. At 45 MP the first step is there 292 ms (3840) and 503 ms (2048) sooner than the whole preview was before.
- **The full picture is not drawn until it is needed.** Drawing it at once would change the edges a little on every photo at rest, for no more detail.
- **Quick copies stay where they were.** Up to 8 MiB are copied on the interface thread.

### Open questions for the lead

None.

### Known limits and unverified

- **Part 1's decoder still has the shift of up to a pixel,** so the ladder must stay off until this part is merged.
- **The speeds are for generated JPEG files of 24 and 61 MP** that are in the disk cache already.
- **Tapping six times a second is faster than the first pictures of large photos.** In three of the four cases that were measured, none came before the next tap, with any settling time. Whether that feels right needs a person.
- **Only a person can check:** the swap on real monitors with display scaling, and moving the window between two monitors of different density. All pictures here were drawn off screen. Real camera files, a hard disk and a network drive were not tried either.
- The full suite and the gate were not run here.
