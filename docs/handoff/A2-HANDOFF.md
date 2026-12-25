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
