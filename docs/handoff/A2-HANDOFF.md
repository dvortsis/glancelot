# A2 handoff: shared photo metadata, and the orders by date taken and dimensions

Two stacked PRs, as the lead agreed: `claude/a2` (this part, the order path) and `claude/a2-ui` (the roles, the visible window, the key pass and the interface). The second part adds its own section on its branch.

- **Branch:** `claude/a2`, PR 101
- **Code tip:** `45ea4e17`. Commits after it change only this file.
- **Exact base:** `a3df49fcc2f0e0f3bf4297b88ce005e9200c5e33` (`main`). Not stacked.
- **Contract:** `docs/contracts/META-ROLES.md`, and R3-N9 in `docs/verification/PHASE2-CONTRACTS-REVIEW-R3.md`.

## What a user gets

- Two more file orders, by date taken and by dimensions, the same in the grid, the filmstrip and next/previous. In this part only a settings file can choose them. The names in Settings and on the button come with `claude/a2-ui`, so the two should land together.
- A photo without the value goes after those that have it, in both directions, in name order. No other date stands in for a missing date taken.
- The grid keeps showing its old order until the new one is ready, and changes once. A folder that opens in such an order shows its photos in name order meanwhile if the reading takes longer than the usual patience (R3-N9).

## How it works

- `src/app/metadata_keys.*` reads the first 64 KiB of a file and takes date taken, offset, dimensions, orientation and rating from JPEG, PNG, WebP, TIFF and TIFF-based RAW headers; GIF and BMP give dimensions. It never decodes, and it opens a file only for that one read.
- One header is read at a time in the whole process, in turns of about 8 ms, each with an `IoScheduler` lease at `JobPriority::Metadata`. On an SSD one background slot stays free for thumbnails. Where there is one slot, a refused thumbnail goes first. A read that hangs for 2 s no longer holds up other folders.
- One pass per folder. The grid's listing worker and the navigation worker share its record: the second waits, and gets the same answer without reading. Steps and refreshes read only new or changed files.
- When the folder budget (20,000 files, or 4 s on storage that isn't known to be an SSD) ends first, the unread files go last everywhere and stay there, so that traversal and the grid can't disagree. The next pass goes on when the user comes back to the folder or picks the order again.

## Files, and the grant check

`git diff --name-only a3df49fc..claude/a2`:

| Files | Why |
| --- | --- |
| `include/glancelot/navigation.hpp`, `directory_listing.hpp`, `directory_entry_model.hpp` | The diffs under "Applied by A2" in the contract, and two comments that named A2 as future work. **Granted by the lead in writing for this packet**, exactly these. |
| `CMakeLists.txt` | One `include` line, in the packet's brief |
| `cmake/MetaRolesTests.cmake`, `tests/meta_roles_tests.cpp`, `tests/meta_roles_test_support.hpp` | New, this packet's |
| `src/app/metadata_keys.cpp`, `.hpp`, `src/core/sort_keys.hpp` | New, this packet's |
| `src/core/navigation.cpp`, `directory_listing.cpp`, `src/app/directory_scan.hpp`, `directory_entry_model.cpp`, `viewer_controller.cpp`, `settings_policy.cpp`, `app/main.cpp` | The contract's migration table |
| `src/app/metadata_parser.cpp`, `metadata_payload.hpp` | Not in the contract, which says the HUD's parser stays untouched. Its rule for the size of a RAW photo is now callable as `detail::rawPhotoSize`, so that the HUD and the order can't disagree. Its behaviour is unchanged. |
| `docs/WORK-QUEUE.yaml` | The A2 row: state and branch |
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

## Failure and cancellation cases covered

A header cut at every length, a cyclic directory, a directory or date outside its block, no frame, no picture, an empty file, a missing file; metadata behind the read limit; busy slots (waiting uses the time budget), a hung read; a cancelled pass that another worker takes over, a cancelled waiter; a file that changes while the folder is read; a newer order during a pass; the grid hidden during a pass; a deleted current photo; an unknown key in the settings.

## Decisions taken

- **Which date.** Only `DateTimeOriginal`, checked for plausibility. Zeros, blanks and impossible dates count as missing: nothing is better than a wrong date.
- **When a partial pass goes on.** The contract leaves it open (R3-N9). Going on at every listing would reorder the folder under a user who steps through it, so only a new visit or a new choice of the order does it.
- **The record is separate from the cache.** The cache can learn a file's date in between, for example from the grid's visible window. If a listing used that, the grid and traversal would order the same folder differently.
- **Damage.** From a header whose structure is broken nothing is used. A header that is merely cut by the 64 KiB limit gives what is there. If the frame of a JPEG lies behind the limit, the camera's own dimensions are used.
- **Waiting for a slot** retries every 15 ms instead of on `admissionAvailable`, which is delivered through the GUI thread. The wait ends at once on cancellation.
- **`xmp:Rating` goes before EXIF's rating.** A light scan finds it by its usual prefix; the culling code that edits marks has its own XMP reader.
- **`sortPending` is also true for the short time of a refresh** under these orders. A progress sign for it should have a delay.

## Open questions for the lead

1. `docs/contracts/META-ROLES.md` still says that no string parses to the two keys and shows an `overlay`-free `MetaKeys`. Do you want it amended in a docs PR?
2. The reader parses untrusted headers. The contract gives its fuzz target to F4; `readMetaKeys` takes a path, so F4 may want the parser itself exposed.
3. Not read, so their photos go last: CR3, RAF, ORF, RW2, HEIC, AVIF and JPEG XL, and a TIFF whose directory lies beyond 64 KiB, which is where many programs write it. Is that good enough for 1.0? Reading a second block at the directory's offset would fix the TIFFs but needs a contract change.

## Unverified

- Linux: only through the PR's hosted jobs.
- Real network shares and hard disks: simulated with the scheduler's path override.
- Timing at 100,000 photos: needs the gate lock. Next/previous waits while the first pass over a folder runs, as the contract says; on an SSD only the limit of 20,000 files bounds that wait.
- AgentMemory was unavailable in this session.

# Part 2: the roles, the visible window, the key pass and the interface (`claude/a2-ui`)

- **Branch:** `claude/a2-ui`, PR 104, stacked on PR 101
- **Code tip:** `f119f247`. Commits after it change only this file.
- **Exact base:** `7889637f`, the tip of `claude/a2`, on `main` at `a3df49fc`. The branch was cut at `3012c0f2`; the later commit of part 1 only changes this file and is merged in.

## What a user gets

- Settings, File order: "Date taken" and "Dimensions". The order button in the top bar shows the same names. The `sort` command still cycles through the four old orders, as the contract says.
- The grid reads date taken, dimensions and rating of the photos on screen in the background. Nothing shows them yet: that is for C2 (ratings), A3, A4 and A6.

## How it works

- `PhotoGrid.qml` asks for the rows on screen at most ten times a second while the view moves, and once more where it stops. No delegate asks for anything.
- `requestMetadata` replaces the window before it: at most 512 rows, and only one job, which takes the newest window. Its reads go before a pass over a folder.
- `requestAllMetadata` runs over the whole folder, also over rows that a filter hides, within the folder budget. Called while a folder is still arriving, it starts with the definitive rows.
- The values stay in `MetadataKeyCache`, keyed by path and revision. `data()` looks them up there, without I/O. So a row that moves keeps its values, a changed file loses them, and a folder that was sorted by date taken has its roles ready without any request.
- `setRatingOverlay` (for C1) is asked on the display path and in the key pass, never by a sort. Until an installed overlay has been asked, the rating is undefined and the state isn't `ready`. After writing a sidecar, C1 calls `MetadataKeyCache::invalidate` and requests the row again.

## Files, and the grant check

`git diff --name-only 7889637f..claude/a2-ui`:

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

## Measurements

- 10,000 rows, `requestMetadata` and the ticks after it: the longest work on the GUI thread was 0.66 ms (best of three: 0.66, 0.83, 0.66), measured in a build slot. The test's limit is 8 ms.
- Stepping through 100,000 photos beside `main`, and files that were never opened: measured with part 3 (`claude/a2-background`), whose behaviour is the final one.

## Decisions taken

- **The grid asks although nothing shows the values yet.** The lead's brief wants the visible window read now, and it makes a later sort by date taken faster. The cost is one 64 KiB read per photo on screen, behind refused thumbnails. If you'd rather have no reads without a consumer, C2 can switch on the one timer in `PhotoGrid.qml`.
- **Values stay in the cache instead of a second copy in the model.** The contract speaks of role storage in the model. One copy can't disagree with itself, and `data()` still reads no file.
- **A new sort doesn't stop the window's reads.** The contract stops them at `setSort` and `setIncludeHidden`. Results are applied by path and revision, so an old one can't land on a wrong row, and the photos on screen would otherwise stay blank while the folder is read for its new order. Leaving the folder, hiding the grid and a newer window do stop them.
- **A read that had already started when its window was replaced is kept** in the cache, so its row may become `ready` outside the last window.
- **"Date taken"** instead of "captured": it is what file managers and photo programs call it.
- **The catalog was edited by hand** with the project's own `pseudo()` function, because `lupdate` isn't installed here and nothing may be downloaded.

- **A read that hangs on a dead share** keeps one of the two threads and its lease. The next folder gets its own job and doesn't wait for it. With two hung reads, the grid's metadata waits until one returns.
- **Three fixed waits** in the model tests, some of them from part 1, carry `sleep-ok` with their reason. They are marked in this part, so that part 1's head stays where its review is pinned.

## Open questions for the lead

**Three places differ from the frozen contract. Please confirm them or send them back:**

- The role values live only in the bounded cache, not in the model. If the cache is cleared or evicts a row, that row is `unrequested` again without a `dataChanged`, and `requestAllMetadata` does nothing more for that listing. A3 and A4 need to know this, and so does whoever adds "clear caches" (E2): it should refresh the grid.
- `setSort` and `setIncludeHidden` don't stop the window's reads (see "Decisions taken").
- A refused read tries again every 15 ms on its worker instead of on `admissionAvailable`, which is delivered through the GUI thread. This is part 1's code.

Other questions:

1. The details list still shows the modified time under the order by date taken. A6 owns the columns; until then a user can't see the value that the list is sorted by.
2. The interface doesn't say yet that an order is partial (`sortPartial`), or that it is on its way (`sortPending`). Which packet should show it? I'd put one line where the 100,000-item notice is.

## Unverified

- Linux, and the full suite: only through the PR's hosted jobs. A stacked PR may not run all of them until its base is `main`.
- `folder_grid` was not run on this PC; the hosted `viewer` job and the gate cover it.
- Acceptance "a chip filter and a rating group settle once the pass ends": those features don't exist yet (A3, A4). The tests cover what they will use, `metadataPending` and the rows' state.
