# D1A review, round 4: PR 69, the fixes after round 3 and the merge of `main`

**Verdict: CHANGES REQUIRED** (two small points)

| | |
| --- | --- |
| Reviewed | `3f93aaa4d6cfae313c54571c6c65469d7347e4cb..bf46dc5022fc74ddda08d82e3afa438abb565acf`, without `main`'s own content |
| Merge | `9e6e3d58d32db623b914d29ec2d7e81160284e84`, second parent `32cd4c58fd659a088541aae50fd0bfe4d11887bb` (batch 7, with PR 55) |
| Reviewer | A fresh session with no part in the packet |
| Setup | Windows, MSVC 2022, Qt 6.8.3, offscreen, generated photos |

The merge is right. I read every conflict resolution and tried to break it with memory that comes and goes, files that change, and quick steps. I found no wrong or old picture, no scaled pixels on the clipboard, no error over a good photo, no crash and no lease left. Round 3's C2 is closed. C1 is closed except for one way in which the reference stays soft for good.

My probes and the switchable changes are in `D1A-REVIEW-R4-probes.patch`. It applies to the head with `git apply --ignore-whitespace` and also holds round 3's probes.

## Must be fixed

### 1. A reference stays soft after its own photo is pinned on the output

`src/app/display_manager.cpp`, `admitPin()` (from `:327`), called by `pinCurrentImage()`; and `src/app/viewer_controller.cpp:1152`.

Steps: the output is pinned to photo A (45 MP). The user goes on to B (45 MP) and opens it as the reference while B is still at its first step. B's full detail doesn't fit beside A, so the reference keeps its first step. That is right. Then the user pins B on the output. A goes, and there is room:

```
FAIL!  : r4RoomComesBack(pin the photo on screen) (the reference stays soft although there is room)
  mode pinned, output b.jpg, pinned b.jpg, reference 1024 wide, kept 173 of 256 MiB,
  status: The reference shows a smaller version of this photo. There isn't enough image memory for full detail.
  after a step to the next photo: still soft
```

- **Cause.** `admitPin()` puts B's full pixels on the output but doesn't give them to the reference. `startHeld()` skips the reference, because it is the photo on screen. After a step, `scaledHeld()` counts B's pixels twice, once for the pin and once for the reference, and says that there is no room.
- **Why it matters.** The message is wrong, because the output already holds the full pixels and sharing them costs nothing. The lead's rule is that such a photo gets sharp when there is room. The handoff says that it does ("When room is freed ... it gets the full detail by itself").
- **How often.** Two photos that need more than 256 MiB together, so from about 34 MP each. A random run on the display manager alone (60 seeds of 500 steps) reached the same state in 3 seeds.
- **Way out for the user:** open the photo and pin the reference again.

Suggestion: after the swap in `admitPin()`, give the new pixels to every holder of the same photo, as `enforceBudget()` does. The probe above can become the test.

Unpinning, mirror, compare, and going on to another photo and then unpinning all bring full detail back.

### 2. Nothing tests that a pinned photo gets its full detail while the next photo can't be opened

`src/app/viewer_controller.cpp:881`, `heldChanged()` in `fail()`. The merge moved this line into PR 55's `fail()`. The code is right. Without the line:

```
FAIL!  : DecodeTierTests::r4PinnedPhotoBesideABrokenOne() 'bench.referenceIsWhole()' returned FALSE. (the pinned photo stays soft)
```

All cases of the author's `decode_tier` still pass:

```
Totals: 143 passed, 0 failed, 0 skipped, 0 blacklisted, 156503ms
```

Suggestion: take the probe `r4PinnedPhotoBesideABrokenOne` as it is.

## The questions

**1. The merge.** The decode beside the first step and the one for a pinned photo use the strict memory number, in the check before they start and in the one inside. The steps that show the opened photo use the larger one. What I tried:

| Case | Result |
| --- | --- |
| Memory of four sizes that changes at random, with steps, pins, copies, rewritten files and a window that hides; 8 runs of 90 actions, half of them side by side | The right photo or an error each time. When memory came back, the photo and the reference were whole after 2.3 s at most. No decoder started afterwards, and no lease was left |
| Real decoder, 8 photos of 48 and of 67 MP, a busy PC, steps 60, 200, 250, 350, 500 and 900 ms apart | 0 errors; the last photo was whole at most 1 s after the last step |
| The file changes, is damaged or is deleted between the two steps, in turn and side by side | The new version; the old picture with the message; the next photo |
| Full detail refused, the window hidden, then room | Read once, then whole |
| A photo that changes on disk with no memory at all, then room | The old picture with the message, then the new version by itself |
| Photos of 100 MP as reference and pin | They stay at the first step, nothing is lost, no decoder is started again and again |

**2. C1 and C2.** The four cases of C1 pass (`r3ReferenceKeepsItsFirstStep`, 213 of 256 MiB). The budget held in 100 random runs, 40 with round 3's steps and 60 with mine. The case left is point 1. Both protections of C2 are noticed now.

**3. A copy after a failed reload.** Nothing reached the clipboard later, and the message came once, also when the reload failed for memory.

**4. Changes of my own,** one at a time. They ran against the matching test cases, not whole programs, except `heldChanged()`, which ran against all of `decode_tier`.

| Taken out or changed | Result |
| --- | --- |
| The canvas tries again by itself | noticed |
| The memory of a refused texture is given back | noticed |
| Prefetching asks as the opened photo | noticed |
| A refused open waits for a visible window | noticed |
| Each refused photo starts at 2 s | noticed |
| `show()` notes which file is on screen | noticed, 2 cases |
| A second read that ends without a picture is told | noticed |
| A good read ends the second-read state | noticed |
| The decoder of a pinned photo counts four times | noticed |
| A copy goes on waiting after a quiet check fails | noticed |
| `fail()` ends a waiting copy (open in the handoff) | noticed, 3 rows |
| `heldChanged()` in `fail()` | **not noticed**, point 2 |
| "Nothing was copied" when a reload fails (`:895`) | not noticed, note 2 |
| Full detail whose copy out of the buffer failed is tried again | not noticed; no test can make that copy fail (PR 55 has the same gap) |
| `shownBucket` and `shownToken` cleared with the canvas | not noticed; by reading, nothing depends on them there |
| The two new `firstStep()` guards for a pin and a comparison | not noticed; by reading, the case can't come up while no photo is larger than the budget |

**Fixed sleeps:** none added. **Grant:** no file that the packet didn't already change. **Running time:** `decode_tier` 136 s of 600 s allowed, `failed_open_ui` 198 s of 700 s.

**Wrong claim in the handoff:** the sentence quoted in point 1.

**5. The programs the author didn't run** pass, see below.

## Not blocking

1. **Full detail that fails for a reason other than memory isn't tried again,** not by zooming either, only by opening the photo again or when the file changes. I tried a decoder that stops and one that takes too long. The contract says so ("Full fails or is refused after Fit is shown"). It differs from PR 55 in one narrow case: a photo that changed on disk was read again after a time limit. Now its first step appears, and full detail stays away.
2. **The message for a copy that ends with a failed reload** has no test of its own at `:895`. The test for it also passes without that line. Only the message depends on it.
3. **If the first step never ends while full detail is ready,** the time limit shows an error and drops the finished photo. The contract says that a failed first step goes on to full detail.
4. **A 100 MP photo says "the photo could not be read in full detail"** instead of that it is too large. D1B has that subject.
5. **Closing the output keeps its pinned photo in memory,** so the reference stays soft until the pin is released. When the output is opened again in that state, by reading its photo can be missing. This part of the code isn't changed by the packet.
6. **A reference that is already whole can go when its own photo is opened again** (seed 57). The new decode is a second copy, and two copies don't fit. This is the older rule that a reference gives way to the photo on screen, with its notice, and not the loss of a first step. By reading, `main` drops a whole reference in the same way when nothing else holds its pixels. Sharing the pixels of the same photo would avoid it.

**Known failure on `main`, not from this PR:** `largePhotosOpenReloadAndFollowEachOther` in `failed_open_ui` fails at times in the hosted `linux-viewer` job. The lead reports the same failure on `main` at `32cd4c5` and handles it as FAILED-OPEN-RACE. It passed here on Windows.

## What I ran

The unmodified head:

```
decode_tier_tests              Totals: 143 passed, 0 failed, 0 skipped, 0 blacklisted, 135833ms
photo_canvas_tests             Totals: 26 passed, 0 failed, 0 skipped, 0 blacklisted, 5274ms
monitor_output_tests           Totals: 69 passed, 0 failed, 2 skipped, 0 blacklisted, 2852ms
failed_open_ui_tests           Totals: 88 passed, 0 failed, 0 skipped, 0 blacklisted, 198303ms
own_plugins_tests              Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 31247ms
perf_enum_tests                Totals: 35 passed, 0 failed, 0 skipped, 0 blacklisted, 33644ms
translation_coverage_ui_tests  Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 26980ms
command_handlers_ui_tests      Totals: 35 passed, 0 failed, 0 skipped, 0 blacklisted, 63681ms
```

With my patch and nothing switched on:

```
r4RandomMemory     Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 143411ms
r4LargeSteps       Totals: 4 passed, 0 failed, 0 skipped, 0 blacklisted, 90569ms
r4BetweenTheSteps  Totals: 8 passed, 0 failed, 0 skipped, 0 blacklisted, 12087ms
random holders     Totals: 102 passed, 5 failed   (point 1: 3; note 5: 1; note 6: 1)
r4RoomComesBack    2 of 7 rows failed             (point 1; note 5)
```

```
r3CopyAfterAChange, r3CopyAfterAFailedReload, r3CopyAndTheCache, probeStaleEarlyFull,
r3ReferenceBesideAnotherHolder, r4PinnedPhotoBesideABrokenOne
                   Totals: 14 passed, 0 failed, 0 skipped, 0 blacklisted, 18085ms
```

## Unverified

- Round 3's random steps and its real-decoder probe were not run again after the merge.
- A real shortage of memory; the figures were set by the test hook.
- A graphics card that is really full, two real monitors, a hard disk, network drives, real camera files.
- Speed, which follows separately.
- The hosted Windows `viewer` job had not passed on this head when this was written. Linux on this PC, the full suite and the gate were not run.
