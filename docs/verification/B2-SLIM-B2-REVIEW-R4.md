# B2-SLIM-B2 review, round 4: the fix after round 3 (PR 106)

**Verdict: APPROVED.** Finding 1 of round 3 is fixed in both branches. Three small notes, none of them blocking.

- Head: `fc1b3e6fdcca2a0fec5a4a0d89e6f6f88e293623` (`claude/b2-slim-b2`).
- Reviewed: `git diff 000f8870 fc1b3e6f`. Rounds 2 and 3 (`B2-SLIM-B2-REVIEW-R3.md`) cover the code before that.
- Same reviewer as in round 3, who implemented nothing here. Tried on Windows, in a temporary folder of its own.

## Round 3, point by point

| Finding | Now |
| --- | --- |
| 1. Recovery marks a kept copy in one of three branches | Fixed. The probe of round 3 on the new code: the copy is marked and stays with a missing drive, with another volume in its place, and with a damaged record |
| 2. A folder with both `notes` and `notes.` stops the transfer | Unchanged (tried). The lead moved it to the next packet, before `install()` |
| 3. The contract on Discard | Corrected. It says what Discard leaves behind and when |
| 4. Missing tests | The test for a copy that gets a name in the end now also checks that it isn't marked |

## What is marked, and what isn't

| Case | Result |
| --- | --- |
| The original is there, record healthy or damaged | Not marked (new test) |
| The copy has a second name | Not marked (new test) |
| An operation that still runs, also with a damaged record | Not touched, because its lock is held (tried) |
| A file that the record names as a copy, but not under a temporary name of ours | Not marked (tried with a record whose name was changed to `mine.tmp`) |

## Notes, not blocking

1. **A test is missing for the result.** With an original that can't be read right now, the operation has to stay open, so that the next start looks again. The mutation that settles it as unclear instead (X4) survived the five test functions that were run. The code is right.
2. **A link count of 0.** `keepPartial` marks only at a count of exactly 1. `linkCount` also gives 0 when the count can't be read, and a file system may report 0 itself. "Fewer than 2" would mark such a copy too and still leave one with a second name alone. By reading.
3. **Order in `byPlace`.** The target is looked up before the partial, and one that can't be read right now ends the check there. Dealing with the partial first would make the mark independent of that.

## What I ran

`operation_journal_tests` on this head, Release, offscreen:

```
SKIP   : OperationJournalTests::crashBetweenLinkAndUnlink()
Totals: 173 passed, 0 failed, 1 skipped, 0 blacklisted, 88041ms
```

One change at a time in `operation_journal_reconcile.cpp`, then the two new tests, `partialIsKeptWhenItsSourceIsGone`, `offlineFolderIsLookedAtAgain` and `missingNeedsProof`:

| Change | Failed |
| --- | --- |
| X1: no mark in `byPlace` | the rows "its drive is missing" and "another drive is in its place"; `partialIsKeptWhenItsSourceIsGone` |
| X2: no mark for a damaged record | the rows "the record of it is damaged" and "a later line is damaged" |
| X3: no look at the link count | the row "the copy has a second name" |
| X4: an unreachable original is settled as unclear | none, see note 1 |

## Unverified

- Linux: by reading only.
- The other test programs of this packet weren't rerun here. The fix changes one source file, which only the two journal test programs exercise in this way.
- File systems without link counts, and a real drive that is unplugged.
