# D1A review, round 5: PR 69 after batches 9, 10 and 11

**Verdict: APPROVED at `3ed2d90d2aeaa9deb51d55515c6ef74b903d8616`,** see "Confirmation" at the end. At `852094b4` it was CHANGES REQUIRED (one point, a fix of about one line and a test), and the text up to there describes that head.

| | |
| --- | --- |
| Reviewed | Head `852094b40a57d4878e8b132383584c37c74e4e28`: what the PR changed since `827a882f`, without `main`'s own content |
| Method | The PR's diff against `ae63f055` at `827a882f` compared with its diff against `a3df49fc` at the head; every merge since then, resolved again and compared (`git show --remerge-diff`) |
| Reviewer | A fresh session with no part in the packet |
| Setup | Windows, MSVC 2022, Qt 6.8.3, offscreen, generated photos |

The conflict resolutions are right, and both steps show the same colours for every kind of JPEG I tried. But PR 84's wait and this PR's full decode beside the first step don't fit together in one case, and the user sees an error over a good photo.

`D1A-REVIEW-R5-probes.patch` holds my probes, the switchable changes (environment variable `R5`) and round 4's probes in `decode_tier_tests`. It applies to the head with `git apply --ignore-whitespace`.

## Must be fixed

### 1. After a wait, the full decode can take the memory of its own first step

`src/app/viewer_controller.cpp`, `decode()` and `startEarlyFull()`.

1. The user steps to a photo while the one before is being decoded in full. The first step of the new photo announces its size. `raiseToFull` sets `earlyWanted` and starts a timer for the full decode beside it.
2. The first step is refused, because the stopped decoder still holds its memory. The photo waits (PR 84).
3. The memory comes back, and the first step starts again. **`earlyWanted` and the timer of the first try are still there.**
4. The timer fires before the new first step has announced its size. `startEarlyFull()` finds a live first step and starts. It counts that step with 0 bytes, because nothing is admitted yet.
5. If the full decode is admitted first, the first step is refused. No stopped decoder is to blame now, so there is no wait. The user reads: "There isn't enough free memory to open this photo. Close other programs, and it will open by itself."

It takes two photos that don't fit in 256 MiB with a first step beside them, such as 61 MP in a 3840 view (241 + 45 MB).

With the order forced (`r5OldTimerAfterTheWait`), 3 of 3 runs:

```
the full decode started and was admitted before its first step: 1
told: open-failed: There isn't enough free memory to open this photo. Close other programs, and it will open by itself.
```

With the real decoder, 61 MP, 150 ms and no forced order (`r5HowOftenTheOldTimerWins`). Only the end of the stopped decoder was reported 0 to 60 ms late:

```
as it is   40 steps waited, in 30 of them the full decode started before its first step was admitted, 4 errors over a good photo
as it is, all cores busy   40 steps waited, in 0 of them ..., 0 errors
with the fix (all cores idle)   40 steps waited, in 0 of them ..., 0 errors over a good photo
```

- **How often in use:** rarely on this PC. In 180 ordinary steps through photos of 61 and 66 MP, no photo had to wait at all (`r5StepsOfRealLargePhotos`), because the stopped decoder ended in time. Once a photo does wait, one in ten failed here. PR 84 exists because of this kind of error on slower machines.
- **How it ends:** by reading, the photo is tried again after 2 s in a visible window. I didn't run that part.
- **Why no test sees it:** in the tests of the wait, the photo that waits is never one that gets a full decode beside its first step.
- **Same leftover, by reading:** a first step that is refused while a pinned photo is being decoded, and starts again when that has stopped (the `heldClient` branch of `handlers.failed`).

Suggestion: `decode()` forgets `earlyWanted` for a first step too, before it starts. The probe of the new decode sets it again. With that change (`R5=7`) the forced probe and all 157 cases of `decode_tier` pass. `r5OldTimerAfterTheWait` can become the test.

## The questions

**Merges.** `5b3275a3`, `34aaf901` and `ee058dc8` have conflicts in code. All are resolved correctly apart from point 1, which isn't a conflict in the text. The other merges have none in code.

**Async results.** Each session has its generation, and a stopped one delivers nothing. The shares of stopped decoders come back exactly once, also when the process has ended already. Round 4's probes, on the merged code:

| Probe | Result |
| --- | --- |
| Memory that comes and goes, with steps, pins, copies and rewritten files; 8 runs of 90 actions | The right photo each time, whole at the end, no lease left |
| Real decoder, 48 and 67 MP, busy PC, steps 60 to 900 ms apart | 0 errors |
| The file changes, is damaged or is deleted between the two steps | The new version; the old picture with the message; the next photo |
| Photos over 256 MiB | Refused; a scripted one keeps its first step, labelled as scaled |

**Colour and place.** Real decoder, first step at 1024 against full detail, sizes 4000x3000 and 3997x2999, orientation 1 and 6 (`r5ColourOfBothSteps`):

| JPEG | Largest difference in the middle of a patch, of 255 |
| --- | --- |
| CMYK with and without Adobe's marker, and with a broken profile | 0 |
| Grey, without a profile and with grey profiles of gamma 1.0, 1.8 and 2.2 | 0 |
| Display P3 and Adobe RGB | 1 |

A PNG, and anything else that isn't a JPEG, is decoded once in full, unless there is memory only for the smaller one.

**Pixel tools.** Copying waits for full detail or says that nothing was copied. Export writes a list of the selected files and reads no pixels. The app has no histogram or colour picker. Zooming past a scaled photo says so only when memory is short, as designed.

**Changes of my own,** one at a time, against all 157 cases of `decode_tier`:

| Taken out or changed | Result |
| --- | --- |
| The decoder uses Qt's orientation, which a PNG doesn't have | noticed |
| Refused full detail takes PR 84's wait with its limit and message | noticed |
| Every result may be applied | noticed, 2 cases |
| `decoding()` counts a photo that waits | **not noticed** |
| A pinned photo's decode waits for a photo that waits | **not noticed** |
| The wait remembers which step it was | **not noticed** |
| `decode()` retires a live decoder itself, so that its share is counted | **not noticed** |
| `idle()` looks at `refinementPending` | **not noticed** |

The code is right in all of them. `failed_open_ui_tests` was not run with these changes.

**Not looked at again in this round:** the comparison window, the filmstrip, animation and the slideshow's timer. No conflict resolution touches them, and `decode_tier` passes with its cases for the slideshow step, the reference and the pinned output. The reference was covered by round 4's probes too.

## The settling time

**75 ms is rightly excluded.** At 61 MP in the 2048 view the last photo came later in 7 of 7 rounds, and at 24 MP fewer photos appeared in time (25 of 77 against 37).

**For 150 ms against 100 or 125 ms the numbers are weak, as the handoff says itself.** Three of the four cases have no first picture before the next tap with any setting. At 24 MP in the 3840 view 150 ms has the latest last photo (331 against 273 to 308 ms). And 150 ms is what the others are compared with, so it can't show a delay of its own. It is still the safe choice.

**The test has one pace, a tap every 167 ms, just above the wait.** Whoever taps every 250 ms starts a full decode for each photo with 150 ms too (80 processes for 20 steps in the older table).

**An adaptive wait is a good follow-up, not a condition.** The clue is there already: how long the photo before was on screen. After more than about half a second, a short wait (75 ms) gives back the 58 to 98 ms. During quick tapping, 150 ms or even 250 ms saves more. To measure: taps at 125, 167, 250 and 400 ms, and the first tap after a pause, with more than seven rounds. Its test should set the clock and not wait.

## Not blocking

1. The five protections above have no test in `decode_tier`. The most useful one to add: a photo that waits, with a pinned photo that still needs its full detail.
2. The reference stays soft while the output is closed with its pin (`r4RoomComesBack`, "close the output"). That is note 5 of round 4, unchanged.
3. `aStepWaitsForTheDecoderBeforeIt` waits a fixed 6 s to see that nothing is said. The rules allow that (`sleep-ok`). Checking that the `endingWait` timer isn't running would be faster and stricter.
4. No row of `tiersShowTheSamePicture` covers CMYK or grey. My probe can fill that gap.

**Running time:** `decode_tier` took 150 s here and 250 to 338 s for the author, of 600 s allowed.

## What I ran

The unmodified head:

```
decode_tier_tests     Totals: 157 passed, 0 failed, 0 skipped, 0 blacklisted, 149990ms
```

Two programs built before my patch:

```
photo_canvas_tests    Totals: 26 passed, 0 failed, 0 skipped, 0 blacklisted, 23669ms
decode_client_tests   Totals: 26 passed, 0 failed, 0 skipped, 0 blacklisted, 19208ms
```

With my patch and nothing switched on:

```
failed_open_ui_tests       Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted, 272804ms
r5ColourOfBothSteps        36 rows passed
r5OldTimerAfterTheWait     Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 3384ms   (point 1; 3 of 3 runs)
round 4's probes           Totals: 29 passed, 1 failed, 0 skipped, 0 blacklisted, 279061ms   (note 2)
```

With the suggested fix:

```
decode_tier_tests          Totals: 157 passed, 0 failed, 0 skipped, 0 blacklisted, 186213ms
r5OldTimerAfterTheWait     Totals: 3 passed, 0 failed, 0 skipped, 0 blacklisted, 7725ms
r5HowOftenTheOldTimerWins  quiet: 0 errors in 40; with all cores busy it ran into QTest's limit of 5 minutes, so no result, and I did not look into why it took so long
```

## Unverified

- The other programs of the handoff were not run here.
- When this was written, the hosted `viewer` and `linux-viewer` jobs were still running on this head; `guard`, `fuzz-smoke` and both `core` jobs had passed. The handoff leaves `format_fixture_tests`, `metadata_tests`, `animation_tests` and the tests of batch 11 to them.
- The variant of point 1 with a pinned photo, by reading only.
- Real monitors, a hard disk, network drives, real camera files, and a real shortage of memory. The full suite, Linux on this PC and the gate were not run.

## Confirmation

**APPROVED** at `3ed2d90d2aeaa9deb51d55515c6ef74b903d8616`. Reviewed: `git diff 852094b4 3ed2d90d`, whose code ends at `46439b03e5d30fd41ec4e7a6f095b41d30946b34`; the last commit changes the handoff only.

**Point 1 is fixed.** `decode()` stops the one named timer and forgets `earlyWanted` before it starts a step, and `cancel()` does the same. My measurement with the real decoder and idle cores, in a build of this head that also held my review switches, all off:

```
40 steps waited, in 0 of them the full decode started before its first step was admitted, 0 errors over a good photo
```

**The other paths that used the timer,** by reading, with the tests that cover them:

| Path | Result |
| --- | --- |
| The same photo is checked again, or the watcher's first look comes late | `cancel()` stops the timer. The new first step sets it again when it announces its size, so side by side still works. With whole pixels on screen there is nothing to start |
| Zooming while a photo waits | It never touched the timer: `retryDetail()` asks `decoding()` first (`nothingStartsBesideAPhotoThatWaits` zooms the pinned photo) |
| Full detail after the first step | It has its own timer, which is unchanged. That step forgot `earlyWanted` before too |
| A step, a slideshow step, a tab switch, the same photo opened again | All three places that raise the generation call `cancel()` right after it. The timer now uses the current path and generation, and `startEarlyFull()` still compares the generation with `earlyWanted` |
| A photo that is renamed | Better than before: the timer held the old name |

**Taken out,** once each, against the three new tests and eight older ones about waits, side-by-side decodes, quick steps and the slideshow:

| Taken out | Failed |
| --- | --- |
| Forgetting the first try before a first step | `theFullNeverGoesBeforeItsFirstStep` (2 of 2) |
| `decoding()` counts a photo that waits | `nothingStartsBesideAPhotoThatWaits` |
| `startHeld()` yields to a photo that waits | `nothingStartsBesideAPhotoThatWaits` |
| The wait remembers its step | `aFullInsteadOfAFailedStepWaits` |
| Forgetting in `cancel()` | nothing. Harmless: the next `decode()` forgets too, and another photo has another generation |

**`decode()` retiring a live decoder: I agree with the author** that nothing gets there. Every caller has stopped the decoder, runs after it has ended, or asks `decoding()` first. I let that line write a file whenever a decoder was alive: none appeared in complete runs of `decode_tier_tests` and `failed_open_ui_tests`. The line may stay as a safeguard without a test.

The unmodified head. `failed_open_ui_tests` ran completely, in three parts; without the setup and cleanup that each part repeats, that is all 94:

```
decode_tier_tests           Totals: 164 passed, 0 failed, 0 skipped, 0 blacklisted, 214688ms
failed_open_ui_tests 1 of 3 Totals: 20 passed, 0 failed, 0 skipped, 0 blacklisted, 83835ms
failed_open_ui_tests 2 of 3 Totals: 51 passed, 0 failed, 0 skipped, 0 blacklisted, 83442ms
failed_open_ui_tests 3 of 3 Totals: 27 passed, 0 failed, 0 skipped, 0 blacklisted, 82989ms
```

**Hosted jobs on `46439b03`,** looked up one by one: `guard`, `fuzz-smoke`, both `core` jobs, `viewer`, `linux-viewer` and `ci-ok` succeeded. The run around them is listed as cancelled.

**The new tests** have no fixed sleep and set the order themselves. No file outside the grant was changed.

**Not measured again or not tried by me:** the same measurement with all cores busy, which gave no result in my earlier try with a fix in place (it ran into the test program's time limit); the new test sets that order itself, so it doesn't depend on load. The author's mutation of `idle()` is the author's own report.

**Hosted checks on the head itself:** none ran on `3ed2d90d`. The lead needs a green `ci-ok` on the commit that is merged.

**Still unverified:** real monitors, a hard disk, network drives, real camera files and a real shortage of memory; the full suite and the gate on this PC. The merge with batch 12, which the handoff expects to conflict in `src/worker/main.cpp`, needs its own look.
