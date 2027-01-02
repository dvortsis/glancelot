# FAILED-OPEN-RACE handoff

- **Branch:** `claude/failed-open-race` from `main` at `ae63f05` (PR 84). `28e81ca` is the first version, `0a04d83` the head that was reviewed. The section "After the review" has what came later.
- **What the user sees:** a large photo no longer shows "There isn't enough free memory to open this photo" and then opens by itself two seconds later.

## Cause

An opened photo is decoded once the folder watcher has had its first look, or after 100 ms. If the first look comes later than that, the running decoder is stopped and a new one starts at once (EN-11). The same happens when a photo is opened again, or the user steps, while a decoder runs.

The stopped process keeps its share of the 256 MiB for decodes until it has really ended. For two photos of 48 MP that is more than there is, so the new decoder was refused. Since PR 55 that is reported, and the photo is tried again after 2 s.

## Fix

`viewer_controller.cpp` adds up the memory of the decoders that were stopped and have not ended, prefetching ones included. A photo that is refused by the decode limit waits if it has room without those shares. Each time a stopped decoder ends, the viewer looks whether there is room now, and decodes the photo at once if so. Nothing is reported.

- The decoder that was refused is stopped as well. Its end is the first look, so nothing waits if there is room already.
- A small decoder that hangs holds nothing up: the photo doesn't wait for it once its own size fits.
- If it wouldn't have room even then, something else holds the memory, and that is reported at once, as before (`theLargestPhotoWaitsForAThumbnail`).
- If room doesn't come within 5 s, that is reported too, and the tries of PR 55 go on.
- Another photo ends the wait.

## Files

`src/app/viewer_controller.cpp`, `tests/failed_open_ui_tests.cpp` (both granted) and this document. **Not in the grant:** one line in `src/app/decode_client.hpp`, `admitted()`, which tells how much a decoder holds. PR 69 has the same line.

## Tests

`aPhotoWaitsForTheDecoderBeforeIt` in `failed_open_ui_tests`: the first decoder's end is held back until the test lets it through, so nothing depends on speed. Rows: it ends; it hangs; another photo is opened meanwhile. Each also checks that no share of the memory is left behind.

`largePhotosOpenReloadAndFollowEachOther` now prints the message when it fails.

Fail-before, with the new tests and `viewer_controller.cpp` of `main`:

```
FAIL!  : FailedOpenUiTests::aPhotoWaitsForTheDecoderBeforeIt(it ends) Compared values are not the same
   Actual   (refusals.join(" | ")): "open-failed: There isn't enough free memory to open this photo. Close other programs, and it will open by itself."
   Expected (QString())           : ""
FAIL!  : FailedOpenUiTests::aPhotoWaitsForTheDecoderBeforeIt(it hangs)       (the same)
FAIL!  : FailedOpenUiTests::aPhotoWaitsForTheDecoderBeforeIt(another photo)  (the same)
Totals: 2 passed, 3 failed, 0 skipped, 0 blacklisted, 6536ms
```

With the first version of the fix:

```
failed_open_ui_tests  Totals: 91 passed, 0 failed, 0 skipped, 0 blacklisted, 227671ms
fs_watch_tests        Totals: 82 passed, 0 failed, 0 skipped, 0 blacklisted, 131297ms
late_baseline_tests   Totals: 6 passed, 0 failed, 0 skipped, 0 blacklisted, 1741ms
cache_tests           Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 9692ms
decode_client_tests   Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 1926ms
```

### After the review

`docs/verification/FAILED-OPEN-RACE-REVIEW.md` asked for changes at `0a04d83`.

| Point | What was done |
| --- | --- |
| 1, the wait was for every stopped decoder | It is for the memory now, see "Fix". `aSmallDecoderThatHangsHoldsNothingUp`: with a hanging small decoder the large photo opens when its own first decoder ends, without the 5 s running out; and a refusal because of a thumbnail is told without waiting |
| 2, a stopped prefetch | `aPhotoWaitsForTheNeighbourThatWasStopped` |
| 3, the 5 s after the wait has ended well | `aPhotoWaitsForTheDecoderBeforeIt (it ends)` checks that the timer is off |
| 4, the refused decoder is stopped | The same test checks that its process ends while the photo waits. Without the stop, the test fails because that end is reported as an error |
| 5, the 5 s after a change of photo | `aPhotoWaitsForTheDecoderBeforeIt (another photo)` checks that the timer is off |

The points that don't block stay as the review describes them.

What was taken out, once each:

```
taken out                                        failed
the look at the memory (waits for every one)     aSmallDecoderThatHangsHoldsNothingUp (room when the large one ends)
the check before waiting                         aSmallDecoderThatHangsHoldsNothingUp (no room, because of a thumbnail)
counting a stopped prefetch                      aPhotoWaitsForTheNeighbourThatWasStopped
the timer stops when the wait ends well          aPhotoWaitsForTheDecoderBeforeIt (it ends)
stopping the refused decoder                     aPhotoWaitsForTheDecoderBeforeIt (it ends; another photo)
the timer stops with another photo               aPhotoWaitsForTheDecoderBeforeIt (another photo)
```

Test output (Windows, offscreen, whole programs). The two new tests and their rows were also run five times in a row:

```
failed_open_ui_tests  Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted, 258599ms
fs_watch_tests        Totals: 82 passed, 0 failed, 0 skipped, 0 blacklisted, 111833ms
late_baseline_tests   Totals: 6 passed, 0 failed, 0 skipped, 0 blacklisted, 3056ms
cache_tests           Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 11364ms
decode_client_tests   Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 1931ms
```

## Decisions taken

- **5 s for a decoder that doesn't end.** There was no time limit for a stopped process that could be used. Without one, "Opening…" would stay forever if a process hangs on a drive that is gone.
- **The first look still restarts the decode** when the file has not changed. The viewer learns which version a decoder opened only when it delivers, so leaving it alone needs a second path for a change that is found afterwards. Left out, as the lead allowed; it needs its own row.

## Open questions for the lead

None.

## Unverified

- That the failures on hosted Linux are this race. Reproducing it on Windows gives an error in the same case, but the message of a hosted failure was never seen: the old test didn't print it. If the test fails there again, it now does.
- The full suite and the gate were not run here.
