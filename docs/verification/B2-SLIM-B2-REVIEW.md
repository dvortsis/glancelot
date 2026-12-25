# B2-SLIM-B2 review: the services follow the operation journal (PR 106)

**Verdict: in progress. This is the early version: reading findings only, not yet confirmed by running.**

- Head: `0b6372b485614eb86bf6dc35440592da2deae177` (`claude/b2-slim-b2`)
- Base: tree `0d3dc94016dfc5fa95f33120bf7ccff5b6c3f1a6`, from `git merge-tree --write-tree f8eb9f72 0b60bfa4`. Part 1 (`f8eb9f72`) is approved separately.
- Reviewer: fresh context, implemented nothing here.

## Reading findings

Likely blocking, being tried now:

1. **The sweep compares whole paths.** `unnamedFiles` looks for an exact path in the records. An unfinished copy whose folder was renamed, or whose drive has another letter, or that is reached through a junction, looks unnamed and is swept after 24 hours, although a record names it. It may be the only copy (`keepCopy`). Comparing the random file name alone would avoid this.

To fix or decide:

2. The final rename to the photo's name is a new step with no retry. A program that has the new file open without sharing deletion makes the whole copy fail with "couldn't be written to this folder". If the unfinished copy can't be removed either, nothing says so.
3. `keepCopy` may give the file a numbered name that neither the record nor its outcome names.
4. `replaceInPlace` without a backup path (a new sidecar) replaces a file that appears after the check. No service calls it yet; C1B will.
5. Read-only handling differs from main without a journal: copies become read-only, and a move to another volume removes a read-only original that main kept. The handoff names only part of this.
6. Without a record, a last copy that could not get any name stays under a temporary name and is swept after 24 hours.

Minor:

7. A same-volume folder move counts the whole tree for the record's size limit, though it records one rename.
8. The POSIX placeholder fallback can leave an empty file under the photo's name after a crash.
9. The handoff says a failed item is recorded at once; for the trash it is recorded with its batch of 64.
