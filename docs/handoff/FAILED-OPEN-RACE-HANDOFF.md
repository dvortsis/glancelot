# FAILED-OPEN-RACE handoff

- **Branch:** `claude/failed-open-race` from `main` at `ae63f05` (PR 84). Code and tests as of `28e81ca`; what follows it only adds this document.
- **What the user sees:** a large photo no longer shows "There isn't enough free memory to open this photo" and then opens by itself two seconds later.

## Cause

An opened photo is decoded once the folder watcher has had its first look, or after 100 ms. If the first look comes later than that, the running decoder is stopped and a new one starts at once (EN-11). The same happens when a photo is opened again, or the user steps, while a decoder runs.

The stopped process keeps its share of the 256 MiB for decodes until it has really ended. For two photos of 48 MP that is more than there is, so the new decoder was refused. Since PR 55 that is reported, and the photo is tried again after 2 s.

## Fix

`viewer_controller.cpp` counts the decoders that were stopped and have not ended, prefetching ones included. A photo that is refused by the decode limit while there is one waits, and is decoded as soon as the last of them has ended. Nothing is reported.

- If it is refused again then, something else holds the memory, and that is reported as before (`theLargestPhotoWaitsForAThumbnail`).
- If the end doesn't come within 5 s, that is reported too, and the tries of PR 55 go on.
- Another photo ends the wait.

## Files

`src/app/viewer_controller.cpp`, `tests/failed_open_ui_tests.cpp` (both granted) and this document.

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

With the fix:

```
failed_open_ui_tests  Totals: 91 passed, 0 failed, 0 skipped, 0 blacklisted, 227671ms
fs_watch_tests        Totals: 82 passed, 0 failed, 0 skipped, 0 blacklisted, 131297ms
late_baseline_tests   Totals: 6 passed, 0 failed, 0 skipped, 0 blacklisted, 1741ms
cache_tests           Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 9692ms
decode_client_tests   Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 1926ms
```

## Decisions taken

- **5 s for a decoder that doesn't end.** There was no time limit for a stopped process that could be used. Without one, "Opening…" would stay forever if a process hangs on a drive that is gone.
- **The first look still restarts the decode** when the file has not changed. The viewer learns which version a decoder opened only when it delivers, so leaving it alone needs a second path for a change that is found afterwards. Left out, as the lead allowed; it needs its own row.

## Open questions for the lead

None.

## Unverified

- That the failures on hosted Linux are this race. Reproducing it on Windows gives an error in the same case, but the message of a hosted failure was never seen: the old test didn't print it. If the test fails there again, it now does.
- The full suite and the gate were not run here.
