# B2-SLIM-B3 (a) review, third round: what an interruption left behind

**Verdict: CHANGES REQUIRED**

| | |
| --- | --- |
| PR, branch | 125, `claude/b2-slim-b3` |
| Reviewed | `git diff 69f6334d 939f3c77`: 11 files |
| Not reviewed | PR 126, which `69f6334d` merges, and the window in PR 129. The window was read only to see whether the interface is enough for it |
| Earlier rounds | `B2-SLIM-B3-REVIEW.md` and `B2-SLIM-B3-REVIEW-R2.md`, on branches of the same names |
| How | By reading only. Nothing was built or run |

The findings A to H are dealt with in the code, and no compile error was found, also not in the Windows branches. One new test can't pass on correct code, so the head can't pass its gate. The fix for it is one word.

One finding and a few notes were sent to the lead.

## Blocking

### 1. `whatAnEarlierCheckCouldNotMoveBackIsCounted` fails on correct code

`tests/restart_report_tests.cpp:978-1011`. The test needs a first check that can't finish, because its second item is on a drive that is away. But both items are of the kind `BatchRename` (line 990), and the engine never judges that kind when nothing is held: `byPlace` answers "unknown" for good before it looks at a drive (`operation_journal_reconcile.cpp:470`). So the first check settles both items.

| At the second start | Expected by the test | What comes |
| --- | --- | --- |
| `notStarted` | 1 (line 1006) | 0 |
| `unknown` | 1 (line 1007) | 2 |

With it, point E has no working test, and the prepared fault X30 would show nothing. Fix: make both items `Kind::Rename`. By reading, the engine then waits for the drive at the first check, finds the second item not started at the next one, and all of the test's numbers fit.

## The second review, one by one

| | Point | Now | Where |
| --- | --- | --- | --- |
| A | An unclear result without a row | **Closed** | `restart_report.cpp:214-217` asks whether the operation has a row for something open. Lines 248-249 give the first row and every unclear one a place in a full list |
| B | Announced again when the drive goes away | **Closed** | Line 213. See note 4 |
| C | An operation disappears while its record is in use | **Closed**, but for the case that the handoff names | Lines 187, 283 and 297; `operation_journal.cpp:432-436` |
| D | Put back answers "unwritable" although the file has its name | **Closed** | Line 78 and the header |
| E | "Everything went through" isn't always true | **Closed in the code**, not tested | Line 335. See finding 1 |
| F | A list that is cut without saying so | **Closed** | Lines 311-312 and 347 |
| G | Missing tests | **Closed** | `whatIsNotListedIsCounted`, `aLookStopsInTheMiddle`. It is right to keep `aNewerLookWins` as a check of the order only |
| H | Small things | **Closed**, but for note 3 | Line 286, the header, the contract and the handoff |

## To fix, not blocking

1. **Looking again asks every drive again.** The timer calls `lookNow` with its default, which is a new look at every operation (`restart_report.cpp:390` and `417`). It runs whenever an operation seems to run, and that includes a long copy in this window. So a drive with a kept file is woken up to once a minute for as long as the copy takes. `Again{false, 0}` is enough: a row that is in use is never used again (line 286), and a changed record has another revision.
2. **A long path to the settings folder on Windows.** `Core::preimages` uses `std::filesystem::directory_iterator` now (`operation_journal.cpp:87`). `QDirIterator` adds the prefix for long paths and this doesn't, and the program has no `longPathAware` manifest. In a folder of about 260 characters the listing would always fail. Then nothing is ever pruned, settled or discarded, and the state stays "partly". Use the helper that adds the prefix.
3. **A held file on a drive with another number stays "later".** The header says that the next check looks at it, but no check can settle it (`operation_journal_reconcile.cpp:1099`). The unclear row already uses `renumbered` for this (`restart_report.cpp:216`); the file row should too.
4. **The mark of note B is given to every row that is away,** not only when the place is the item's own (line 213). A held file that was never shown then counts as seen while its drive is away, if the result of the same operation was. When the drive is back, the file is announced, so nothing is lost.
5. **`whatIsNotListedIsCounted` depends on the clock.** Two operations are begun one after the other, and the test expects them in that order. When both begin in the same millisecond, the order is random (`operation_journal.cpp:447`), and the test sees 10 rows and not 11. This is possible on a very fast disk. Wait until the clock has moved on, with a deadline.

## What was asked

- **An operation with something open always has a row,** also when the 500 places are full. There are two exceptions: before the first check, when the state is "unchecked", and while another window checks it for the first time. The handoff names the second one, and the service looks again by itself then.
- **"Partly" and looking again.** There is no busy loop: it waits 5 seconds, then twice as long each time, up to a minute, and only one such look can wait at a time. The look runs on the worker, and nothing on the calling thread asks a disk. The timer belongs to the service and ends with it, and a look that is running sees the stop request. It ends when nothing is in use any more. When the journal's folder can't be used at all, the state is "unavailable", and nothing looks again by itself.
- **When the folder can't be listed,** a look says so, and Discard refuses with "busy". Pruning and dismissing refuse too (`operation_journal.cpp:119-120`, `230-232`).
- **Known and left: the folder is gone, and the drive has another number and another place.** Discard refuses for good. That is acceptable for 1.0. It can't be told from an unplugged drive, refusing loses nothing, and "Don't show again" is there. It also matches the decision of December 25. Letting the person discard after a clear warning belongs to "This drive is gone for good" in 1.1. The handoff should say that Windows has the same case: a card that was formatted has another number, and that is an everyday thing for a camera.

## Tests

- All others can pass and can fail, by reading. What each fault would do wasn't tried: the 39 prepared faults have not run, as the handoff says, and AGENTS.md asks for the results before a handoff.
- No fixed sleep was added, no deadline is under 10 seconds, and every folder is made by the test itself.
- Not covered: a source on another drive than the target (`sourceMount`), and the longest wait of the timer.

## Is the interface enough for the window in PR 129?

Yes for points A to H. The window has to follow in these places:

- `discard` takes three arguments now. The call with two fails.
- `lookAgain()` calls `check()` for every state but "ready". For "partly" it should call `refresh()`.
- Discard may not be offered when `copies` is -1. The window goes by the state, and a damaged record that is in use has the state "damaged" and -1.
- After "unreadable", the second question has to use the row as it is then, not the one from before.
- "partly", "unconfirmed", `restoredNotListed` and `unclear` in the report need words.

## Unverified

- Everything here is by reading, finding 1 included.
- This head has never been compiled, on Linux or on Windows, and has no hosted checks.
- The faults X1 to X38 and X4c: not run.
- A real drive with another number, a real unplugged drive, and two real windows.
