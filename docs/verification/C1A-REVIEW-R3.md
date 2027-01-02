# C1A review, round 3: the XMP sidecar engine

- **Verdict for PR 66: CHANGES REQUIRED** (three findings)
- **PR 68:** its CI lines are the ones approved in round 2, unchanged. No status is posted, because its head carries PR 66's code. See "PR 68".
- **Reviewed head, PR 66:** `879c4c2ad2141454d734b1195ffcca713678fcd6`
- **Fix diff:** `ac7fef59cd52697bf8bfc2b984a9c90ea44c2149..879c4c2ad2141454d734b1195ffcca713678fcd6`
- **Reviewed head, PR 68:** `1199644f4ab55d260de65e0076754d1150590173`
- **Date:** December 23, 2026. Fresh reviewer, local, Windows 11, MSVC 2022, Qt 6.8.3, Release. Other builds were running, so times are upper bounds.

The three findings of round 2 are closed as they were written. The new trial near a limit works wherever it runs. But one kind of document never gets it, it runs far too often for large files, and two of its conditions have no test.

## Blocking

### R3-1. A photo can still read as rejected when it can't be lifted, and `rewrite` can make such a rejection

`src/app/xmp_engine.cpp:179`: `tight` is set if one text is longer than 512 KiB. The comment at `:137` assumes that ending a rejection joins two texts. But it can remove several elements (`good`, also more than once, and `RatingBeforeReject`), and then three or more texts become one. None of them has to be over 512 KiB.

With 400 KiB of spaces before, between and after two elements:

```
rating -1, pick -1, good, RatingBeforeReject=4 (1229209 bytes)
  read: none flag=Reject stars=0 kept=4 conflict=0 edit=none
  stars=5  -> value-too-long
  None     -> value-too-long
  Pick     -> none

3 stars, not rejected, good twice (1229160 bytes)
  read: none flag=None stars=3 kept=0 conflict=0 edit=none
  Reject   -> none after=Reject
      then stars=5  -> value-too-long
      then None     -> value-too-long
```

In the second file the engine itself makes a rejection that neither stars nor "no flag" can end. No real sidecar looks like this. But it is the promise of this round (`editRefusal` "is always None" with `Flag::Reject`), and "delete rejected photos" relies on it.

**Fix:** count what the removals can really join, for example the text of a whole description, or the texts beside the removable elements. Add both files to the tests. The second one belongs in `rejectsOnlyWhatCanBeLifted`.

### R3-2. Reading a large rejected file takes about 6 to 12 times as long, and the slowest one takes 6.6 s

`:217`: `tight` is set from 1/16 of the budget for comparing names, which is far from the limit. Each trial then costs two edits, which are four more passes with digests.

Best times, `ac7fef5` -> `879c4c2`:

| File | Size | `read` | `rewrite` to rejected |
|---|---|---|---|
| a few KB, rejected | 3 KB | 0.145 -> 0.146 ms | 0.44 -> 0.44 ms |
| 200 settings, 50 history, rejected | 14 KB | 0.79 -> 0.83 ms | 2.6 -> 2.6 ms |
| 235 settings, 50 history, rejected | 15 KB | 0.97 -> **7.3 ms** | 3.1 -> 17 ms |
| 200 settings, 5000 history, 60 masks, rejected | 1.4 MB | 94 -> **676 ms** | 272 -> 1610 ms |
| 215 settings, 2000 history, 1000 masks, rejected | 1.4 MB | 85 -> **577 ms** | 233 -> 1223 ms |
| the same with 3 stars, not rejected | 1.4 MB | 85 -> 84 ms | 240 -> 723 ms |
| 250 longest prefixes, rejected | 7.4 MB | 408 -> 2385 ms | 965 -> 4776 ms |
| 199,998 elements, rejected | 5.4 MB | 555 -> **6589 ms** | 2479 -> 9720 ms |

The lead accepted about 1 s for the most hostile file. The files with masks are built to the shape Lightroom writes, not real ones, but such edits are plausible. An ordinary sidecar of a few KB is as fast as before.

The trial is bounded (two edits for `read`, at most four more for `rewrite`), and it can't call itself: `settled` calls `apply`, which never calls `settled`. It can be cancelled: the longest delay was 45 ms in `read` and 62 ms in `rewrite`. Peak memory was +29 and +38 MB.

**Fix:** set `tight` only when the limit can really be passed. Three more namespaces in scope add at most three comparisons for each element and attribute, plus a small constant for the tag that gets the new attributes. `screen()` can sum that exactly. By my arithmetic neither the files with masks nor the one with 199,998 elements would then be tried out. I didn't build this. The bound for attributes can be closer, too: a lift adds at most six.

### R3-3. Two protections have no test that can fail

| Broken | Tests that fail | What it protects |
|---|---|---|
| `:159`, the 4096 bytes of slack removed | **0** | a file just below 8 MiB. `size, no room` is exactly at the limit, where the white space alone is enough |
| `:1122`, `sameStem` removed, so only groups that contain the photo count | **0** | a photo that the full group itself left out |

Both change what the caller gets:

```
pick -1, 20 bytes below the size limit; stars=5 -> too-large
  shipped   None
  mutated   Reject
a photo that a full group left out: shipped incomplete=1; mutated incomplete=0
```

The code is right in both cases. One row each is enough.

## Not blocking

1. **"Pick" can fail on a file that reads as rejected**, although stars and "no flag" work. 22,000 empty `good` elements with a prefix of 180 bytes, 6.6 MB: `read` says Reject with `editRefusal` none, and Pick returns `too-large`, because every one of them gets the text `true`. It breaks the header's sentence, not the rule about lifting. Counting the growth of empty elements would close it.
2. **Attributes at the limit, for the lead's information.** A photo with only Lightroom's pick, without a rating, and with 254 to 256 attributes on that element no longer reads as rejected; with a rating it still does. A photo without any of the marks can't be rejected from 252 attributes on (`too-many-attributes`). Both follow from the decided rules.
3. Six more mutations survive, which I don't count as findings:
   - the budget for names at 1/2 instead of 1/16, attributes at 4 instead of 16 below the limit, prefixes at 8 instead of 64: by reading, still wide enough. This supports R3-2.
   - `2 * space` instead of `6 * space`: by reading it can miss a file that copies much white space, but I didn't find one where stars or "no flag" then fail. A row with less white space than `size, copied white space` would cover it.
   - `editRefusal` as `unsupported-form` also for files without a rejection.
   - the last check for a stop in `rewrite`.

## The questions of this round

**Is the claim complete?** No, see R3-1. My program compares the shipped `read` with a copy that always tries, then gives stars, "no flag" and Pick to every rejected file, and rejects every file and lifts it again. The documents have up to three descriptions, repeated marks as attributes and elements, long prefixes, padding, and sizes just below and at each limit; a few land past one and are refused.

```
documents 871, seed 202, 420029 ms
kind           docs   read reject hidden  HOLES |  starsNo   pickNo |   made  refus  starsNo   pickNo | plain-lost
attributes      195    195    128      1      0 |        0        0 |    193      2        0        0 | 0
comparisons       3      3      2      1      0 |        0        0 |      1      2        0        0 | 0
elements          3      3      3      0      0 |        0        0 |      3      0        0        0 | 0
plain           269    269    192      0      0 |        0        0 |    269      0        0        0 | 0
prefix          195    188    142      0      0 |        0        0 |    188      0        0        0 | 0
size              3      3      2      0      0 |        0        0 |      3      0        0        0 | 0
text            203    203    148      5      3 |        3        0 |    193     10        6        0 | 0
```

"HOLES" are files where the two disagree. All are R3-1. "starsNo" on the right are rejections that `rewrite` made and that couldn't be ended. The rows for size, comparisons and elements are only three documents each, because they are slow.

**Does a normal rejected file lose its rejection, or refuse one?** No: 0 of 269 plain documents ("plain-lost").

**The points of round 2**

| Point | State |
|---|---|
| R2-1, two subjects or two `rdf:RDF` | Closed: never rejected, always `conflicting` |
| The wider rule, that every rejection can be lifted | Open: R3-1 |
| R2-2, other raw formats and PSD | Closed, by reading; the list has every one that round 2 named |
| R2-3, two protections without a test | Closed, by reading; both have rows |
| Rejected plus stars, stars left alone, unliftable forms | As the lead decided. Breaking the label edit's part fails 21 tests |
| Safe refusals called defects | The cases of round 2 now have their limit's reason |
| A full group | The code is right; half of it is untested, R3-3 |

**Merge `d50dc40a2a5ff51e0d0fe2cc0da16280fde11b20`:** the one conflict was in `CMakeLists.txt`. Both include lines are kept, `XmpTests.cmake` and `DiagnosticsTests.cmake`. Right.

## What was run

The author's suite, unchanged: `Totals: 496 passed, 0 failed, 0 skipped, 0 blacklisted, 27601ms`. The configure step downloaded nothing.

Twelve mutations, each against the whole suite. Caught: the marks before an edit not settled (7 tests), the marks after it not settled (299), a label dropping the stars that are left (21). Not caught: the two in R3-3, the six above, and `member` removed from the full-group condition, which by reading `sameStem` covers. The sources were restored and match the reviewed head.

## PR 68

`git diff 879c4c2 1199644` touches only `.github/workflows/build.yml` and `cmake/SafetyTests.cmake`. The changed lines are identical to those approved in round 2 at `26cf376b0a56909ff3a4620f50f07e68f67d0baa`. **They stay APPROVED**, but the head needs PR 66's fix first.

The fuzz target does check that a rejection can be lifted, but CI limits its inputs to 8192 bytes, so it can't find R3-1.

## Unverified

- Real sidecars from Lightroom, Capture One or darktable.
- Linux, the full suite and the gate.
- The mutations in the handoff were not repeated.
- The suggested bound in R3-2.
