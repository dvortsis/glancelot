# Integration batch 14: review

| Part | Head | Verdict |
| --- | --- | --- |
| A: PR 69 (D1A) after its approval at `3ed2d90d` | `441cc98d047be46723c36866739ec4ee5c63bf88` | **APPROVED** |
| B: `lead/integrate-14` | `f3cfa41bea83636b264604a1813002d7654c436e` | **APPROVED** |

Reviewer: a fresh session (Opus) that wrote none of this. Windows, MSVC 2022, Release, Qt 6.8.3, offscreen, generated files. Everything was built and run on the batch head.

Nothing blocks. There are three notes at the end.

## Part A: icons in both steps

**The merge `d3cef4eb`.** It has one conflict, in `src/worker/main.cpp`. Batch 13 had changed one line of that file, the message that now names ICO, and that line is in the result. The older block that was dropped checked the size, checked the 256 MiB limit and announced the size. `decodePhoto()` does all three with the same limits. Nothing is lost from either side.

**What batch 13 brought for icons, by reading:**

| Rule | Where it holds now |
| --- | --- |
| The first bytes choose the reader, and an icon's reader gets its largest picture only | `selectFormat()`. `decodePhoto()` calls it once, before the size is announced, for every tier |
| Both steps show the same picture | The tier plays no part in the choice, only in the target size. The chosen picture is a copy in memory, so a file that changes between the announcement and the decode can't switch it; the revision check then refuses the result |
| 32768 pixels a side, 256 MiB decoded | Checked on the largest picture's own size, before the announcement, and again if the viewer raises the request to full |
| 2048 by 2048 uncompressed, 1024 entries | In `largestIconPicture()`, unchanged |
| An icon is never turned | EXIF data is removed from the copy, and both `transformation()` and `readImage()` read the copy |
| Scaling | An icon is announced with `scales: false`. The viewer then decodes it once, in full, unless there is memory only for the smaller one |
| Lifetime | The copy belongs to the source, which is declared before the reader in `decodePhoto()` and `makeThumbnail()` |

The other callers of `selectFormat()` (thumbnails, metadata, animation frames, RAW previews) have batch 13's code. "Can't open this type of file" still matches the new message, because the viewer looks for "alpha supports".

**The tests in `eaaa6918`** are deterministic: generated pictures, the real decoder, waits with a 20 s deadline, no fixed sleeps. The largest picture is between two small ones, so neither the first nor the last can pass for it.

Two changes of my own to the decoder, against the four icon cases:

| Change | Result |
| --- | --- |
| The first picture is taken instead of the largest | All four fail |
| Only the first step (`fit`) takes the first picture, so the two steps choose differently | All four fail |

```
first picture, both steps:
FAIL!  : tiersShowTheSamePicture(icon with three pictures)    full.pixels.size() 48x48, expected 4000x3000
FAIL!  : tiersShowTheSamePicture(cursor with three pictures)  full.pixels.size() 48x48, expected 4000x3000
FAIL!  : aSmallIconIsTheSameInBothSteps(icon)                 full.pixels 48x48, expected 256x192
FAIL!  : aSmallIconIsTheSameInBothSteps(cursor)               full.pixels 48x48, expected 256x192
Totals: 2 passed, 4 failed, 0 skipped, 0 blacklisted, 1306ms

first picture, first step only:
FAIL!  : tiersShowTheSamePicture(icon with three pictures)    sourceWidth, sourceHeight 48x48, expected 4000x3000
FAIL!  : tiersShowTheSamePicture(cursor with three pictures)  sourceWidth, sourceHeight 48x48, expected 4000x3000
FAIL!  : aSmallIconIsTheSameInBothSteps(icon)                 fit.pixels 48x48, expected 256x192
FAIL!  : aSmallIconIsTheSameInBothSteps(cursor)               fit.pixels 48x48, expected 256x192
Totals: 2 passed, 4 failed, 0 skipped, 0 blacklisted, 1581ms

restored:
Totals: 6 passed, 0 failed, 0 skipped, 0 blacklisted, 2020ms
```

(Shortened: each failure on one line. The two passes are the setup and the cleanup.)

**Throwaway probes** (not committed), for paths that the new tests don't take:

```
PASS   : r14RaisedIcon(icon)
PASS   : r14RaisedIcon(cursor)
PASS   : r14RefusedOnBothSteps(largest over 256 MiB)     Image exceeds the 256 MiB decoded-image limit.
PASS   : r14RefusedOnBothSteps(largest over 32768)       Invalid or unsupported image dimensions.
PASS   : r14RefusedOnBothSteps(largest cut off)          This alpha supports JPEG, ... and ICO images.
PASS   : r14RefusedOnBothSteps(one without a size)       This alpha supports JPEG, ... and ICO images.
Totals: 8 passed, 0 failed, 0 skipped, 0 blacklisted, 2374ms
```

`r14RaisedIcon` asks for the first step and then raises it to full, as the viewer does for an icon that is larger than the view. `r14RefusedOnBothSteps` compares the two steps' refusals.

## Part B: the batch

- **Contents.** `f3cfa41b` is `0b60bfa4` + `441cc98d` + `f8eb9f72`, in two merges. `git show --remerge-diff` is empty for both: no conflict, and nothing added by hand.
- **Complete.** Each contribution has the same patch ID before and after its merge:

```
PR 69:  0b60bfa4...441cc98d  d33cec585784f725bae3dd64b69e1423bc29f651
        0b60bfa4..87e41b2d   d33cec585784f725bae3dd64b69e1423bc29f651
PR 100: 0b60bfa4...f8eb9f72  685602140203f29ced8ebe101d67fcab6de4f9e3
        87e41b2d..f3cfa41b   685602140203f29ced8ebe101d67fcab6de4f9e3
```

- **`main`.** What it has beyond PR 69's own merge of batch 13 (`3b15f713`) is under `docs/` only.
- **Approvals.** PR 100 is approved at exactly `f8eb9f72` (`B2-SLIM-B1-REVIEW.md`, round 3). PR 69 is approved at `3ed2d90d` (`D1A-REVIEW-R5.md`), and part A covers the rest.
- **No collision in meaning.** The two PRs have no file in common.
  - CMake: PR 69 adds one include and its file, and PR 100 changes no build file.
  - Contract headers: `operation_journal.hpp` is in the list of `contract_headers`, which passes.
  - Queue: it parses, with 194 rows and no ID twice.
  - `NO_QTEST`: batch 13's two entries are there. The new tests `decode_tier` and `photo_canvas` write result files, so they need no entry.
  - Translations: no entry is lost or there twice.

```
100% tests passed out of 7

copy_safety        Totals: 11 passed, 0 failed, 1 skipped, 0 blacklisted, 1423ms
operation_journal  Totals: 165 passed, 0 failed, 1 skipped, 0 blacklisted, 50289ms
format             Totals: 169 passed, 0 failed, 0 skipped, 0 blacklisted, 22142ms
contract_headers   Passed    0.09 sec
reader_limits      Totals: 72 passed, 0 failed, 0 skipped, 0 blacklisted, 4716ms
decode_client      Totals: 26 passed, 0 failed, 0 skipped, 0 blacklisted, 14629ms
decode_tier        Totals: 168 passed, 0 failed, 0 skipped, 0 blacklisted, 179681ms

100% tests passed out of 1

failed_open_ui     Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted, 216039ms
```

The two skipped cases can't run here: one needs the right to create symbolic links, the other exists only on POSIX.

## Findings

Blocking: none.

Notes, none of which has to be fixed for this batch:

1. **No committed test raises an icon's first step to full.** That is the usual path in the viewer for an icon larger than the view. PNG and scripted decoders cover the step itself, and my probe passes for icons. A line in `aSmallIconIsTheSameInBothSteps` or the rows of `tiersShowTheSamePicture` would keep it covered.
2. **Bookkeeping:** the queue row of D1A names PR 67 and its branch, not PR 69. PR 67's head is contained in PR 69 and so in this batch.
3. **Already on `main`, not from this batch:** the size limit in `testIconLargerThanItsDirectoryCanSay` (`format_tests`) is probably not what refuses its file. The test writes 30000 by 30000 into a PNG header without a new checksum and accepts any error. My probe did the same at first and got "Invalid or unsupported image dimensions" instead of the 256 MiB message; with a right checksum the limit answers. The limit works, as the probe above shows, but the test would pass without it. By reading, I didn't change that test.

## Not verified

- Linux, the hosted jobs and the full suite on these heads. The full gate on the batch head decides.
- `photo_canvas`, `cache`, `fs_watch` and `monitor_output` were not run here.
- Icons in the visible app. The decoder was driven directly.
