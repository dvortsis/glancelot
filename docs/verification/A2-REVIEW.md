# A2 review: photo metadata, parts 1 and 2

- **Reviewer:** a fresh session that implemented none of it
- **Reviewed:** `git diff a3df49fc 6cd3328d`. Part 1 is PR 101 at `7889637f`. Part 2 is PR 104 at `6cd3328d`.
- **Not reviewed:** part 3 (`claude/a2-background`), and the fixes that were pushed to both branches during this review (up to `a75f6e7f` and `5bb116e4`). The missing time limit on SSDs is left out on purpose, because part 3 adds it.

## Verdicts

| Part | Verdict | Because of |
| --- | --- | --- |
| 1, PR 101 at `7889637f` | **CHANGES REQUIRED** | findings 1 and 2 |
| 2, PR 104 at `6cd3328d` | **CHANGES REQUIRED** | it contains part 1, and opening the grid is enough to reach finding 2 |

`fresh-review` was not posted. The pushed fixes for finding 2 change how reads are admitted, so they aren't mechanical and need a new fresh reviewer.

## Blocking

### 1. EXIF overwrites the real size of a PNG or WebP picture (part 1, reproduced)

`readTiff` writes the tags ImageWidth and ImageLength (0x0100, 0x0101) into `found.width` and `found.height`. In a JPEG the frame comes later and corrects them. In a PNG `eXIf` follows `IHDR`, and in a WebP file `EXIF` follows `VP8X`, so the EXIF values win. After a photo was resized or converted they can be out of date, and then the order by dimensions and the pixel roles are wrong.

A picture of 400 x 300 whose EXIF says 7 x 9:

```
PASS   : ra2_exifDoesNotSizeAPicture(jpeg)
FAIL!  : ra2_exifDoesNotSizeAPicture(png) Compared values are not the same
   Actual   : QSize(7x9)
   Expected : QSize(400x300)
FAIL!  : ra2_exifDoesNotSizeAPicture(webp) Compared values are not the same
   Actual   : QSize(7x9)
   Expected : QSize(400x300)
```

Wanted: only a TIFF file takes its size from these tags, with test rows for PNG and WebP.

### 2. One hung read stops thumbnails on other drives (parts 1 and 2, reproduced)

`ReadTurn` lets other folders go on when a read is overdue, but the hung read keeps its `IoScheduler` lease. `tryAdmit` counts background jobs over all drives, and allows one for a path that isn't an SSD. So one read that hangs on a network share refuses every thumbnail and every metadata read on a hard disk or another share until the system gives up. The author's two hung-read tests set both folders to SSD, so they don't see it.

One read hangs on a network folder, with the overdue limit at 50 ms. Then a thumbnail is requested for another drive:

```
FAIL!  : ra2_aHungReadLeavesOtherDrivesAlone(hard disk) (a thumbnail on the other drive is refused for 3 s while the read hangs)
FAIL!  : ra2_aHungReadLeavesOtherDrivesAlone(another share) (a thumbnail on the other drive is refused for 3 s while the read hangs)
PASS   : ra2_aHungReadLeavesOtherDrivesAlone(ssd)
```

Wanted: an overdue read gives its lease back, as it already gives up its turn, with a test on folders that aren't on an SSD.

## For part 3

3. **The wait for another pass has no time limit** (from reading). `readSortKeys` waits for `!pass->running` until it is cancelled, and a pass checks its own deadline only between files. "A landing waits at most 4 s" and "a step never waits" can't be built on this wait. `FolderPass::files` also belongs to the running pass alone, so a second listing can't read a partial record while the pass goes on.
4. **Metadata doesn't give way to opening a photo** (from reading). `tryAdmit` refuses only `Prefetch` while a foreground job runs. A pass to the end of the folder makes this matter.
5. **`trimPasses` can drop the record of the open folder** (reproduced). With 60,000 unread files in the open folder and a lookahead into one of 50,000, the open folder's partial order changes at its next listing. With a small next folder it doesn't. `trimPasses` can also drop a record that another listing waits for, and then two passes could run over one folder (from reading).
6. **The turn is held after the budget has ended** (from reading), while the loop goes through the remaining files.
7. **`requestAllMetadata` does 14 to 18 ms of GUI work at once for 100,000 rows** (measured three times, with other builds running). The limit is 8 ms. Nothing calls it yet, but A3, A4, A7 and C5 will.

## Not blocking

8. **Cache key.** The brief for this review names path, size, time and file index. The code and the frozen contract use path, size and modified time. A tool that changes the date taken but keeps size and modified time isn't noticed, also not with F5. The lead decides which of the two counts.
9. **Wording** (seen in the interface test). The status line says "Sorting by captured…" and "Sorted by captured.", where Settings and the button say "Date taken". The button's "Date" for the modified time is unclear beside "Date taken".
10. **The model doesn't renew its window when the filter changes** (part 2). In a model test, a new filter with as many matches left its photo `unrequested`. The shipped window did read it in the interface test, so users don't see this today.
11. **`requestMetadata` centres before it clamps** (part 2, reproduced). `requestMetadata(0, 5000)` in a folder of 6 photos reads none, and very large numbers overflow an `int`. Clamping to the listing first solves both.
12. **Photos that exist only in the cloud** (not checked). If a sync program shows online-only files as ordinary photos, a sort by date taken may download each one. The lead should decide whether the pass skips files that are marked that way.

## The author's three deviations from the contract

| Deviation | Opinion |
| --- | --- |
| Role values live only in the cache | Agreed. The contract should say that a row can return to `unrequested` without a signal. |
| `setSort` and `setIncludeHidden` don't stop the window's reads | Agreed. Results are found by path and revision, so they can't land on a wrong row. |
| A refused read tries again every 15 ms | Agreed. The wait ends on cancellation and doesn't depend on the GUI thread. |

## Tests

Windows, Release, MSVC, in build slots, on `6cd3328d`. Other builds ran at the same time.

| Run | Result |
| --- | --- |
| `meta_roles_tests` with the reviewer's probes | 94 passed, 7 failed. All 7 are probes named above; the author's tests all passed. |
| `meta_roles_ui_tests` with one probe | 4 passed, 0 failed |

- The interface probe changed the order while reads were held. The old order stayed until the keys were in. Selection and cursor stayed on the same photos, and the cursor stayed in view.
- Photos with equal dates, and photos without a date, had the same natural order in the grid, in `listDirectory` and in traversal, in both directions (40 photos).
- `theGuiThreadKeepsItsBudget`: 4.45 ms at best (6.90, 4.45, 5.31), under the limit of 8 ms.

### Mutations

Each was built and run against the author's `meta_roles` tests alone. One of eight was caught.

| Change | Result |
| --- | --- |
| Queued rows stay held although the definitive order is there | caught by `aQuickFolderShowsOneOrderOnly` |
| The grid breaks ties by nothing instead of by name | **not caught**; the reviewer's tie probe catches it |
| The window uses a file that changed while it was read | **not caught** |
| A cancelled listing loses the permission to go on | **not caught** |
| A refused thumbnail doesn't get the next turn | **not caught** |
| Folder records are never trimmed | **not caught** |
| WebP chunks of odd length aren't padded | **not caught** |
| No second look at the folder's own copy of size and time | **not caught** |

The first two missing tests matter most. The contract asks for ties by natural name in every listing, and for a changed file to be discarded. Please add those two with the fixes.

## Interface

application-interface-design and layout-spacing were read. The Settings list and the button reuse the existing components and add no new layout. Large text, narrow windows and a screen reader were checked only by reading the code.

## Not verified

- `perf_enum`, `perf_enum_ui`, `directory_model`, `navigation` and the other suites were not run here. The author's results are in the handoff.
- Neither reviewed head has a finished hosted `viewer` or `linux-viewer` job, because the later runs were cancelled. Nothing was checked on Linux.
- Real network drives, hard disks and cloud folders. The tests only simulate drive types.
- Findings marked "from reading" have no test.
