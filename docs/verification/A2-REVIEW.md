# A2 review: photo metadata, parts 1 and 2

- **Reviewer:** a fresh session that implemented none of it
- **Reviewed:** `git diff a3df49fc 6cd3328d`. Part 1 is PR 101, head `7889637f`. Part 2 is PR 104, head `6cd3328d`.
- **Not reviewed:** part 3 (`claude/a2-background`). The missing time limit on SSDs is left out on purpose, because part 3 adds it.
- **Status:** findings from reading. Nothing has been built or run yet, so each finding is marked "from reading".

## Verdicts (provisional)

| Part | Verdict |
| --- | --- |
| 1, PR 101 | CHANGES REQUIRED (finding 1) |
| 2, PR 104 | CHANGES REQUIRED (finding 2, and it contains part 1) |

## Blocking

### 1. EXIF overwrites the real size of a PNG or WebP picture (part 1, from reading)

`readTiff` in `src/app/metadata_keys.cpp` writes the tags ImageWidth and ImageLength (0x0100, 0x0101) into `found.width` and `found.height`. In a JPEG the frame comes later and corrects them. In a PNG `eXIf` follows `IHDR`, and in a WebP file `EXIF` follows `VP8X`, so the EXIF values win. They are often out of date after a photo was resized or converted. The order by dimensions and the pixel roles are then wrong. The PNG row in `readsTheHeader` has no such tags, so it can't show this.

Wanted: only a TIFF file takes its size from these tags. Add rows for PNG and WebP with other numbers in EXIF.

### 2. One hung read stops thumbnails on other drives (parts 1 and 2, from reading)

`ReadTurn` lets other folders go on when a read is overdue, but the hung read keeps its `IoScheduler` lease. `tryAdmit` counts background jobs over all drives, and allows one for a path that isn't an SSD. So one read that hangs on a network share refuses every thumbnail and every metadata read on a hard disk or another share until the system gives up. Two hung reads do the same to SSDs. `aHungReadHoldsUpItsOwnFolderOnly` and `aHungReadDoesNotFollowTheGrid` set both folders to SSD, so they don't see it. With part 2, opening the grid is enough to get there.

Wanted: an overdue read gives its lease back, as it already gives up its turn. Add a test with folders that aren't on an SSD.

## For part 3 (not blocking parts 1 and 2)

3. **The wait for another pass has no time limit.** `readSortKeys` waits for `!pass->running` until it is cancelled, and a pass checks its own deadline only between files. "A landing waits at most 4 s" and "a step never waits" can't be built on this wait. `FolderPass::files` also belongs to the running pass alone, so a second listing can't read a partial record while the pass goes on.
4. **Metadata doesn't give way to opening a photo.** `tryAdmit` refuses only `Prefetch` while a foreground job runs. A pass to the end of the folder makes this matter.
5. **`trimPasses` can drop the record of the folder that is open.** A lookahead makes the next folder the newest. If both together exceed 100,000 files, the open folder's record goes, and the next step starts a new pass with a new budget, so a partial order can change under the user. It can also drop a record that another listing waits for, and then two passes run over one folder.
6. **The turn is held after the budget has ended**, while the loop goes through the remaining files. It should end there.

## Not blocking

7. **Cache key.** The brief for this review names path, size, time and file index. The code and the frozen contract use path, size and modified time. A tool that changes the date taken but keeps size and modified time isn't noticed, also not with F5. The lead decides which of the two counts.
8. **A filter can leave the shown photos unread** (part 2). `applyFilter` replaces the rows but doesn't renew the window, and the grid asks only when the count, the scroll position or the cell size changes. A new filter with the same number of matches changes none of them.
9. **Wording.** The status line says "Sorting by captured…" and "Sorted by captured", where Settings and the button say "Date taken". The button's "Date" for the modified time is unclear beside "Date taken".
10. **`requestMetadata` centres before it clamps** (part 2). A request from row 0 to far past the end gives an empty window, and very large numbers overflow an `int`. Clamping to the listing first solves both.
11. **Photos that exist only in the cloud.** If a sync program shows online-only files as ordinary photos, a sort by date taken may download each one. This couldn't be checked here. The lead should decide whether the pass skips files marked that way.

## The author's three deviations from the contract

| Deviation | Opinion |
| --- | --- |
| Role values live only in the cache | Agreed. The contract should say that a row can return to `unrequested` without a signal. |
| `setSort` and `setIncludeHidden` don't stop the window's reads | Agreed. Results are found by path and revision, so they can't land on a wrong row. |
| A refused read tries again every 15 ms | Agreed. The wait ends on cancellation and doesn't depend on the GUI thread. |

## Interface

application-interface-design and layout-spacing were read. The Settings list and the button reuse the existing components, and add no new layout.
