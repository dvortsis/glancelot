# KEPT-FILES-CLEAR: review of the faster cleanup

**Verdict at `e1937f97`: APPROVED**, by reading, see "Confirmation of the fix" at the end. What follows is the review of `2215da8c`.

**Verdict at `2215da8c`: CHANGES REQUIRED.** One finding blocks. It is a private finding in `src/app/operation_journal.cpp` and has gone to the lead directly. Its fix is one condition. Nothing else blocks.

This is a verdict by reading. There was no compile log and no test output for this commit, so the run has to be green too before it counts.

| | |
| --- | --- |
| Pull request | 154, `claude/kept-files-clear` |
| Reviewed head | `2215da8c`. `324c6e94` after it changes only the handoff |
| Scope | `git diff 888d20a70c5ef9ca460581fd8eaac3995c959a86 2215da8c`: the journal's engine, `ManyOfARecord`, one line in `restart_report.cpp`, the contract's sentence, two tests, the time limit |
| Method | Reading only, by a new reviewer. Nothing was built, run or measured |

## Blocking

1. Private finding, `src/app/operation_journal.cpp`. Given to the lead.

## Not blocking

1. **The contract leaves out two things** (`docs/contracts/OPERATION-JOURNAL.md:83`).
   - The listing of the kept copies is used again too, and only the copy of the file whose turn it is is looked at.
   - The accepted limit isn't there: another program that changes the middle of a record and keeps its file, size, time and last line isn't noticed until the next round. It stands only in the handoff, which nobody reads later. One sentence for both is enough.
2. **Only the reading grows in step with the number of files.** For each file, `claim()` still copies the whole scan and the list of copies, and `wasAdded()` builds and sorts the scan again. For 1,000 files that is nothing. With the 10,000 that the window can list it may add seconds, on the worker's thread. No change is needed now; the handoff could say it.
3. **The time limit of 600 seconds is for a slow or failing run, not for the moves** (`cmake/KeptFilesClearTests.cmake:9`).
   - The new test makes 3,600 sidecars with their records, and each of them is synced. That takes the time, also when the moves are fast.
   - On Windows the program took 187 seconds at `0fe98563`, and 120 of them were the row that failed. What the new rows add isn't known yet.
   - The higher limit is reasonable, because a failing row then reports its numbers before CTest ends the program. If the first Windows run shows that the rows are slow, 200 and 400 files in all three rows show the same growth.

## The questions

1. **The comparison in `claim()`.** Answered to the lead.
2. **The checks before a move.** All of them are still made for each file right before its move.
   - The item's own intent, outcome and checksum lines are read from the disk with their checksums. The links on the way, the held file, its original name and the check in `executeDeletion` are unchanged.
   - What is taken over from the file before is that the record is whole, and that it names every kept copy. Nobody adds a copy to an operation without its lock.
   - Two copies for one item, such as `-1.bin` and `-01.bin`: only the item's number counts for this check, and both have it. The comparison uses the exact name, and if the sizes differ everything is read again.
   - A copy that was replaced: with another size, everything is read again. With the same size, `mayGoWithOthers` compares the content of the copy with the held file before each move. `trashBackup` itself never relied on the copy's content.
   - A name that differs only in capitals: on Windows the listing doesn't count it, but the look finds it, so everything is read again. On Linux it is another file, before and now.
3. **`wasRead()` and `wasAdded()`.** Both run with the lock held.
   - `wasRead` keeps nothing for a record that isn't good to its end, that had a torn last line, or that isn't the same after the read as before it.
   - `wasAdded` reads what was added from the disk, and keeps it only if the file is the same one and has grown by exactly this entry.
   - A record that changed while the trash was busy is found before the entry is written, and nothing is kept then.
4. **The end of `trashBackup()`.** The order is still: move, then add the entry and sync it.
   - What is known is dropped before the entry and comes back only after the sync succeeded. A failed write or sync leaves nothing.
   - It is only in memory, so a crash or a kill leaves the same states on the disk as before: the file is gone and the entry is there or not. The next start handles both.
   - There is one more look at the record between the move and the entry. That makes this moment a little longer and adds no new state.
5. **`Core::scanned()` without the lock.** It feeds `items`, and `stillHeld`, which has the lock. The entries that `items` returns come from the disk. An outdated answer can only let a file go on to `trashBackup`, which decides again with the lock held, or make it stay. That was so before.
6. **Lifetime.** Nothing can point to an object that is gone.
   - Every destructor clears the pointer. Two objects on one thread end with no memory at all, which is slow and safe. Debug builds stop there.
   - An exception, an early return and Cancel all leave `takeAll`, and its object ends with it. The second round starts with a new one.
   - Another thread, and so the worker of a second `RestartReport`, has a pointer of its own. Another journal object in the same process doesn't match and reads everything.
   - The journal outlives the round, because the action holds it.
7. **The contract.** What the sentence says about the code is what the code is meant to do. For what is missing see point 1 under "Not blocking". The limit itself is acceptable: no window of Glancelot makes such a change, and the entries of the file whose turn it is are checked in any case.
8. **The tests.**
   - `aRecordThatIsAnotherIsReadAgain`: each row differs in one point. "Another window" gets its old time back, so only the size differs. "Replaced" keeps size, time and last line, so only the file number differs. "Its last line damaged" keeps file, size and time. Without the matching comparison each of them fails. "An entry that failed" can't fail by itself, as the handoff says.
   - `theWorkGrowsWithTheFiles` fails with the old code: with twice the files it reads and lists about four times as much. 2.1 leaves about 5 %. By estimate, short reads at the end of a record and one more read of the whole record use one or two of them.
   - There are no fixed waits and no deadlines under 10 seconds.
9. **Compile errors.** None found for GCC or MSVC.
   - Every caller of `claim()` and `openHeld()` was looked at, and every place that makes a `Claim` or a `HeldItem`. None of them uses a list in braces.
   - Also looked at: the conditionals in `claim()` with a constant reference on one side and a temporary on the other, the optional item, the pointer to a type that the header only declares, `sameFile` beside the one in `metadata_keys.cpp`, and `GetProcessIoCounters` in the test.

## Unverified

- Compiling, all tests and the faults at this commit, on both systems.
- The time for 500 files of one change on Windows.

## Confirmation of the fix

**`e1937f97`: APPROVED**, by reading. Reviewed: `git diff 2215da8c e1937f97`, and the handoff at `24c7d139`, which changes nothing else. There is still no compile log and no test output, so the run has to be green first.

- **The blocking point is settled.** `KnownRecord::isStill()` now also compares the size of the open record. In `claim()`, the operation's lock is held from there until the record is opened for writing.
- **A size that can't be read** doesn't match, because a known record is never empty. Then, as when the record can't be opened, all of it is read again. If that fails too, `claim()` refuses, and the file stays where it is.
- **The contract's sentence is true now.** It names the listing of the kept copies and the accepted limit. "Only by the next action" is the latest moment: a second round of the same action already reads everything again.
- **The handoff** names the work in memory that still grows faster than the number of files. It also says that the new comparison has no test row of its own, and that fault K28 takes both comparisons away.
- **Compile errors:** none found. Both sides of the new comparison are `qint64`.

Of the points that don't block, the first is done and the second is named. The third, the time limit, waits for the first run on Windows.
