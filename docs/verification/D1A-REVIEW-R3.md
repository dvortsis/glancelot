# D1A review, round 3: PR 69 (window size first), fixes after round 2

**Verdict: CHANGES REQUIRED**

Reviewed: `a983b2dcf9b2665c70a8e42327364e5693e341ae..3f93aaa4d6cfae313c54571c6c65469d7347e4cb`, the fix diff only. The head had not moved when this was written.

Fresh reviewer, no part in the packet. Windows, MSVC 2022, Qt 6.8.3, offscreen, generated photos only. My probes and the switchable mutations, together with round 2's, are in `D1A-REVIEW-R3-probes.patch`, which applies to the head above with `git apply --ignore-whitespace`.

Round 2's four points are closed as it described them. I found no wrong or stale picture, no scaled pixels on the clipboard, no blank canvas and no crash. Two things block: a reference window that still closes about a second after the user opened it, in a neighbouring case of B1, and two protections in the new canvas code that no test covers.

## Must be fixed

### C1. A reference pinned at the first step is lost when another photo holds the memory

`src/app/display_manager.cpp:290`, `:294` and `:308`; the test at `tests/monitor_output_tests.cpp:54` expects the loss.

The output keeps photo A, pinned or held. The user goes on to B and opens it as the reference while B is still at its first step. A and the first step of B fit, so the reference window opens. Then B's full detail comes, and A and B together don't fit in 256 MiB. The new photo is refused, and the reference goes with it. In the viewer, with two photos of 45 MP (8192 by 5464):

```
FAIL!  : r3ReferenceBesideAnotherHolder(output pinned, two of 45 MP, view 2048) ... (the reference was closed)
  notices 1, reference 0 wide, retained 170 MiB, status Output keeps its pinned photo: the newer photo doesn't fit in image memory.
FAIL!  : r3ReferenceBesideAnotherHolder(output held, two of 45 MP, view 2048) ... (the reference was closed)
  notices 1, reference 0 wide, retained 170 MiB, status Output holds its last photo: the latest photo doesn't fit in image memory.
(the same two at a view of 3840; two photos of 24 MP pass)
```

- **What the contract says:** "a reference pinned at Fit refines to Full when it arrives, and keeps Fit, labelled, when the budget refuses" (`docs/contracts/DECODE-TIER.md`, acceptance tests, and "Frames held elsewhere"). `refineHeld` already does that. `updatePhoto` doesn't.
- **What the user sees:** the window opens and closes again, with the advice to open the photo and pin it again. That is then refused. With the ladder off, pinning is refused at once and the message says what to do (`r3WithoutTheLadder`).
- **Not new in this diff:** the old order lost the reference here too (emulated with a switch at this head, not run at `a983b2d`), and round 2 didn't find it. But the new test now makes the loss the expected result.
- **How often:** any two photos that need more than 256 MiB together, so from about 34 MP each, with the output pinned, held, on its own timing or held after a folder change (`r3ReferenceKeepsItsFirstStep`, all four).

Suggestion: if the whole photo can't stay beside what the output keeps, the reference keeps its first step, as `essentialBytesWith` decides for `refineHeld`. A reference that is the first step of the arriving photo should then not be dropped to make room for that photo. Please change `testReferenceGoesWithTheFrameItShares` to expect the first step wherever it fits.

### C2. Two protections in the new canvas code have no test

`src/render/image_canvas.cpp`. The code is right in both places. All 24 tests of `photo_canvas_tests` pass without them:

| Taken out | What happens then (my probe) |
| --- | --- |
| `retryLater()` after a refused swap (`:145`) | The photo stays soft at 100% until the user moves the view, although there is room again. The handoff says that it tries again by itself. The author's test asks for every new frame itself, so it can't see this. |
| `admission->release(bytes)` when the graphics card refuses the texture (`:80`) | The memory of a texture that doesn't exist stays counted, and the full photo may never get in. |

`r3TriesAgainByItself(one canvas waits)` and `r3NoTextureFromTheCard` catch them and pass on the head. The first can be used as it is. The second needs a way to make the card refuse: my patch uses an environment variable, and a hook that only tests have would be better.

## The six questions

**1. Round 2's B1 to B4: closed.** Its probes in `decode_tier_tests` all pass at the head: 14 cases, and 6 runs of 150 random steps (1,780 pictures, no wrong colour, no step down, no decoder left). Its two failing probes in `monitor_output_tests` are now the author's own tests, and pass. The five protections of B3, each taken out once:

| Taken out | Test that failed |
| --- | --- |
| `earlyFull.reset()` in `cancel()` | `besideAStepAwayForgetsAFinishedFull`, "its first step takes long" |
| ... and the check in `takeEarlyFull` as well | the same test, both rows ("another file's pixels under this name") |
| `shownToken.isEmpty()` in `show()` | `anUnprovenFullIsAnotherPicture` |
| The exit waits for the copy | `aDecoderThatDiesDuringTheCopyDeliversFirst` |
| The other decoders count for a pinned photo | `aPinnedPhotoCountsTheOtherDecoders` |
| The sides of the correction are swapped | `aScaledDecodeStaysInPlace`, 4 rows, 0.47 pixels |

The condition for hard disks (`aHardDiskHasOneReader`, both rows) and the second check before copying (`aCopyWithoutADecoderLeavesTheClipboard`) were noticed too.

**2. The new order: no worse than the old one, but see C1 and note 1.** Where the old order kept the reference, the new one does too: sharing pixels only makes the sum smaller. I also ran 40 random sequences of 400 steps with pins, a held output, comparisons and budgets of one to three and a half photos. 8 of the 40 runs passed the budget. A run stops there, and all 8 had the same cause, which by reading `main` has as well (note 1). I can't rule out a second cause. Up to that point no holder had another photo's pixels.

**3. `takeEarlyFull`: correct.** The same photo loaded again with new contents, and quick steps away and back, never showed the old contents. With both protections out, both cases did. With only the new check out nothing changes, because `cancel()` comes first. That is a second lock on the same door, as the comment says.

**4. A waiting copy, and the canvas.**

- After the file changed, only the new contents were copied, one after the other and side by side. When the user goes on to another photo, also right after loading the same one again, nothing is copied. Without the comparison of the path, `aCopyThatNeverGetsFullDetailLeavesTheClipboard` fails. Two small gaps are in notes 2 and 3.
- While the full photo waits for room, the first step stayed on screen through 15 refused textures, a resize and zooming out. Another photo, no photo and another window replaced it at once, and the counted memory was right each time.

**5. The reference beside a held output: closed** for a held output, its own timing and a folder change, whenever both photos fit. Where they don't, C1 applies.

**6. Mutations of my own:** 14, one at a time, 10 noticed.

| Taken out or changed | Result |
| --- | --- |
| `refineHolders` on the normal way | `aPinSurvivesItsOwnFullDetail`, `testPinnedOutputTakesItsOwnFullDetail` |
| ... for a held output | `testReferenceTakesFullDetailBesideAWaitingOutput(held)` |
| ... for its own timing | the same test, `(own timing)` |
| Each of the two late `shedReference()` | `testReferenceGoesWithTheFrameItShares` |
| The path in `copyWaits` | `aCopyThatNeverGetsFullDetailLeavesTheClipboard` |
| `copyWaits` altogether | `aCopyWaitsForThePhotoThatIsLoadedAgain` |
| The first step's memory isn't given back after the swap | `zoomTakesTheFullPhoto` and one more |
| ... isn't taken again after a refusal | `aFullPhotoWithoutRoomYetLeavesTheScaledOne` |
| No second try with the first step's memory given back | the same test |
| `retryLater()`, and `release(bytes)` | **not noticed**, C2 |
| `fail()` forgets a waiting copy | not noticed by 29 viewer cases; only a message depends on it |
| `finishCopy()` for cached photos | not noticed; it never runs (note 3) |

## Not blocking

1. **The budget can still be passed by one photo,** by reading on `main` too. The same photo is pinned on the output and is the reference, the output then mirrors or compares, and the next photo comes. The pin goes, and the reference that shared its pixels stays: 341 MiB kept of 256 (`r3BudgetAfterAPinIsPushedOut`). One more `shedReference()` after `display_manager.cpp:300` would do. The handoff's sentence "so the budget still holds" isn't right for this case.
2. **A copy can outlive a failed load.** A copy waits, the same photo is loaded again, and the decoder ends without a picture. The status says "Decoder failed; the previous valid image is preserved." and nothing about the copy. When the photo loads later, the clipboard is overwritten without a new request (`r3CopyAfterAFailedReload`). It's the right photo in full detail. New in this diff: `fail()` clears the request, the branch in `handlers.exited` (`viewer_controller.cpp:1352`) doesn't.
3. **The new `finishCopy()` for cached photos never runs** (`viewer_controller.cpp:1383`): `cancel()` a few lines earlier has already dropped the request. So "next" in a folder with one photo, in a loop, still says "you moved to another photo first" (`r3CopyAndTheCache`). Nothing wrong is copied.
4. **Two canvases that share their memory and both wait:** only one tries again by itself, and the other stays soft until its view changes (`r3TriesAgainByItself(two canvases wait)`). The two halves of a comparison each have half the budget, so I found no way to get there except while a window moves.
5. **After ten tries nothing says that the photo is still soft.** Before, the canvas was blank and said why.
6. During the swap both textures exist for a moment, although only the larger one is counted.
7. `effectiveStorageType` asks Windows about the drive on the interface's thread, once per large photo. Prefetching already does the same.

## What I ran

The unmodified head:

```
photo_canvas_tests    Totals: 24 passed, 0 failed, 0 skipped, 0 blacklisted, 10113ms
monitor_output_tests  Totals: 44 passed, 0 failed, 2 skipped, 0 blacklisted, 3597ms
decode_tier_tests     Totals: 126 passed, 0 failed, 0 skipped, 0 blacklisted, 119185ms
```

With my patch, nothing switched on:

```
round 2's probes      Totals: 16 passed, 0 failed, 0 skipped, 0 blacklisted, 62266ms
round 2, random steps Totals: 8 passed, 0 failed, 0 skipped, 0 blacklisted, 242777ms
round 3, viewer       Totals: 11 passed, 5 failed   (C1: 4, note 2: 1)
round 3, canvas       Totals: 11 passed, 1 failed   (note 4)
round 3, output       Totals: 35 passed, 12 failed  (C1: 4, note 1: 8 random runs)
```

**Scope and texts.** No file outside those the packet already changed. No fixed sleeps in the diff. The hosted `viewer`, `linux-viewer`, `guard` and `ci-ok` jobs are green on the head. The handoff's numbers for the three programs above match. Its sentence about the budget is wrong (note 1), and its claim that the canvas tries again by itself is untested (C2) and doesn't hold for two waiting canvases (note 4).

## Unverified

- A real loss of the graphics device, and a card that is really full. Refusals were simulated.
- The case that another canvas takes the first step's memory in the middle of a refused swap (`image_canvas.cpp:82`). By reading, the canvas would be blank until there is room.
- Two real monitors, a real hard disk, network drives, real camera files.
- Speed. The author measures it again on a quiet PC.
- The other programs named in the handoff, round 2's probe of the output's view during a swap, Linux on this PC, the full suite, the gate, and the merge with PR 55.
