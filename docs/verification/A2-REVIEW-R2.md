# A2 review, second round: the whole stack

- **Reviewer:** a fresh session that implemented none of it and did not write the first review
- **Reviewed:** `git diff 3b15f713 2c76f897`. Part 1 is PR 101 at `404f1da6`, part 2 is PR 104 at `39316603`, part 3 is PR 105 at `2c76f897`.
- **State of this document:** first findings from reading. Test runs follow.

## Verdict

**CHANGES REQUIRED**, because of finding 1. `fresh-review` is not posted.

## Blocking

### 1. Which photos a partial order knows depends on the file system (parts 1 and 3)

The hosted `linux-viewer` job fails in `meta_roles`, the same way on its retry: `theGridAndTraversalShareAPass`, `aPartialOrderChangesOnceMore`, `theBackgroundStopsWhenNobodyShowsTheFolder` and `aFileThatComesLaterGetsItsPlace`. The tests are right and the product is wrong.

`readSortKeys` reads files in the order in which its caller passes them. `sortedImageFiles` passes natural name order. The grid's `scan` (`src/app/directory_scan.hpp`) and `listDirectory` (`src/core/directory_listing.cpp`) pass them as the file system lists them: in hash order on ext4, usually in the order of creation on exFAT, alphabetically (p1, p10, p2) on NTFS. So on Windows, too, the photos that have a place after 4 s depend on whether the grid or the navigation worker lists the folder first. The whole order is not affected.

Wanted:

- `scan` and `listDirectory` pass the images in natural name order. `scan` already has a name key for each entry, and it can sort outside the pass's lock.
- When a first order starts, `readSortKeys` puts what is already queued in the caller's order as well. `FolderPass::readAgain` queues in the order of an `unordered_map`, so F5, leaving and coming back would otherwise give a chance order again.
- A test that fails on Windows too: a listing that delivers its names in reverse, with p1, p2 and p10 and a limit of two reads.
