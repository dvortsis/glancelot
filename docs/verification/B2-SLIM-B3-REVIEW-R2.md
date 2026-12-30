# B2-SLIM-B3 (a) review, second round: what an interruption left behind

**Verdict: CHANGES REQUIRED**

| | |
| --- | --- |
| PR, branch | 125, `claude/b2-slim-b3` |
| Reviewed | `git diff c6f6aabd bd204de1`, with the fixes `4fed69a8`, `7235d0d0`, `a1a7715e`, `f2c7a1a0`, `7795a0b0`, `f59c939c` and `e8cb6e2e` one by one |
| Not reviewed | PR 126, which this sits on, and the window in PR 129. The window was read only to see whether the interface is enough for it |
| First round | `B2-SLIM-B3-REVIEW.md` on `claude/review-b2-slim-b3` |
| How | By reading only. Nothing was built or run for this review |

Most of the first review is dealt with, and well: open things come first and are never cut below 10,000, the numbers are right, an action does only what its row said, and Discard decides from the disk and not from a cache. One finding blocks: an open result can still be missing from both lists, although in fewer cases than before. The fix is about one line and a test.

One finding was sent to the lead.

## Blocking

### A. An unclear result has no row when its operation also has copies of finished writes

This is what is left of the first review's finding 2. `src/app/restart_report.cpp:203` makes a row for an unclear result only when no file is held **and the operation has no kept copy at all** (`!count`). Copies of writes that went through count too.

How it happens: an interrupted sidecar operation has 20 items that are done, each with its copy. One more item has an unclear result and no copy of its own. The engine gives that answer in at least two cases:

- a new sidecar that another program has written meanwhile (`operation_journal_reconcile.cpp:527-534`);
- a sidecar that was recorded with its batch but not begun yet, and that somebody changed before the next start (lines 549-552).

| | What the person gets |
| --- | --- |
| `unclear` | empty |
| `kept` | 20 rows of type "copy", state "done": earlier versions of files whose change went through |
| Announcement | `unknown` 1, until it was shown once |
| After that | nothing says that a result is open |

When other rows fill the 500 places, the operation has no row at all and is only part of `versionsNotListed`. Then it can't be discarded either, and its record is never pruned. The contract says that unclear results without a file are listed on their own.

No service writes sidecars yet, so nobody can meet this today. The same was true of finding 1 in the first round.

Needed: decide by whether the operation has a row for something open (`piece.rows.empty()`) and not by `!count`; give the row the real number of copies, because `unclearRow` always says 0 (line 131); a test with one finished item that has a copy and one unclear item that has none.

## The first review, one by one

| | Finding | Now | Where |
| --- | --- | --- | --- |
| 1 | Discard removes more copies than the list says | **Closed** | All copies are counted (`restart_report.cpp:172-173`), those of open items come first (`operation_journal.cpp:540`), only finished ones are cut, and the rest is counted (lines 193, 239-241) |
| 2 | An open result on a drive that is away is in no list | **Partly** | The case that was tried is closed: a row, its own mark, and it is repeated until it was shown (lines 198-202, 289-300). Finding A is left, and note B is about its mark |
| 3 | A kept file disappears while another window looks at it | **Partly** | Closed for a record that was settled before, and for a journal folder that disappears (lines 183-187, 380). See note C |
| 4 | "away" when the journal's own folder can't be written | **Closed** | "away" needs a place in `found` (line 550) |
| 5 | The list isn't up to date when the answer comes | **Closed** | Line 389 |
| 6 | The codes can't say what went wrong | **Mostly** | Save a copy and the trash have their own words, and `failed` is there. See notes D and E |
| 7 | An action doesn't know what the person saw | **Closed** | `stillAsShown` (lines 323-332), for Put back and Move to Trash |
| 8 | An old operation loses its kind and folder | **Closed** | Lines 261 and 292 ask for all of them |
| 9 | Every action takes many seconds | **Closed by reading, not measured** | An action looks at its own operation only (line 414), a look reads the folder once, only open items are read, and both loops ask the stop token |
| 10 | Seven changes that no test noticed | **Closed by reading** | Each has an assertion now that would fail. None of the runs has been made |

The notes of the first round are dealt with too: what was seen is kept while a drive is away (line 288), waiting looks are joined into one (line 464), and `kept` in the announcement counts what isn't listed. A drive that hangs still blocks every action, as the lead decided.

## To fix, not blocking

**B. What was seen is announced again when its drive goes away.** An unclear result was announced and shown, and its record is settled. At a start without its drive, the engine reports the item's own place as away (`operation_journal_reconcile.cpp:709-720`), so the row gets the mark for "away" (`restart_report.cpp:202`). Neither that mark nor the one of a held file was seen before, so the report opens again, with no operation in it. The header promises the opposite (`restart_report.hpp:24`). Held files are right. The row's second mark should be the one of the unclear result when the place is the item's own. `anOpenResultOnADriveThatIsAway` tests only the other order, away first and then back.

**C. An operation that isn't settled yet disappears while its record is in use.** For `list()`, an unsettled operation whose lock is taken is a running one (`operation_journal.cpp:399-411`), so `look` passes over it (`restart_report.cpp:263`), and no "busy" row is made. An operation on a drive that is away is never settled. So while a second window's check waits for that drive, its row is gone from the first window with the next look, and `state` is "ready". The same happens to every unsettled operation when `journal.lock` can't be had, for example in a folder that can be read and not written. There, nothing can be checked either, but the state still says "ready". `aRecordThatIsInUseStaysInTheList` tests only a settled record. Smallest fix: a folder whose lock can't be opened isn't "ready"; and an operation that an earlier check recorded as waiting is "busy" and not running.

**D. Put back can answer "unwritable" although the file has its name again.** That is what `restoreBackup` returns when the drive reported an error while the name was saved (`operation_journal_reconcile.cpp:1072`). With the code alone, the window can only say that the place can't be written to. This needs a word of its own, like "notTrashed".

**E. "Only `done` above zero: everything went through" isn't always true** (`restart_report.hpp:27`). A check can fail to move a file back, record that, and then not finish, because the window was closed or another item was on a drive that is away. The item is `displaced` then, and the next check doesn't count it again (`operation_journal_reconcile.cpp:331`, `359`). `describe` passes on `done`, `failed`, `notStarted` and `unknown` (`restart_report.cpp:314-316`), and none of them has it. If all the others are done, the window then says that everything was done, next to a row with the held file. Count it as failed.

**F. A list that is cut without saying so.** `restored` comes from the engine's findings, which stop at 256 and share that room with everything else that was found. `backupsNotListed` isn't passed on (`restart_report.cpp:285-286`). The header says at most 500. Files that were put back are announced only once, so a number for the rest belongs there. An ordinary interruption has one such file, so this is rare.

**G. Tests that are missing.**

- `filesNotListed` is only ever compared with 0. No test notices when the limit of 10,000 is gone or when what is beyond it isn't counted.
- Nothing stops a look in the middle of a large operation, which was half of finding 9.
- `aNewerLookWins` can't fail any more for the change that the handoff names in V9. With one worker the answers come in order, so the check at line 389 never applies. It does no harm.

**H. Small things.**

- A "busy" row stays after an action on something else, until `refresh()`, because its record has the same revision (line 265).
- When the journal's folder can't be written, a settled record gets the state "busy", which the header explains with another window (line 185).
- The state of a "partial" row isn't in the header. It is empty or "damaged".
- `away` names one place, and there may be more. The window can't know that.
- On Linux the number of a volume is its device number, which can change with a restart or when it is mounted again. Then a file that is really gone counts as away, and Discard refuses for good. Nothing is lost by it, but "Known and left" in the handoff should say it. By reading.
- In `operation_journal_tests.cpp`, the comment that belongs to `acceptUnreadableLooksOnceMore` stands above another test now.

## What was asked about the fixes

- **The number in the confirmation.** After an operation has ended, its copies can only become fewer. A journal that changes in between makes the number too high, not too low. `discard` itself doesn't get the number and doesn't compare it. A file in the journal's folder with a name like a copy and no readable index would be removed without being counted; the journal makes none.
- **The cache.** It serves looking only. `discard`, Put back, Move to Trash and Save a copy read the record anew.
  - *Rewritten with the same size and time:* read again, unless the last writing was over for 100 ms, or 3 s where times have no fractions. After that, an equal time and size mean that it is the same.
  - *A clock set back:* the record's time is in the future then, so it is read again each time.
  - *A network drive:* its clock is compared with this computer's. If it is behind, a scan is trusted too early. Records only grow, so what is appended still shows by the size. What could be missed is damage of the same length, and only in the list.
- **A damaged record.** Everything in it counts as open, so its copies are never cut. Discard needs the second answer, and a place that can't be checked refuses both.
- **Two windows.** Actions hold the record's lock and look anew. Two windows that write `announced.txt` can only cause a second announcement. Note C is what is left.
- **Closing, threads, lifetime.** The worker owns what it uses. An action that still waits when the window closes changes nothing: all but Save a copy look at the stop request first, and that one makes only a new file. A stopped look leaves the last result as it was. Nothing on the calling thread asks a disk.

## The merges

23 merges on the branch since `0d330702`, and one inside PR 126. `git show --remerge-diff` is empty for all 24, so nothing was resolved by hand. After `e8cb6e2e` no merge touched `restart_report.{hpp,cpp}`, its tests or the public header.

PR 126 did change what this packet shows, and it fits: a file that has both names is "later" and offers nothing (`7b7f810d`), and an operation in a folder with a drive error stays unsettled, so it is listed as "later". Note D comes from there.

## Tests and handoff

- Every folder is made by the test itself. There is no fixed sleep but one in a child process at its end, which is marked, and no deadline under 10 s.
- The handoff says truly what ran and what didn't: Linux at an older top of the stack, Windows never, and no run with deliberate faults for the second round. The table X1 to X16 is a plan, and AGENTS.md asks for the results before a handoff. X13 fails no test, as the handoff says itself.
- Since the handoff was written, the top of the stack (`e3b17a44`) passed 30 of 30 programs on Linux, `restart_report`, `operation_journal` and `operation_journal_service` among them. It contains this head, but it changes `restart_report.{hpp,cpp}`, `operation_journal_reconcile.cpp` and both test files. So that is good evidence for this head, but not a run of it.

## Is the interface enough for the window?

Mostly. Rows have what a person needs: where the file is, what it was called, what can be done, and whether it may be the last copy. Missing are a row for finding A, a word for note D, the count in note E and the number in note F. They are cheapest now, before PR 129 is reviewed.

## Unverified

- Everything here is by reading, finding A included. No probe was run.
- Windows: never built. The deliberate faults X1 to X16 and X4c: not run.
- The times of finding 9, on any computer.
- A real drive that is unplugged or hangs, a network drive with another clock, and two real windows.
