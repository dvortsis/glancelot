# B2-SLIM-B3 (a) review, fourth round: what an interruption left behind

**Verdict for head `9d4f6212`: CHANGES REQUIRED, for one test.** See "9d4f6212" at the end. The verdict for `41816af0` was APPROVED, and the text up to that section is about that head.

| | |
| --- | --- |
| PR, branch | 125, `claude/b2-slim-b3` |
| Reviewed | `git diff 8101178d 41816af0`: 9 files |
| Not reviewed | PR 126, which the branch contains, and the window in PR 129 |
| Earlier rounds | `B2-SLIM-B3-REVIEW.md`, `-R2.md` and `-R3.md`, on branches of the same names |
| How | By reading only. Nothing was built or run |

Everything that the third review asked for is dealt with. No compile error was found, also not in the Windows branches, and each new test can pass and can fail. This code has never been compiled, so the approval says nothing about a build: the runs on Linux and Windows still decide.

The points that the author was given apart from the third review were checked too. The answers and a few notes went to the lead.

## The third review, one by one

| | Point | Now | Where |
| --- | --- | --- | --- |
| Finding 1 | `whatAnEarlierCheckCouldNotMoveBackIsCounted` couldn't pass | **Closed.** Both items are of the kind `Rename`. The first check moves nothing back and waits for the second drive. The second one finds that item not started, and all numbers of the test fit | `tests/restart_report_tests.cpp:1000-1033` |
| Note 1 | Looking again asked every drive | **Closed.** Only what was in use, or has changed, is looked at | `restart_report.cpp:391`; test `lookingAgainAsksNoDrive` |
| Note 2 | A long path to the settings folder on Windows | **Closed for the listing.** See note 1 below | `operation_journal.cpp:47-56`, `98` |
| Note 3 | A held file on a drive with another number stays "later" | **Closed.** It is an "away" row with `otherDrive`, without Put back and Move to Trash | `operation_journal_reconcile.cpp:783-787`, `restart_report.cpp:212` |
| Note 4 | The mark of a result that was seen counts for every row that is away | **Left, with a reason that holds.** Otherwise an unfinished copy whose result was seen is announced again when its drive is unplugged. A file that comes back is announced in any case | Handoff, "Left as it is" |
| Note 5 | `whatIsNotListedIsCounted` depended on the clock | **Closed** | Lines 957-958 |

The handoff and the contract also have the other wishes of that review: the card that was formatted on Windows, and what the window in PR 129 has to follow.

## Notes, not blocking

1. **A journal folder with a very long path still doesn't work on Windows,** for another reason. `FileLock` opens its file without the prefix for long paths (`file_lock.hpp`, `attempt()`), and the name of a lock is longer than what the listing needs. So the journal answers "can't be written" at a shorter path than the one where the listing would have failed. That is older than this change and loses nothing. The handoff's Windows check for a folder of 260 characters will show it. Fix it in `FileLock`, or say in the handoff that such a folder isn't supported.
2. **The log line is wrong when a drive has another number.** `discard` answers "the folder can't be read right now" (`operation_journal.cpp:554-557`), although the folder can be read. The right sentence is in the finding's `message`, which the service doesn't pass on. The person sees neither, because the window makes its own words from `otherDrive`. Fix: use the finding's message as the detail in that case.
3. **`longPath()` and `detail::systemPath()` do the same.** The handoff says to keep only the second one when `main` is merged. That merge is a change in code, so somebody has to look at it.

## What was asked

- **Looking again:** no busy loop. It waits 5 seconds, then twice as long each time, up to a minute. It runs on the worker, asks no drive about an operation that isn't in use, ends when nothing is in use any more, and stops with the service.
- **Discard** takes the two numbers of copies that the question named, and answers "changed" when one of them is another by now. `copies` of -1 fits nothing.
- **The texts** are plain, and none promises that a later check will help when it can't.

## Tests

| Test | Can it fail | Does it pass on this code, by reading |
| --- | --- | --- |
| `whatAnEarlierCheckCouldNotMoveBackIsCounted` | Yes | Yes |
| `whatIsNotListedIsCounted` | Yes | Yes |
| `aKeptCopyOfEarlierContent` | Yes: the pairs (1, 0) and (1, 2) need the second number | Yes |
| `aCopyThatCannotBeCounted` | Yes | Yes |
| `lookingAgainAsksNoDrive` | Yes | Yes |
| `anotherDriveIsInItsPlace`, 4 rows | Yes, each row | Yes, on Linux and Windows |
| `aDriveWithAnotherNumber` | Unchanged but for the helper `renumber` | Yes |

No fixed sleep was added, no deadline is under 10 seconds, and every folder is made by the test itself. The tests in `operation_journal_tests.cpp` that use drives with another number still fit, by reading.

## For the window in PR 129

- `discard` takes four arguments now: `copies` and `openCopies` of the row, then the consent.
- `otherDrive` needs words of its own, in the row and in the answer.

## Unverified

- Everything here is by reading. This head has never been compiled, on Linux or on Windows, and has no hosted checks.
- The prepared faults X1 to X44: not run. AGENTS.md asks for their results before a handoff.
- A real drive with another number, a real unplugged drive, and two real windows.

## 9d4f6212

**Verdict: CHANGES REQUIRED, for the end of one test. The product code is right as it is.**

Reviewed: `git diff 41816af0 9d4f6212`, one commit, by reading only. Nothing was built or run.

**Blocking: `anotherDriveIsInItsPlace`, row "there", can't pass** (`tests/restart_report_tests.cpp:1247-1254`). Its new end expects `Unwritable` from `restoreBackup`, but correct code answers `Conflict`, "this item holds no file":

- The record gets its other number before the first check. That check can't settle the item, so it leaves without recording a result.
- `restoreBackup` acts only on an item for which an earlier check recorded that a file is held. So it refuses before it looks at the drive (`operation_journal_reconcile.cpp:630`).

The prepared fault X46 isn't covered for the same reason: the answer is `Conflict` with it and without it.

**Fix:** a case of its own. Hold a photo with `rig.held("a.jpg")`, let a `check()` record it, call `rig.renumber(true)`, and then expect `Unwritable` from `restoreBackup`, with both files as they were. With X46 that answer is `Conflict`. The lines from `if (!there) return;` on can go.

| Rest of the commit | Result |
| --- | --- |
| Product code, both files | Right. No compile error found. The details went to the lead |
| Note 2 above, the log line | Closed: the finding's own message is used, and the test asks for it |
| `anInterruptedCopyToADriveWithAnotherNumber`, 2 rows | Each can fail, and each should pass on Linux and Windows |
| The other rows of `anotherDriveIsInItsPlace` | Should pass |

A correction of this test alone is mechanical, so the same reviewer may confirm it.
