# A2 handoff: shared photo metadata, and the orders by date taken and dimensions

Three stacked PRs, as the lead agreed: `claude/a2` (this part, the order path), `claude/a2-ui` (the roles, the visible window, the key pass and the interface) and `claude/a2-background` (a partial order is finished in the background). Each has a section here. Part 3 replaces some of what parts 1 and 2 did; those places say so.

- **Branch:** `claude/a2`, PR 101
- **Code tip:** `abdefc72d77003e74b7205140e5af2bb7a180f66`
- Batch 13 (`3b15f71315f70a01fd263be12eee6f1650eabe79`, `origin/lead/integrate-13`) and batch 14 (`c24483a6`) are merged in, as the lead asked. The only conflicts were in the translation catalog (both sides kept) and in the A2 row of the queue (`main`'s kept).
- **Exact base:** `c24483a630931fa382208c3512e7c1d1549b88a4` (`main`, by merge). Not stacked.
- **Contract:** `docs/contracts/META-ROLES.md`, and R3-N9 in `docs/verification/PHASE2-CONTRACTS-REVIEW-R3.md`.

## What a user gets

- Two more file orders, by date taken and by dimensions, the same in the grid, the filmstrip and next/previous. In this part only a settings file can choose them. The names in Settings and on the button come with `claude/a2-ui`, so the two should land together.
- A photo without the value goes after those that have it, in both directions, in name order. No other date stands in for a missing date taken.
- The grid keeps showing its old order until the new one is ready, and changes once. A folder that opens in such an order shows its photos in name order meanwhile if the reading takes longer than the usual patience (R3-N9).

## How it works

- `src/app/metadata_keys.*` reads the first 64 KiB of a file and takes date taken, offset, dimensions, orientation and rating from JPEG, PNG, WebP, TIFF and TIFF-based RAW headers; GIF and BMP give dimensions. It never decodes, and it opens a file only for that one read.
- One header is read at a time in the whole process, in turns of about 8 ms, each with an `IoScheduler` lease at `JobPriority::Metadata`. On an SSD one background slot stays free for thumbnails. Where there is one slot, a refused thumbnail goes first. A read that hangs for 2 s loses its turn and gives its slot back, so thumbnails and other drives go on. A drive with two such reads gets no more until one returns.
- One pass per folder. The grid's listing worker and the navigation worker share its record: the second waits, and gets the same answer without reading. Steps and refreshes read only new or changed files.
- When the folder budget (20,000 files, or 4 s on storage that isn't known to be an SSD) ends first, the unread files go last everywhere and stay there, so that traversal and the grid can't disagree. **Part 3 replaces this:** the 4 s hold on every storage, and the rest is read in the background.

## Files, and the grant check

`git diff --name-only 3b15f713..claude/a2`:

| Files | Why |
| --- | --- |
| `include/glancelot/navigation.hpp`, `directory_listing.hpp`, `directory_entry_model.hpp` | The diffs under "Applied by A2" in the contract, and two comments that named A2 as future work. **Granted by the lead in writing for this packet**, exactly these. |
| `CMakeLists.txt` | One `include` line, in the packet's brief |
| `cmake/MetaRolesTests.cmake`, `tests/meta_roles_tests.cpp`, `tests/meta_roles_test_support.hpp` | New, this packet's |
| `src/app/metadata_keys.cpp`, `.hpp`, `src/core/sort_keys.hpp` | New, this packet's |
| `src/core/navigation.cpp`, `directory_listing.cpp`, `src/app/directory_scan.hpp`, `directory_entry_model.cpp`, `viewer_controller.cpp`, `settings_policy.cpp`, `app/main.cpp` | The contract's migration table |
| `src/app/metadata_parser.cpp`, `metadata_payload.hpp` | Not in the contract, which says the HUD's parser stays untouched. Its rule for the size of a RAW photo is now callable as `detail::rawPhotoSize`, so that the HUD and the order can't disagree. Its behaviour is unchanged. |
| `docs/handoff/A2-HANDOFF.md` | This file |

## Tests

Windows, Release, MSVC, through the build slot. The full suite was not run on this PC; the PR's `viewer` job runs it.

```
1/7 Test  #3: navigation .......................   Passed    4.10 sec
2/7 Test #16: directory_model ..................   Passed   34.94 sec
3/7 Test #20: grid_search ......................   Passed    0.46 sec
4/7 Test #21: grid_density .....................   Passed    0.31 sec
5/7 Test #53: perf_enum ........................   Passed   71.44 sec
6/7 Test #54: perf_enum_ui .....................***Not Run   0.00 sec   (matched by the pattern, but its program was not built)
7/7 Test #88: meta_roles .......................   Passed    6.60 sec   (first version)
1/1 Test #88: meta_roles .......................   Passed    4.45 sec   (final version)
```

### Fail-before evidence

The new tests can't compile against the base, which has no `metadata_keys.hpp`. So one thing at a time was put back or broken, `meta_roles_tests` was rebuilt, and these tests failed:

| Change | Fails |
| --- | --- |
| The core comparison gives natural order, as on the base | `aDeletedPhotoKeepsItsPlace`, `everyListingHasTheSameOrder`, `theOrderItself` |
| Traversal reads no keys, as on the base | `aDeletedPhotoKeepsItsPlace`, `aHungReadHoldsUpItsOwnFolderOnly`, `aPartialPassHoldsUntilTheUserComesBack`, `aStepIntoAnotherFolderKeepsTheOrder`, `everyListingHasTheSameOrder` and later ones; the run then hung and was stopped |
| The grid's listing reads no keys, as on the base | `aPartialPassHoldsUntilTheUserComesBack`, `everyListingHasTheSameOrder`, `theGridAndTraversalShareAPass` and later ones; the run then hung and was stopped |
| `listDirectory` reads no keys, as on the base | `everyListingHasTheSameOrder` |
| The settings policy refuses the keys, as on the base | `theNewOrdersSurviveARestart` (both) |
| The controller doesn't parse `captured`, as on the base | `theNewOrdersSurviveARestart(captured)` |
| Missing values last only when ascending | `everyListingHasTheSameOrder(captured, reversed)`, `theOrderItself` |
| Area in 32 bits | `theOrderItself` (after the test's numbers were corrected; the first ones could not show it) |
| No rows before the keys (R3-N9) | `rowsShowWhileTheFirstKeysAreRead` |
| Those rows shown at once | `aQuickFolderShowsOneOrderOnly` (after the test was made to hold the read) |
| Unread files take a later value from the cache | `aPartialPassHoldsUntilTheUserComesBack`, `theGridAndTraversalShareAPass` |
| No resuming on coming back; or on choosing the order | `aPartialPassHoldsUntilTheUserComesBack` (each) |
| Two passes over one folder at once | `theGridAndTraversalShareAPass` (after the test was made to wait for the second listing) |
| `sortPartial` not passed on in the grid | `aPartialPassHoldsUntilTheUserComesBack`, `theGridAndTraversalShareAPass` |
| The cache ignores the revision | `theCacheIsBoundedAndKnowsItsRevision` |
| A file that changed during the read is used | `aFileThatChangesDuringThePassIsNotUsed` |
| Reads not limited to one at a time | `oneReadAtATimeLeavesASlotForThumbnails` |
| A hung read holds up everything | `aHungReadHoldsUpItsOwnFolderOnly` |
| Waiting for a slot has no deadline | `slowStorageHasATimeBudgetThatWaitingUses` waits for ever; the run was stopped at 70 s |
| More than 64 KiB read | `readsTheHeader` (4 rows) |
| Orientation ignored; fraction of a second ignored; impossible date accepted; cyclic directory accepted; EXIF's rating first; the camera's own size not used | the `readsTheHeader` rows for each |

### After the review

`docs/verification/A2-REVIEW.md` on `claude/review-a2`. Its two blocking findings are fixed in this part, with tests:

- Finding 1: only a file that is itself a TIFF takes its size from EXIF.
- Finding 2: an overdue read gives its scheduler slot back, not only its turn, also when nobody here waits for one.

`meta_roles` passed on this branch after the fixes (before batch 13 was merged; the last runs on the whole stack are in part 3).

One thing at a time was broken again, and these tests failed:

| Change | Fails |
| --- | --- |
| EXIF's size counts in every format | `readsTheHeader` (the PNG and WebP rows with an old size) |
| A hung read keeps its slot; or nobody watches for overdue reads | `aHungReadGivesItsSlotBack` (each) |
| No limit on hung reads for one drive | `aDriveHasTwoHungReadsAtMost` |
| The grid breaks ties by nothing | `equalValuesGoByName` (both) |
| A refused thumbnail doesn't get the next turn | `aRefusedThumbnailGoesNext` |
| WebP chunks of odd length aren't padded | `readsTheHeader(WebP with a chunk of odd length)` |
| An XMP block is read more than once | `readsTheHeader(two XMP packets, the rating in the second)` |
| No limit on a directory's entries | `readsTheHeader(a directory of 1,025 entries)` |
| A cancelled read goes on to the end of a long directory; or drops an ordinary header | `aStoppedReadKeepsAnOrdinaryHeader` (each) |

The reviewer's other uncaught changes:

- "The window uses a file that changed": a test in part 2. "Folder records are never trimmed": a test in part 3.
- "A cancelled listing loses the permission to go on": part 3 removes that permission, because the reader no longer belongs to a listing.
- "No second look at the folder's own copy of size and time": no test. It matters where a folder's list and the file itself give different values for good, as some network shares may. On NTFS that can't be made: opening a file through its name brings the folder's copy up to date, which I checked with a hard link and with a file that is still being written. Without the second look such a photo would be read at every listing and stay "date unknown", so it stays.

## Failure and cancellation cases covered

A header cut at every length, a cyclic directory, a directory or date outside its block, no frame, no picture, an empty file, a missing file; metadata behind the read limit; busy slots (waiting uses the time budget), a hung read; a cancelled pass that another worker takes over, a cancelled waiter; a file that changes while the folder is read; a newer order during a pass; the grid hidden during a pass; a deleted current photo; an unknown key in the settings.

## Decisions taken

- **Which date.** Only `DateTimeOriginal`, checked for plausibility. Zeros, blanks and impossible dates count as missing: nothing is better than a wrong date.
- **When a partial pass goes on** (replaced by part 3). The contract leaves it open (R3-N9). Going on at every listing would reorder the folder under a user who steps through it, so only a new visit or a new choice of the order does it.
- **The record is separate from the cache.** The cache can learn a file's date in between, for example from the grid's visible window. If a listing used that, the grid and traversal would order the same folder differently.
- **Damage.** From a header whose structure is broken nothing is used. A header that is merely cut by the 64 KiB limit gives what is there. If the frame of a JPEG lies behind the limit, the camera's own dimensions are used.
- **Waiting for a slot** retries every 15 ms instead of on `admissionAvailable`, which is delivered through the GUI thread. The wait ends at once on cancellation.
- **`xmp:Rating` goes before EXIF's rating.** A light scan finds it by its usual prefix; the culling code that edits marks has its own XMP reader.
- **Limits inside a header.** A block's first XMP packet and a directory's first 1,024 entries count. A cancelled read ends inside a long directory; an ordinary header is finished and kept.
- **`sortPending` is also true for the short time of a refresh** under these orders. A progress sign for it should have a delay.

## Open questions for the lead

1. The reader parses untrusted headers. The contract gives its fuzz target to F4; `readMetaKeys` takes a path, so F4 may want the parser itself exposed.
2. Not read, so their photos go last: ICO (new with batch 13), CR3, RAF, ORF, RW2, HEIC, AVIF and JPEG XL, and a TIFF whose directory lies beyond 64 KiB, which is where many programs write it. Is that good enough for 1.0? Reading a second block at the directory's offset would fix the TIFFs but needs a contract change.

## Unverified

- Linux: only through the PR's hosted jobs.
- Real network shares and hard disks: simulated with the scheduler's path override.
- AgentMemory was unavailable in this session.

# Part 2: the roles, the visible window, the key pass and the interface (`claude/a2-ui`)

- **Branch:** `claude/a2-ui`, PR 104, stacked on PR 101
- **Code tip:** `b51a5091290447752887a964dad81836304382ae`
- **Exact base:** `abdefc72d77003e74b7205140e5af2bb7a180f66`, the tip of `claude/a2`, with batches 13 and 14. The branch was cut at `3012c0f2`; part 1's later commits are merged in.

## What a user gets

- Settings, File order: "Date taken" and "Dimensions". The order button in the top bar shows the same names. The `sort` command still cycles through the four old orders, as the contract says.
- The grid reads date taken, dimensions and rating of the photos on screen in the background. Nothing shows them yet: that is for C2 (ratings), A3, A4 and A6.

## How it works

- `PhotoGrid.qml` asks for the rows on screen at most ten times a second while the view moves, and once more where it stops. No delegate asks for anything.
- `requestMetadata` replaces the window before it: at most 512 rows, and only one job, which takes the newest window. Its reads go before a pass over a folder.
- `requestAllMetadata` runs over the whole folder, also over rows that a filter hides, within the folder budget (part 3 removes that limit). Called while a folder is still arriving, it starts with the definitive rows.
- The values stay in `MetadataKeyCache`, keyed by path and revision. `data()` looks them up there, without I/O. So a row that moves keeps its values, a changed file loses them, and a folder that was sorted by date taken has its roles ready without any request.
- `setRatingOverlay` (for C1) is asked on the display path and in the key pass, never by a sort. Until an installed overlay has been asked, the rating is undefined and the state isn't `ready`. After writing a sidecar, C1 calls `MetadataKeyCache::invalidate` and requests the row again.

## Files, and the grant check

`git diff --name-only abdefc72d77003e74b7205140e5af2bb7a180f66..claude/a2-ui`:

| Files | Why |
| --- | --- |
| `include/glancelot/directory_entry_model.hpp` | The rest of the contract's diff, **granted by the lead in writing** |
| `src/app/directory_entry_model.cpp`, `directory_scan.hpp`, `metadata_keys.cpp`, `.hpp` | The roles, the row's revision, the display path |
| `ui/PhotoGrid.qml` | The window request |
| `ui/SettingsDialog.qml`, `ui/Main.qml` | The two names, granted by the contract's migration table |
| `translations/glancelot_en_XA.ts` | Six messages |
| `docs/SUPPORTED-CAPABILITIES.md` | The file order row said that these sorts are not delivered |
| `cmake/MetaRolesTests.cmake`, `tests/meta_roles_tests.cpp`, `tests/meta_roles_ui_tests.cpp` | Tests |
| `docs/handoff/A2-HANDOFF.md` | This file |

The ui-design-skills application-interface-design, layout-spacing and typography-ui were read before the QML edits.

## Tests

```
directory_model ........... Passed   38 s
grid_search ............... Passed   under 1 s
grid_density .............. Passed   under 1 s
translation_coverage_ui ... Passed   32 s
perf_enum ................. Passed   73 s
perf_enum_ui .............. Passed  395.04 sec
meta_roles ................ Passed   17.83 sec
meta_roles_ui ............. Passed   15.18 sec
100% tests passed out of 8
```

### Fail-before evidence

`meta_roles_ui_tests` against the base's QML, one piece at a time: without the grid's request, without the button's names and without the entries in Settings, `theGridReadsWhatItShows` fails. The model tests can't compile against the base, so the code was broken instead:

| Change | Fails |
| --- | --- |
| A window isn't limited to 512 rows; a signal isn't limited to 64 | `theWindowIsBoundedAndCentred` (each) |
| An old window is read to its end | `theWindowIsBoundedAndCentred` |
| The window isn't requested again after a new listing | `aRowThatMovesKeepsItsOwn` |
| All folders share one job | `aHungReadDoesNotFollowTheGrid` |
| Leaving the folder or hiding the grid drops nothing | `leavingTheFolderDropsTheWindow` (both) |
| The window waits like a pass over a folder | `theWindowGoesBeforeAPassOverTheFolder` |
| Other files are read too | `theRolesSayWhatIsKnown` |
| A second key pass in one listing | `theKeyPassFillsTheFolderAndKeepsTheOrder` |
| No budget; a pass asked for before the rows is lost | `aKeyPassHasABudgetAndTheNextListingGoesOn` (each) |
| The pass skips filtered rows | `aKeyPassIncludesFilteredRows` |
| The rating is shown before the overlay was asked; the overlay isn't asked | `theOverlayDecidesTheRating` (each) |
| Waiting rows don't say `pending` | `aRefusedReadStaysPending`, `theWindowIsBoundedAndCentred` |
| The grid asks for everything; the grid doesn't ask when it scrolls | `theGridReadsWhatItShows` (each) |

### After the review

- A filter now has the photos read that it shows, also when it matches as many as before.
- The window is clamped to the listing before it is centred, so very large rows can't overflow or miss a small folder.
- A window on a drive that doesn't answer no longer holds up the reads on other drives, and a grid that leaves a hung folder gets its own job.

`meta_roles` and `meta_roles_ui` passed on this branch after the fixes (before batch 13 was merged).

| Change | Fails |
| --- | --- |
| The window uses a file that changed while it was read | `aFileThatChangesWhileTheWindowReadsItIsNotUsed` |
| A filter asks for nothing | `aFilterReadsThePhotosItShows` |
| The middle is taken before the clamp | `theWindowIsBoundedAndCentred` |
| Two readers at most for all grids | `aHungReadDoesNotFollowTheGrid` |
| A window on a dead drive counts as waiting | `aDriveHasTwoHungReadsAtMost` |

## Measurements

- 10,000 rows, `requestMetadata` and the ticks after it: the longest work on the GUI thread was 0.66 ms (best of three: 0.66, 0.83, 0.66), measured in a build slot. The test's limit is 8 ms.
- Steps beside `main`, and files that were never opened: measured with part 3 (`claude/a2-background`), whose behaviour is the final one. That was with 10,000 real photos; 100,000 were not compared.

## Decisions taken

- **The grid asks although nothing shows the values yet.** The lead's brief wants the visible window read now, and it makes a later sort by date taken faster. The cost is one 64 KiB read per photo on screen, behind refused thumbnails. If you'd rather have no reads without a consumer, C2 can switch on the one timer in `PhotoGrid.qml`.
- **Values stay in the cache instead of a second copy in the model.** The contract speaks of role storage in the model. One copy can't disagree with itself, and `data()` still reads no file.
- **A new sort doesn't stop the window's reads.** The contract stops them at `setSort` and `setIncludeHidden`. Results are applied by path and revision, so an old one can't land on a wrong row, and the photos on screen would otherwise stay blank while the folder is read for its new order. Leaving the folder, hiding the grid and a newer window do stop them.
- **A read that had already started when its window was replaced is kept** in the cache, so its row may become `ready` outside the last window.
- **"Date taken"** instead of "captured": it is what file managers and photo programs call it.
- **The catalog was edited by hand** with the project's own `pseudo()` function, because `lupdate` isn't installed here and nothing may be downloaded.

- **A read that hangs on a dead share** keeps its thread, one of eight, and gives its slot back after 2 s. The next folder gets its own job and doesn't wait for it.
- **Three fixed waits** in the model tests, some of them from part 1, carry `sleep-ok` with their reason. They are marked in this part, so that part 1's head stays where its review is pinned.

## Differences from the frozen contract

The reviewer agrees with all three, and part 3 writes them into the contract:

- The role values live only in the bounded cache, not in the model. If the cache is cleared or evicts a row, that row is `unrequested` again without a `dataChanged`. A3, A4 and whoever adds "clear caches" (E2) need to know this.
- `setSort` and `setIncludeHidden` don't stop the window's reads (see "Decisions taken").
- A refused read tries again every 15 ms on its worker instead of on `admissionAvailable`, which is delivered through the GUI thread.

## Open questions for the lead

The details list still shows the modified time under the order by date taken. A6 owns the columns; until then a user can't see the value that the list is sorted by.

## Unverified

- Linux, and the full suite: only through the PR's hosted jobs. A stacked PR may not run all of them until its base is `main`.
- `folder_grid` was not run on this PC; the hosted `viewer` job and the gate cover it.
- Acceptance "a chip filter and a rating group settle once the pass ends": those features don't exist yet (A3, A4). The tests cover what they will use, `metadataPending` and the rows' state.


# Part 3: a partial order is finished in the background (`claude/a2-background`)

- **Branch:** `claude/a2-background`, PR 105 with base `main`, so its hosted jobs run the whole stack
- **Code tip:** `58c35b71300a207c0ec024a1b86b332d77235519`. The commit after it changes only this file.
- **Exact base:** `b51a5091290447752887a964dad81836304382ae`, the tip of `claude/a2-ui` (part 2), with batches 13 and 14

### With the PRs that land first

Trial merges with `git merge-tree`, which changes no branch:

| Lands first | Files that this stack touches too | Conflicts |
| --- | --- | --- |
| Batch 13, `3b15f713` | `CMakeLists.txt`, `docs/SUPPORTED-CAPABILITIES.md`, `docs/WORK-QUEUE.yaml`, `src/core/navigation.cpp`, `translations/glancelot_en_XA.ts`, `ui/SettingsDialog.qml` | None; merged |
| D1A, `441cc98d` (PR 69) | `CMakeLists.txt`, `src/app/viewer_controller.cpp`, `translations/glancelot_en_XA.ts`, `ui/Main.qml` | None. The functions it changes in the controller are untouched here. |
| B2-SLIM-B1, `f8eb9f72` | `docs/WORK-QUEUE.yaml` | None |
| `lead/integrate-14`, `f3cfa41b`, which has both (merged since) | `CMakeLists.txt`, `docs/WORK-QUEUE.yaml`, `src/app/viewer_controller.cpp`, `translations/glancelot_en_XA.ts`, `ui/Main.qml` | None |

These merges were only computed, not built or tested.

## Decisions taken by the lead

1. The 4 s limit holds on every kind of storage, SSDs included.
2. After a partial order the reader goes on in the background, and the final order is published exactly once. The 20,000-file limit counts for the first order only.
3. A step inside a folder never waits. Landing in another folder waits at most 4 s, and a key press ends that.
4. Two readers only if they are measurably faster and stay within the scheduler's limits.
5. `requestAllMetadata` reads the whole folder in the background; `metadataPartial` is left for files that can't be read and for the cache's bound.
6. "Sorting by date taken…" without numbers, after half a second, spoken once.
7. The cache key stays path, size and modified time. F5 reads the folder again; a change that the watcher reports doesn't.
8. Files whose content isn't on this computer are never read by any of the three paths. They count as "date unknown", not as an error.
9. The same words everywhere: "Date taken" and "Date modified".
10. `requestAllMetadata` stays under 8 ms of GUI work per tick at 100,000 rows, with a test.
11. The watcher keeps comparing the change time. Thumbnails that may download, and reparse points, are the packet CLOUD-FILES (below).

`docs/contracts/META-ROLES.md` is amended to match, with a list of the changes at its end.

## How it works

- **One reader per folder**, on a pool of its own. Whoever lists a folder waits for the reader and no longer reads itself. So a hung read holds up only its folder, and nobody longer than 4 s.
- **`SortKeyLease`**: the grid and the controller each hold one while they show a folder in such an order. It keeps the background part going and tells its holder once when the order is whole. Without a lease the reading stops; what was read is kept for the next visit.
- **`SortKeyScope`**: marks a job on the navigation worker. In the folder it steps in, a listing takes the order that shows, without waiting or reading.
- **A new order** is read away from the navigation worker. Until its first version is there, steps go on in the old one.
- **Who goes first:** the photos on screen, then a folder somebody waits for, then the background. The background also waits while a photo is being opened, and a refused thumbnail gets the next turn.
- **Any key press** ends a landing's wait (an event filter that never consumes the key), and so do Next and Previous by mouse or wheel. A folder that is read within 150 ms is not cut short, so a held arrow key doesn't make small folders partial.
- `resumeSortKeys` is gone: coming back to a folder makes a new first order from all that is known by then.
- **A photo that is being opened** ends the background's turn at the next file, not only its next turn.
- **`requestAllMetadata`** gathers its files over several ticks, 8 ms at most each.

## Files, and the grant check

`git diff --name-only b51a5091290447752887a964dad81836304382ae..claude/a2-background`:

| Files | Why |
| --- | --- |
| `src/app/metadata_keys.cpp`, `.hpp` | The reader, leases and scopes |
| `include/glancelot/navigation.hpp` | `FileMeta::remote` |
| `src/core/link_policy.hpp`, `navigation.cpp`, `directory_listing.cpp`, `src/app/directory_scan.hpp` | Fill `remote` |
| `src/app/directory_entry_model.cpp` | The lease, the final order in place, remote rows |
| `src/app/viewer_controller.cpp` | `startResort`, `changeSort`, `scan`, `navigate`, the navigation job's completion, `reconcileRemovedPaths` (one argument); named to the lead beforehand |
| `ui/Main.qml` | One word on the sort button: "Date modified" |
| `ui/PhotoGrid.qml` | The line in the header, the place of the item count, when the type chips and a label show; one condition that keeps a filtered grid at the top |
| `docs/contracts/META-ROLES.md` | Told to by the lead |
| `docs/SUPPORTED-CAPABILITIES.md`, `translations/glancelot_en_XA.ts` | One sentence; four messages |
| `tests/meta_roles_tests.cpp`, `tests/meta_roles_ui_tests.cpp`, `tests/meta_roles_test_support.hpp` | Tests |
| `tests/failed_open_ui_tests.cpp` | One limit in one test, granted by the lead (see "The hosted runs") |
| `docs/handoff/A2-HANDOFF.md` | This file |

Shared header: `include/glancelot/navigation.hpp` gains `bool remote{}`, last in `FileMeta`, granted by the lead. No place in the app compares whole `FileMeta` values. `Row`, which has it too, leaves it out of its comparison. The UI skills named in part 2 apply here too.

## Tests

```
At 1fa48ae2, Windows, Release, offscreen (ctest -R, one suite after another on a busy PC):
navigation               Passed    4.14 sec
directory_model          Passed   30.17 sec
grid_search              Passed    0.31 sec
grid_density             Passed    0.24 sec
recovery_controller      Passed   16.39 sec
contract_headers         Passed    0.10 sec
translation_coverage_ui  Passed   34.97 sec
fs_watch                 Passed  119.92 sec
fs_watch_ui              Passed    4.43 sec
perf_enum                Passed   67.73 sec
perf_enum_ui             Passed  253.96 sec
meta_roles_ui            Passed    9.58 sec
meta_roles               Failed: beingRemoteIsNoChangeOfTheFile, theStatusSaysWhenTheOrderIsWhole

At df3c3bda, which changes only tests/meta_roles_tests.cpp:
meta_roles               Passed   25.72 sec
meta_roles_ui            Passed   11.02 sec

At 65958208, which changes only the same file:
meta_roles               Passed   23.80 sec

theGuiThreadKeepsItsBudget at 1fa48ae2: 0.87 ms (10,000 rows), 4.05 ms (100,000 rows); the limit is 8 ms
```

**`theStatusSaysWhenTheOrderIsWhole`** was a fault of the test. It opened a photo that can't be decoded; the viewer tries such a photo again and says so in the status line, as it does without A2. The test now uses one that opens. Before that, 15 of 25 runs of a group of tests failed, all in this test; afterwards none of 25.

**`beingRemoteIsNoChangeOfTheFile`** failed once. The second review found a fault with this symptom, which is fixed (see "After the second review"). That it was the cause of this failure is likely, not proven.

### Fail-before evidence

The tests can't compile against part 2, which has neither the leases nor `remote`. So one thing at a time was broken again:

| Change | Fails |
| --- | --- |
| No time limit on an SSD | `theBudgetHoldsOnEveryStorage(SSD)` |
| The rest isn't read; or shows as it is read; or resets the grid; or the grid doesn't hear of it | `aPartialOrderChangesOnceMore` (each) |
| The background goes on when nobody shows the folder | `aFileThatComesLaterGetsItsPlace` and seven others |
| Coming back doesn't go on | `theBackgroundStopsWhenNobodyShowsTheFolder` |
| The background reads beside a photo that is being opened | `theBackgroundMakesWay` |
| A changed photo loses its place | `aFileThatComesLaterGetsItsPlace` |
| A step reads and waits like a landing | `aStepReadsNothing` (added after this change went unnoticed) |
| No key ends a landing's wait | `aKeyEndsTheWaitForAnotherFolder` |
| Next doesn't end it | `aKeyEndsTheWaitForAnotherFolder(next)` |
| "Sorted" is said of a partial order | `theStatusSaysWhenTheOrderIsWhole` |
| A new order holds up the steps, or opening a photo; or the filmstrip doesn't get the whole order | `stepsGoOnWhileANewOrderIsRead` (each) |
| The key pass has the 20,000-file limit; or an unreadable photo doesn't make it partial | `aKeyPassReadsTheWholeFolder` (each) |
| A hung read keeps its slot; no watcher for overdue reads | `aHungReadDoesNotFollowTheGrid`; `aHungReadGivesItsSlotBack` |
| No limit on hung reads for one drive; a window on a dead drive counts as waiting | `aDriveHasTwoHungReadsAtMost` (each) |
| A record in use is dropped; records are never trimmed | `aFolderThatShowsKeepsItsRecord` (each) |
| `RECALL_ON_DATA_ACCESS` isn't recognised | `remoteFilesAreRecognised` |
| `listDirectory`, or navigation, doesn't mark remote files | `aRemotePhotoIsNotRead` (each; added after the second went unnoticed) |
| No second look before a file is opened; a remote photo counts as unread; it is never read later; F5 loses what can't be read again | `aRemotePhotoIsNotRead` (each) |
| `remote` makes it another file | `beingRemoteIsNoChangeOfTheFile` |
| F5 forgets nothing; every refresh forgets | `onlyTheRefreshCommandReadsAgain` (each) |
| F5 drops the order that shows | `aRefreshReadsTheFolderAgain` |
| The key pass lists the folder in one go | **nothing**, see below |
| The notice shows at once; never; only until the first order | `aLongSortSaysSoAndKeepsThePlace` (each; the last after a check was added) |

Two changes go unnoticed. Listing the key pass's files in one go passes `theGuiThreadKeepsItsBudget` on this PC: 4.99 ms instead of 4.05 ms at 100,000 rows, under the limit of 8 ms. Splitting it is for slower PCs, and no test shows it.

The other one is a reader that keeps its turn while it takes photos from the cache. It only costs a waiting thumbnail a few milliseconds.

Against the reviewer's probes, this branch passes 17 of 18 and the interface probe. The one that fails, `ra2_aLookaheadKeepsTheOpenFoldersRecord(large)`, lists the open folder without anything that shows it. In the app the grid and the controller hold a `SortKeyLease` for it, and with one the record stays: `aFolderThatShowsKeepsItsRecord`.

## After the second review

`docs/verification/A2-REVIEW-R2.md` on `claude/review-a2-final`, on `2c76f897`.

| Finding | What changed |
| --- | --- |
| 1. A partial order depended on the file system | The grid's `scan` and `listDirectory` pass the photos in natural name order. A first order, and F5, also put in that order what was queued before. |
| 2. The GUI thread waited for the reader's lock | It never takes that lock now. What it says to a folder's record (a lease, F5, a key press) goes through atomics and a small lock that is never held for long. A listing also looks up what is known before it takes the lock. Old records, and the rows of a folder that the grid leaves, are freed on a worker. |
| 3. An untouched file could count as edited | A file time is converted the same way every time. A row compares its exact time only. |
| 4. The line in the header pushed buttons out | The folder's name, the line and the item count share the room that the buttons leave, so none of them moves a button. The item count gives way to the line, and is left out rather than cut. |
| 5. Changes that no test noticed | Tests for the six that the review names, below. |
| 6. Closing takes longer when a drive hangs | Left open (see "Unverified"). |

### Decisions taken

- **The lock.** The review asked for short stretches. The GUI thread keeping clear of the lock altogether is simpler to check and doesn't depend on how large a folder is.
- **The item count now stands beside the folder's name**, left of the type chips. Behind the chips, a longer line would push them to the left.
- **The type chips and the label "Move to Recycle Bin" need more room now.** With several photos selected, the header was too wide even without the line. The chips show from 600 pixels times the text size, and the label from 760 instead of 640 pixels; below that the button shows only its icon. Filtering by type still works with a wider window or smaller text.
- **`lupdate` isn't installed here, and downloads aren't allowed.** So the catalog is `main`'s with this stack's messages added by a script, then run through `pseudolocalize.py`. No message of either side is missing, and `translation_coverage_ui` passes.

### Fail-before evidence

| Change | Fails |
| --- | --- |
| The grid passes the photos in the file system's order | `photosAreReadInNameOrder(grid)`, `aRefreshThatIsCutShortKeepsTheNameOrder` |
| `listDirectory` passes them in the file system's order | `photosAreReadInNameOrder(listing)` |
| The queue is not sorted at a first order | `aFirstOrderSortsWhatWasQueuedBefore` |
| The queue is not sorted after F5 | `aRefreshThatIsCutShortKeepsTheNameOrder` |
| File times are converted as before | `oneFileTimeIsOneTime` |
| A lease takes the lock | `theGuiThreadWaitsForNoListing` |
| A key press takes the lock | `theGuiThreadWaitsForNoListing` |
| An old record is freed at once | `theGuiThreadWaitsForNoListing` |
| The rows of a folder are freed at once | `theGuiThreadWaitsForNoListing` |
| The end of a lease changes nothing | `aRefreshThatIsCutShortKeepsTheNameOrder` and a test of the background |
| A cancelled wait doesn't start the background part | `aCancelledListingLeavesTheRestToTheReader` |
| A waiting listing doesn't look again | `aWaitingListingLooksAgain` |
| A key press cuts every folder short, also a quick one | `aKeyDoesNotCutAQuickFolderShort` |
| A key press rings nobody, or a listing doesn't hurry | `aKeyEndsTheWaitForAnotherFolder(a key press)` |
| The whole order replaces a later status | `theWholeOrderKeepsALaterStatus` |
| A new photo goes behind the rest of the folder | `aNewPhotoGoesBeforeTheRestOfTheFolder` |
| Another folder starts with the old sort state | `anotherFolderStartsWithoutTheOldState` |
| The header as it was, or a line that isn't cut | `noStatusMovesAHeaderButton` |
| The type chips go by width only, or the label "Move to Recycle Bin" shows from 640 pixels | `noStatusMovesAHeaderButton` |

Of the other changes that the second review tried, four get no test:

- **F5 on a folder that nobody shows keeps the old order:** the app's F5 is always for the folder that shows, so this is only a safeguard.
- **The whole order is published while a listing waits:** it takes two threads in one exact order, and would show one more order in between.
- **The whole order is taken while steps are queued:** the queued step takes the whole order by itself.
- **No second look in the cache after waiting for a turn:** it only costs a second read of 64 KiB.

### Tests

```
ctest -R '^(meta_roles|meta_roles_ui|translation_coverage_ui)$'
1/3 Test #49: translation_coverage_ui ..........   Passed   43.24 sec
2/3 Test #92: meta_roles .......................   Passed   34.44 sec    (132 passed, 0 failed)
3/3 Test #93: meta_roles_ui ....................   Passed  126.21 sec

Before the last change to the header and its test:
1/6 Test  #3: navigation .......................   Passed    2.85 sec
2/6 Test #16: directory_model ..................   Passed   35.74 sec
3/6 Test #20: grid_search ......................   Passed    0.37 sec
4/6 Test #21: grid_density .....................   Passed    0.26 sec
5/6 Test #43: recovery_controller ..............   Passed   17.47 sec
1/3 Test #23: fs_watch .........................   Passed  118.78 sec
2/3 Test #26: fs_watch_ui ......................   Passed    5.22 sec
3/3 Test #53: perf_enum ........................   Passed   86.80 sec
1/1 Test #54: perf_enum_ui .....................   Passed  263.20 sec
```

`theGuiThreadWaitsForNoListing` changes the order, takes leases, presses keys, presses F5 and leaves the folder while two workers go through 100,000 photos of it in turn. The longest call was 1.36 ms in the best of three rounds of the last run, and 3.05 ms in the worst (another order). In the first run after `main` was merged, with other builds running, two tests failed their 8 ms limit: this one with 10.03 ms and `theGuiThreadKeepsItsBudget(100,000 rows)` with 8.69 ms. In the three runs since, both passed; the last gave 4.35 ms for the second.

Only the whole stack was built and tested after `main` with batch 14 was merged, not parts 1 and 2 by themselves.

Two of the new tests were too weak at first, which the mutations showed: the header test had lost its selection, and no listing was waiting when the lock test pressed a key. The table is from the corrected tests. The header test also covers 660 pixels, where the label "Move to Recycle Bin" didn't fit. It does not cover an open filter field, which takes about 230 pixels more: a narrow header can then be too wide, as before.

### The hosted runs

On `cc969991` the full Windows suite passed (102 of 102). On Linux 100 of 101 passed: `failed_open_ui` failed twice in `aChangeThatStaysUnreadableKeepsThePicture`, with "told after 2898 ms" and "2899 ms", where the test wanted 2900.

The app waits 3 s with a coarse `QTimer`, which Qt may end 5 % (150 ms) early, and the re-read takes about 50 ms. This stack changes nothing between the two moments that the test measures, so `main` can fail in the same way. That is read from the code and the two numbers, not reproduced. The limit is now 2500 ms. `failed_open_ui` passes on Windows with it (290.23 s), and the test still fails without the waiting time (108 ms) and with 2 s of it (2076 ms).

## Measurements

Under the gate lock, on this PC, on 2026-12-25, for about two minutes, in one go. Core and reader only, no window. The variants alternate within each round.

10,000 small JPEGs on the SSD, 40 rounds, one step inside the folder per variant and round. "Main" is `navigation.cpp` at `a3df49fc`; `main` differs from it only by one table line, for ICO files.

| Step, order | Main | This stack | Difference (paired, 95 %) |
| --- | --- | --- | --- |
| By name | 447.2 ms | 452.6 ms | +4.0 ms (-2.3 to +12.8) |
| By date modified | 608.0 ms | 609.5 ms | +3.2 ms (-7.3 to +10.8) |
| By date taken, order known | – | 470.7 ms | 131.2 ms less than by date modified on main (118.0 to 155.8) |

The figures are medians. They show no slower step, within about 13 ms. **A step takes this long on `main` too**, because it lists the folder again, with system calls for each file; A2 leaves that as it is.

- **100,000 entries:** only the keys that one step adds were measured under the lock, with made-up entries: median 15.8 ms (13.0 to 19.8). A rehearsal with 100,000 real files, on the busy PC and without the lock, ran out of time. Its few single steps took 18 to 61 s, on `main` 18.9 s (by name) and 28.8 s (by date modified). They are too few and too noisy to compare, so **a step among 100,000 real files is not shown to be as fast as before**.
- **First order by date taken**, 10,000 files opened before: 2.8 s, whole after 3.4 s.
- **1,000 new photos, never opened**, three runs: first order after 4.06 s (partial; whole after 5.92 s), 1.70 s and 1.75 s (both whole at once). Steps meanwhile: medians 47 to 53 ms, longest 100 ms. The files had just been written, so Windows may have had them in memory; a cold card or disk was not measured.
- **One or two readers**, 500 new photos each, three runs, in alternating order: 1.34, 1.98 and 1.82 ms a photo with one, 1.05, 0.65 and 0.97 ms with two. Measured by a script that only reads 64 KiB of each file, not in the app. A2 keeps one reader; see the open questions.

## For the packet CLOUD-FILES

Found by reading the code, not tried with a sync program. The lead decided to handle it in a packet of its own, after A2. Direction: only name-surrogate reparse points (symlinks, junctions) are links; a file with any other tag is an ordinary file. `FindNextFile` gives the tag in `dwReserved0`, so it costs nothing extra.

**Every reparse point counts as a link.** Files in OneDrive folders often are reparse points. Such a photo is shown as a plain file in the grid, and Next and Previous skip it.

| File | Function |
| --- | --- |
| `src/core/link_policy.hpp` | `isLink`, and through it `safePath`: a folder below such a point can't be listed at all |
| `src/core/navigation.cpp` | `entries` (skips it), `sortedImageFiles`, `childFolders`, `firstImageInSubtree`, `Navigator` |
| `src/core/directory_listing.cpp` | `listDirectory` (`entry.link`, then the kind `File`) |
| `src/app/directory_scan.hpp` | `enumerate`, the same for the grid |
| `src/app/folder_tree_model.cpp` | the `isLink` check |
| `src/app/fs_revision.hpp` | `probe` (`link`, `regular`) and `Revision::identity`, which is empty for a link |
| `src/core/file_operations.cpp` | the target's `link`, and the folder walk that doesn't enter one |
| `src/app/copy_move_service.cpp` | three attribute checks |

**What may download an online-only file.** Nothing below looks at `FileMeta::remote` or the attributes.

| File | Function |
| --- | --- |
| `src/app/thumbnail_service.cpp` | the job that `admitIoJob(JobPriority::Thumbnail, ...)` admits |
| `src/app/viewer_controller.cpp` | `scheduleLookahead`: the photos beside the open one are decoded ahead |

**The watcher.** `fs_revision.hpp` compares `Revision::changed`, the change time, which a new attribute alters. So a file that only becomes local counts as changed in `reconcileObservation` (`viewer_controller.cpp`): the open photo is read again and thumbnails are renewed, as before A2. The lead leaves it so, because the change time catches real edits. In the grid's model it is no change, which `beingRemoteIsNoChangeOfTheFile` covers.

## Decisions taken

- **`remote` in `FileMeta`** (granted header change). Both listings fill it from attributes they had already. A file that goes remote after it was listed is caught by one more look just before it is opened. If no listing ever says so, it stays "date unknown" until a listing has seen it remote once, or until F5.
- **F5 keeps the order that shows** until the folder is read again, and reads in the background. It is remembered as "folder forgotten up to here", so the GUI thread walks nothing.
- **A hung read's slot** goes back after 2 s through a thread that watches the turns and ends when nothing is read. The other way, a limit in the scheduler itself, would have changed a shared header.
- **A step doesn't wait for a file that has just arrived either.** The refresh that follows every change gives the file its place. A listing waits up to 50 ms for such files, so that one new photo appears where it belongs at once.
- **An edited photo keeps its place** until it has been read again, instead of jumping to the end.
- **The final order is a layout change, not a reset**, so delegates and thumbnails stay. The view follows the cursor if it is on screen, else the first photo on screen; at the top it stays at the top.
- **The status line** says "Sorting by date taken…" while the order is partial and "Sorted by date taken" once it is whole, unless something else has been said since.
- **Any key ends the wait**, also one that does something else, as the lead asked ("Escape or another key"). Escape keeps its usual effect as well.
- **Refused reads** are tried again every 15 ms by the waiting worker. The contract now says so.

## Open questions for the lead

1. *Settled in the second round:* the line in the header has no fixed limit any more.
2. A feature that called `requestAllMetadata` can't call it off when it is switched off; only leaving the folder, hiding the grid or a new listing does. You asked that it stops when no feature needs it. That takes a new call in `directory_entry_model.hpp`, for example with A4, its first user.
3. Two readers were faster in all three runs, 0.65 to 1.05 ms a photo against 1.34 to 1.98 ms, but only in a script and on an SSD. Do you want them tried in the app? They would take a second slot from the thumbnails.
4. A step lists the folder again, on `main` as well: about half a second with 10,000 files, and many seconds with 100,000 on a busy PC. That deserves a packet of its own.

## Unverified

- A step among 100,000 real files, compared with `main` (see "Measurements").
- The suites named under "Before the last change to the header" after that change, which touches one line of `ui/PhotoGrid.qml` and one test.
- That `beingRemoteIsNoChangeOfTheFile` failed for the reason that is now fixed (see "Tests").
- Linux and `folder_grid`: only through the PR's hosted jobs.
- Real cards, network shares and hard disks: simulated with the scheduler's path override. The cold measurement used new files on this PC's SSD.
- That a screen reader speaks the line once: the call is made once, but no screen reader was run.
- Closing the window with a drive that hangs: the model's second pool, the controller's pool for sort keys and the header readers may each add up to 1 s. One shared limit would be better (finding 6 of the second review, left for later).
