# Integration batch 5 review

**Verdict: APPROVED**

Reviewer: a fresh-context Claude Opus session that wrote none of this. It also reviewed PRs 54, 57 and 63. This review covers the lead's own commit and the merges; the packets have their own reviews.

| | |
| --- | --- |
| Pull request | 62, `lead/integrate-5` |
| Reviewed head | `8adb18e8496248dbb6649d6d9f24610589f88417` |
| Reviewed commit | `d345646e35c041ccff3bb99833a13f7beff7fca4`, three lines of `tests/operation_journal_tests.cpp` |

No findings.

## The cause

`src/app/operation_journal.cpp:210` prunes in the order (creation time in ms, id). The upper half of the id is random (line 313). If the first operation shares its millisecond with another one, either can be pruned first, so `!ids().contains(oldest)` can fail. The new lines wait until the clock has passed that millisecond, so every later operation has a later time.

Shown on Windows with `pruningKeepsWhatIsNeeded`. In the last two rows, the clock was rounded down to 500 ms steps, in the journal and in the test's wait. That makes equal times normal:

| Test | Runs | First operation shares its time | Result |
| --- | --- | --- | --- |
| New, real clock | 4 | Not counted | 4 passed |
| Old, real clock | 3 | 0 of 3 | 3 passed |
| Old, 500 ms steps | 5 | 5 of 5 | 4 failed, 1 passed |
| New, 500 ms steps | 4 | 0 of 4 | 4 passed |

The failures are the reported one: `'!ids().contains(oldest)' returned FALSE`. The whole program passed once with the new test.

On this PC, 200 operations take about 14 s, so equal times are unlikely here. How often they occur on Linux was not measured.

One other cause is possible: a system clock that is set back during the test. The new lines don't cover that. Nothing points to it here.

## The rest of the test program

By reading, no other test depends on the order of equal times:

- `prunedPast` and `displacedOriginalIsPutBackNextStart` keep no finished operations, so every prunable one goes, in any order.
- `sizeLimitHolds`: at most 3 of the 7 operations fit, so at least 4 are pruned. The first one could stay only if it shared its time with at least 4 others.
- `freshProcessListsInterruptedOperations` compares two lists of the same records, which sort the same way.
- The other uses of `list().at(0)` have a single operation.

## In the app

Nothing in the app opens the journal yet. Only its own sources and tests include `operation_journal.hpp`. For a later caller: operations started by a program within one millisecond are listed and pruned in random order among themselves.

## The merges

- `6249d3c`, `9e87c93`, `77887a4`, `main` (`origin/main` at the time of the review) and `d345646` are in the head. `d345646` is the only other non-merge commit.
- The three batch merges (`8318a78`, `35ddffe`, `8adb18e`) have exactly the content that `git merge-tree` produces, so none was resolved by hand.
- `2bb6ebe` merges `main` into PR 54's branch and has a hand-resolved conflict in `.github/workflows/windows-gate.yml`. It is part of `6249d3c`, which PR 54's review covers.

## Unverified

- The new test on Linux. The gate's Docker part and the hosted jobs on this head cover it.
