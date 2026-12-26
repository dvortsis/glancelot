# A2 review, second round: the whole stack

- **Reviewer:** a fresh session that implemented none of it and did not write the first review
- **Reviewed:** `git diff 3b15f713 2c76f897`. Part 1 is PR 101 at `404f1da6`, part 2 is PR 104 at `39316603`, part 3 is PR 105 at `2c76f897`.

## Verdict

**CHANGES REQUIRED** for the stack, because of findings 1 and 2. `fresh-review` is not posted on any of the three.

The first review's findings are closed, and the rest of the design holds: one reader per folder, leases, the background part, the steps that don't wait. The probes named below were written for this review and are not part of the branch.

## Blocking

### 1. Which photos a partial order knows depends on the file system (parts 1 and 3, reproduced)

The hosted `linux-viewer` job fails in `meta_roles`, the same way on its retry: `theGridAndTraversalShareAPass`, `aPartialOrderChangesOnceMore`, `theBackgroundStopsWhenNobodyShowsTheFolder` and `aFileThatComesLaterGetsItsPlace`. The tests are right and the product is wrong.

`readSortKeys` reads files in the order in which its caller passes them. `sortedImageFiles` passes natural name order. The grid's `scan` (`src/app/directory_scan.hpp`) and `listDirectory` (`src/core/directory_listing.cpp`) pass them as the file system lists them: in hash order on ext4, usually in the order of creation on exFAT, alphabetically (p1, p10, p2) on NTFS. So on Windows, too, the photos that have a place after 4 s depend on whether the grid or the navigation worker lists the folder first. The whole order is not affected.

Twelve photos on Windows, with a limit of two reads:

```
a listing in reverse:   read first: p9 p8 p7;   order: p9 p8 p1 p2 p3 p4 p5 p6 p7 p10 p11 p12
F5, leave, return:      read first: p1 p11 p3;  order: p11 p10 p1 p2 p3 p4 p5 p6 p7 p8 p9 p12
```

The second case has its own cause: `FolderPass::readAgain` queues in the order of an `unordered_map`.

Wanted:

- `scan` and `listDirectory` pass the images in natural name order. `scan` already has a name key for each entry, and it can sort outside the pass's lock.
- When a first order starts, `readSortKeys` puts what is already queued in the caller's order as well.
- A test for each of the two cases that fails on Windows too.

### 2. The interface waits for the reader's lock, up to 0.3 s with 100,000 photos (part 3, measured)

`readSortKeys` holds `FolderPass::mutex` during its whole loop over the files. For each file it builds a path key and looks in the cache. On the GUI thread, `SortKeyLease()`, `~SortKeyLease()`, `sortKeysShown()` and `refreshSortKeys()` take the same mutex. The agreed limit is 8 ms of interface work per step at 100,000 rows.

In `DirectoryEntryModel`, "Date taken" was chosen and then another order, 0 to 950 ms later in steps of 50 ms. The time that `setSort` waited in these calls:

```
 10,000 rows: at most 0.6 ms
100,000 rows: 203.6, 281.8, 139.2, 295.0, 227.2, 194.2 ms at 400 to 650 ms; else at most 6.2 ms
```

Leaving the folder in that time runs the same destructor (from reading). The calls by themselves, made while a listing is in its loop, longest of three rounds:

| Call on the GUI thread | 10,000 | 100,000 |
| --- | --- | --- |
| `sortKeysShown` | 29.5 ms | 326.2 ms |
| `SortKeyLease()` with its destructor | 28.7 ms | 315.5 ms |
| `refreshSortKeys` | 1.9 ms | 31.8 ms |
| `SortKeyLease()` that frees old records (`trimPasses`), without a listing | 1.3 ms | 19.2 ms |
| `~SortKeyLease` of the last lease, without a listing | 0.1 ms | 4.6 ms |

Wanted: names, path keys and cache results are prepared before the lock is taken, the lock is held in short stretches, and old records are freed on a worker. `theGuiThreadKeepsItsBudget` covers `requestAllMetadata` only. It needs a case that changes the order while a listing runs.

## Not blocking, but part of the same round

### 3. An untouched file can count as edited (older than A2; `beingRemoteIsNoChangeOfTheFile` depends on it)

`directory_scan::modifiedMs` converts a file time with two separate `now()` calls and cuts the result to milliseconds. For a time just below a millisecond the result differs from call to call. `Row::operator==` compares it beside `stamp`, the exact time.

```
one fixed time, 1,000,000 conversions:   694,069 give one value, 305,931 the next
only the attribute of p6 changes, 100 times, with such a time:   44 times the row was taken for a changed file
100,000 unchanged rows with ordinary times, 20 refreshes:   20 sent dataChanged, over up to 90,001 rows
 10,000 unchanged rows with ordinary times, 20 refreshes:    9 sent dataChanged, over one row
```

This is a real race with the symptom that the author saw once. For a file time chosen at random it is rare, roughly one run in a thousand, so it is **not proven** that it was that failure. The test ran 120 times here, 60 of them with eight busy processes beside it, without a failure. `settle()` in the test doesn't remove the race.

Wanted: leave `modified` out of the comparison, because `stamp` covers it, and a test with such a file time.

### 4. The line "Sorting by date taken…" pushes buttons out of the window (part 3, measured)

The line has a fixed limit of 480 pixels and doesn't shrink. While it shows, the header's last buttons, up to "Move to trash", lie outside the window:

| Text, window width | Header | Ends without the line | Ends with it |
| --- | --- | --- | --- |
| 100 %, 900 | 876 | 876 | 876 |
| 100 %, 760 | 736 | 736 | **783** |
| 100 %, 640 | 616 | 648 | **783** |
| 200 %, 1200 | 1176 | 1176 | **1230** |
| 200 %, 900 | 876 | 972 | **1230** |

At 640 pixels, and at 200 % with 900, the header is already too wide without the line. Wanted: the line gets shorter or gives way when there is no room, for example by taking the place of the item count.

### 5. Changes that no test notices (all parts)

Twelve changes were made one at a time, and the author's `meta_roles` tests were run without the GUI budget test (116 checks). Two were caught.

| Change | Result |
| --- | --- |
| No short wait for a file that has just come | caught by three tests |
| A second visit keeps the first one's count of reads | caught by `theBackgroundStopsWhenNobodyShowsTheFolder` |
| A cancelled wait doesn't start the background part | **not caught** |
| A waiting listing doesn't look again after another listing's wait ended | **not caught** |
| A key press cuts a small folder short (no 150 ms) | **not caught** |
| "Sorted by…" replaces a status that came later | **not caught** |
| A new file is read after the rest of the folder | **not caught** |
| The grid keeps the sort state of the folder it left | **not caught** |
| F5 on a folder that nobody shows any more keeps the old order | not caught |
| The whole order is published while a listing waits | not caught |
| The whole order is taken while steps are queued | not caught |
| No second look in the cache after waiting for a turn | not caught; it only costs a second read |

The first two of the six in bold matter most. By reading, without the first a partial order can stay partial until the next listing, and without the second an extra order may show in between, though the order may change only once. Please add tests for the bold ones where it can be done without timing.

The two changes that the author already reports as unnoticed don't need a test:

- **Listing the key pass's files in one go:** it stays under the limit (4.99 ms, the author's figure), and `theGuiThreadKeepsItsBudget` fails if it grows beyond that.
- **A reader that keeps its turn for photos from the cache:** a listing takes what the cache knows before the reader starts, so few such photos reach the reader.

### 6. Closing takes longer when a drive hangs (from reading)

The model's second pool, the controller's pool for sort keys and the header readers may each add up to 1 s of waiting when the window closes. One shared limit would be better. This can wait.

## The first review's findings

| Finding | State |
| --- | --- |
| 1 EXIF size in PNG and WebP | Closed: only a TIFF file takes its size from EXIF; rows in `readsTheHeader` |
| 2 A hung read keeps its slot | Closed: `aHungReadGivesItsSlotBack`, `aDriveHasTwoHungReadsAtMost` |
| 3 Waiting without a time limit | Closed: whoever waits has a deadline of its own |
| 4 Opening a photo goes first | Closed: `theBackgroundMakesWay` |
| 5 The open folder's record is dropped | Closed by the lease: `aFolderThatShowsKeepsItsRecord` |
| 6 The turn is held after the budget | Closed: the reader ends its turn when nobody wants more |
| 7 GUI work of `requestAllMetadata` | Closed: 4.07 ms at 100,000 rows. Finding 2 above is another path |
| 8 Cache key | Decided by the lead; F5 reads again |
| 9 Wording | Closed |
| 10, 11 Window after a filter, very large rows | Closed, with tests |
| 12 Online-only files | Closed for files that Windows marks; no sync program was tried |

## What was run

Windows, Release, MSVC, offscreen, in build slots, with other builds running at the same time. No gate lock was taken.

```
meta_roles_tests at 2c76f897:     Totals: 118 passed, 0 failed, 0 skipped, 21893ms
beingRemoteIsNoChangeOfTheFile:   idle: 0 of 60 failed;  loaded: 0 of 60 failed
theGuiThreadKeepsItsBudget:       1.19 ms at 10,000 rows, 4.07 ms at 100,000 rows (best of three)
meta_roles_ui_tests with a probe: Totals: 5 passed, 0 failed, 0 skipped, 39975ms
```

After the twelve changes the source was restored, and the unmodified head was built and run again:

```
meta_roles_tests:                 Totals: 118 passed, 0 failed, 0 skipped, 20810ms  (1.35 and 4.47 ms of GUI work)
meta_roles_ui_tests:              Totals: 4 passed, 0 failed, 0 skipped, 10535ms
```

**The tests themselves:** there is no `qWait`. Two waits for elapsed time (100 and 50 ms) are marked `sleep-ok` with a reason. `aRefusedThumbnailGoesNext` depends on timing, because three of its five tries must succeed; it didn't fail here.

Previews beside the background pass, 119 of them, three runs each:

| Setting | Alone | Beside the pass |
| --- | --- | --- |
| SSD | 2099, 1986, 2000 ms | 2036, 2220, 1941 ms |
| Hard disk (simulated) | 2036, 2066, 2126 ms | 2112, 2555, 2203 ms |

On the SSD setting there is no difference. With the hard-disk setting they were about 10 % slower, in one noisy measurement.

The probes are in `docs/verification/A2-REVIEW-R2-probes.patch`, which applies to `2c76f897`. It also times the calls of finding 2. Some of the probes only print figures.

**Hosted jobs on `2c76f897`:** `core` on both systems and `fuzz-smoke` passed. `linux-viewer` failed, 97 of 98, because of finding 1. `viewer` was cancelled before it started, so **no full Windows suite has run on this head**. `guard` and `ci-ok` are red.

## Trial merges

Computed with `git merge-tree`, not built.

| With | Text | Meaning |
| --- | --- | --- |
| `lead/integrate-14` at `02621306` | One conflict, in `translations/glancelot_en_XA.ts`: both add messages in the same place, and both sets stay | None found. Its new decodes run as `Foreground`, so the background part also waits while a pinned photo is decoded. That fits the rule. |
| `claude/b2-slim-b2` at `0b6372b4` | None | None found; it doesn't touch listing, sorting or the scheduler |

## Interface

application-interface-design and responsive-layout were read. Finding 4 breaks a rule of the second: essential actions stay reachable at every supported size. The header was measured but not looked at.

The words "Date taken" and "Date modified" are clear. From reading, the order is chosen in the existing drop-down list in Settings, which can be reached with the keyboard; that was not tried. The `sort` command still goes through the four old orders only, as the contract says.

## Tabs, slideshow and filter, from reading only

- **Two tabs with the same folder:** the order belongs to the window, not to the tab. A tab switch opens the stored photo through the same path as any other, and the lease stays because the folder is the same.
- **Slideshow:** a tick that falls into the background's last listing is skipped, so that photo stays one interval longer. The next step goes on from the current photo's new place, so a photo can come twice or not at all after the order changes. That follows from the agreed design.
- **Filter in the grid:** both listings go through the same filter, so the whole order replaces the partial one in place, and selection and scroll position follow the photo.

No fault was found there.

## Not verified

- Linux, except through the hosted jobs
- A full Windows suite on this head; `folder_grid` and `fs_watch_budget` weren't run here
- 100,000 real files: the figures above use made-up listings
- Real network drives, hard disks, cards and sync programs
- A screen reader
- Tabs, slideshow and filter beyond the reading above; the command palette's search was not examined
