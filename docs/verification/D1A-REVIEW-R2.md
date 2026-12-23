# D1A review, round 2: PR 67 (fixes) and PR 69 (window size first)

| Pull request | Verdict | Reviewed |
| --- | --- | --- |
| **PR 67**, groundwork | **APPROVED** | fix diff `b82a48d6cd7cb9d0cb430d250961c0cd8720838c..8a5ef4946ddcf220a1e5f7a40fb37e4f73afff27` |
| **PR 69**, first step on | **CHANGES REQUIRED** | `8a5ef4946ddcf220a1e5f7a40fb37e4f73afff27..a983b2dcf9b2665c70a8e42327364e5693e341ae`, in full |

Fresh reviewer, no part in the packet. Windows, MSVC 2022, Qt 6.8.3, offscreen, generated photos only. My probes and the switchable mutations are in `D1A-REVIEW-R2-probes.patch`, which applies to PR 69's head.

I found no wrong or stale picture in PR 69 in normal use. What blocks it: a pinned photo that is lost or stays soft at 61 MP, a rule for hard disks that doesn't work with the default setting, and two protections against wrong pixels that no test guards.

## PR 69: must be fixed

### B1. A photo pinned early is lost when its own full detail arrives (from about 55 MP)

`src/app/display_manager.cpp:744-746`. `updatePhoto` calls `enforceBudget()` before `refineHolders()`. At that moment the pin still holds the scaled pixels, so they count beside the whole photo. Together they pass the image budget of 256 MiB, although the pin would share the whole photo's pixels one line later.

At a 3840 view, a 61 MP photo (9504 by 6336) needs 229.7 MiB and its first step 42.7 MiB:

```
FAIL!  : probePinSurvivesItsOwnFull(61 MP, view 3840) ... (notices 1, reference 0 x 0)
FAIL!  : probePinnedOutputAndItsOwnFull() ... (the pinned output stays scaled: Output keeps its pinned photo: the newer photo doesn't fit in image memory.)
```

- **Reference window:** it loses its photo about a second after the user pinned it.
- **Pinned output:** it stays soft for as long as the photo is the current one, with a message about a "newer photo" that is the same photo.

The same photo pinned a moment later, in full, is kept (`probeControlPinOfAFull` passes). 45 MP at 3840 and 61 MP at a 1900 view pass too. The contract says that a pin taken at the first step refines when the full detail comes.

I tried calling `refineHolders()` before `enforceBudget()` as well: both probes and three existing tests about pins pass. Please add tests for both cases.

### B2. The rule for hard disks doesn't work with the default setting, and has no test

`src/app/viewer_controller.cpp:1187-1188`. Amendment 2 and the handoff say that the full decode doesn't run beside the first step on a hard disk. The code asks `profile()==Rotational`, which is the user's *setting*. Its default is Auto, and then the scheduler finds out the disk from the path. So on a detected hard disk both decoders read at once:

```
PASS   : probeHardDisk(setting: hard disk)
FAIL!  : probeHardDisk(setting: automatic, detected)   Actual (bench.overlaps): 1   Expected (0): 0
```

Ask `effectiveStorageType(file)` instead. With the condition removed altogether, the 51 client and viewer tests of `decode_tier_tests` still pass (82 passed with all rows). `setPathOverride` makes this testable without a hard disk. How much slower it is on a real one was not measured.

### B3. Two protections against wrong pixels have no working test

The code is right in both places. Taking the protection out is not noticed by those 51 tests, but gives a wrong picture:

| Taken out | With my probe |
| --- | --- |
| `earlyFull.reset()` in `cancel()` (`viewer_controller.cpp:741`) | **The next photo shows the pixels of the one before.** Its whole photo was ready and waited for its first step when the user went on. `takeEarlyFull` checks no generation, so this line is the only protection. `besideAStepAwayLeavesNothing` holds both decoders and never gets there. |
| `shownToken.isEmpty()` in `show()` (`viewer_controller.cpp:1104`) | If the file's identity can't be proven, the canvas goes on showing the first step's old contents. The handoff promises that the full picture replaces it at once. |

```
FAIL!  : probeStaleEarlyFull() ... (another file's pixels under this name)
FAIL!  : probeUnprovenFullIsAnotherPicture() ... (a canvas at rest would go on showing the old contents)
```

Both probes pass on the unchanged code and can be used as tests. A check of the generation in `takeEarlyFull` would also be good.

## PR 69: not blocking

1. **A scaled picture can be copied, in one rare case** (`viewer_controller.cpp:1798-1810`). Full detail was refused for memory, there is memory again, and the decoder can't be started at all. `retryDetail()` then returns true although the attempt has already ended, and the code falls through to the clipboard: 1024 pixels of a 4096 pixel photo, with "Copied image bitmap to clipboard." It needs a decoder that is missing or blocked. The rule is "never a scaled picture", so please fix it in the same round, by checking `shownBucket` again.
2. **A reference stays scaled while the output is held** or on its own timing (`display_manager.cpp:725` and `:729` return before `refineHolders()`), and `startHeld` skips it because it's the photo on screen. Zooming the reference doesn't help. It lasts until the output takes the photo or the user steps on. Shown at the level of `DisplayManager`.
3. **When PR 55 is merged,** `decodeHeld` needs the strict memory number too, not only the decode beside the first step. The handoff names only that one.
4. **"Nothing was copied: you moved to another photo first."** also appears when the same photo was loaded again, for example because its file changed.
5. **Three more mutations that weren't noticed:**
   - the decoder's exit held back until its picture is copied (`decode_client.cpp:109`). Without it, a finished picture is lost if its decoder dies at that moment. My probe shows it.
   - the other decoders counted in the memory check of a pinned photo (`viewer_controller.cpp:1048`).
   - swapping the sides of the correction for turned photos (`src/worker/main.cpp:219`). At 3997 by 2999 both sides have nearly the same correction. A size with one side divisible by 8, such as 4000 by 2999, would show it. My random sizes do (0.33 pixels).
6. A whole photo that waits for its first step is counted by no memory check once its decoder has ended. It's one photo at most, and short.
7. A decoder of the early whole photo that has delivered and never ends has no deadline any more. It blocks prefetching and pinned photos until the next step. One decoder behaved the same way before.
8. `DisplayManager` compares only the tier's rank, so it would take a scaled RAW preview after the whole one. The controller stops that earlier.

## PR 67: are the two findings closed?

- **B1, two decodes of one photo overlapped: closed.** The refresh now waits for every decoder that is still alive. At PR 67's own head, `aLateBaselineRefreshesWithoutGoingDown` passed 30 of 30 times, each in its own process, where 8 of 20 failed before. `aRefreshWaitsForADecoderThatHasDelivered` doesn't depend on luck, and passed 5 of 5. Without the wait, both fail (tried at PR 69's head, where the wait covers two decoders).
- **B2, open acceptance: closed together with PR 69.** The result that comes twice is tested here. The other items need the ladder, and are in PR 69 by name. The refinement of a pinned photo is there too, with the gap in B1 above. Nothing of that is active in PR 67 alone, where the ladder is off.
- **Smaller fixes:** a refusal no longer reaches a session started meanwhile, a line that is no object is refused, and so is a picture with its sides swapped. Each check was taken out once, at PR 69's head, and its test failed.
- **Merge `64cfe66`:** only `CMakeLists.txt` and `src/worker/main.cpp` conflicted. Both include lines are there. `diagnostics::Session` comes before the `QCoreApplication` and `setLibraryPaths` right after it, before anything is decoded. That is all `main` had changed in that file. Merge `7201e1e` in PR 69 only joins include lines.

PR 67 may be merged alone, but its decoder still has the shift that PR 69 corrects. The ladder stays off until then.

## What I ran

**The PRs' programs, unmodified:**

```
PR 69  decode_tier_tests    Totals: 111 passed, 0 failed, 0 skipped, 0 blacklisted, 124319ms
PR 69  photo_canvas_tests   Totals: 23 passed, 0 failed, 0 skipped, 0 blacklisted, 5542ms
PR 69  decode_client_tests  Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 12579ms
PR 69  cache_tests          Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 9087ms
PR 67  decode_tier_tests    Totals: 55 passed, 0 failed, 0 skipped, 0 blacklisted, 41835ms
PR 67  decode_client_tests  Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 14162ms
aLateBaselineRefreshesWithoutGoingDown   PR 69: 30 of 30   PR 67: 30 of 30
```

**The right picture.**

- 6 runs of 150 random steps with a scripted decoder: forward, back and direct opening, with decoders that crash in either step, a file without identity, rewritten files, and pins set and cleared. 1,400 pictures were shown. None had another file's colour, none went down a step, and no decoder or memory lease was left.
- 25 rounds with the real decoder and real files that were rewritten in another colour while stepping: the last picture was right each time.
- 30 rounds in which the decoder was killed while its picture was copied: the picture came first, then the exit.

**The swap.** 24 random sizes, all eight orientations, first steps of 512, 1024 and 2048 pixels: largest shift 0.027 pixels, flat colours within 1 of 255. In the output window, zoom, rotation, position and loupe stay in both halves of a comparison.

**Wrong use of scaled pixels.** Size, zoom and position use the photo's real size. The app has no histogram, print or pixel readout. Copying is the only way out for pixels (see item 1).

**The protocol.** Wrong tier, size, `final`, sides and version are refused, by the author's tests and by reading. The checks that round 1 covered with 32 hostile answers were not repeated.

**Mutations: 16, one at a time.** Nine were noticed:

| Taken out or changed | First test that failed |
| --- | --- |
| A refresh waits for the decoders before it | `aLateBaselineRefreshesWithoutGoingDown` |
| The sides of the picture are those admitted | `theClientChecksWhatTheWorkerSays` |
| A line must be an object | `aLineThatIsNoObjectIsRejected` |
| A refusal belongs to the session that asked | `aRefusalNeverReachesTheSessionStartedMeanwhile` |
| Same contents needed to keep the texture | `changedContentsShowAtOnce` |
| Same contents needed to refine a pin | `heldPhotosTakeOnlyTheirOwnPixels` |
| An equal result is dropped | `aResultThatComesTwiceIsDropped` |
| A zoomed canvas asks for more detail | `fullDetailRefusedForMemoryIsSaidAndTriedAgain` |
| A pin follows the photo on screen | `heldPhotosTakeOnlyTheirOwnPixels` |

Six were not noticed: B2, the two in B3, and the three in item 5. For those that concern the client or the viewer I ran all 51 client and viewer tests of `decode_tier_tests`; the one in the decoder ran against its position test. The sixteenth, the shortcut for the same photo in `PresentationWindow`, was run against `monitor_output_tests` and not noticed either. The code after it restores the same view, so it protects little.

**Speed**, real decoder, view 2048, ladder off and on in the same program (so not against `main`), medians of 7 in ms:

| Photo | Off | First step | Full detail |
| --- | --- | --- | --- |
| JPEG, 1.2 MP | 214 (196-230) | 219 (199-304) | 235 (215-348) |
| JPEG, 6 MP | 416 (249-446) | 243 (229-271) | 418 (405-462) |
| JPEG, 24 MP | 616 (572-716) | 415 (270-517) | 795 (671-898) |
| PNG, 6 MP | 490 (466-555) | 467 (456-490) | 489 (482-546) |

Other builds were running, so these only show the direction: small photos and PNG aren't noticeably slower, and large ones appear sooner and are complete later, as the handoff says.

**Scope, texts, waiting.** The changed files match the grant and the lead's answers. The three new texts are clear, except for item 4. No fixed sleeps beyond the marked ones.

## Unverified

- Speed against `main` on a quiet PC, and the handoff's exact numbers.
- A real hard disk, network drives, real camera files, and a second real monitor.
- The largest number of decoders alive at once. My random runs only counted them when a picture changed, and saw two.
- Linux was not run here. The hosted `linux-viewer`, Windows `viewer` and `ci-ok` jobs are green on both heads.
- The full suite and the gate, and the merge with PR 55.
