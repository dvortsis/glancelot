# KEPT-FILES-SINGLE-SPEED handoff: "Move all" with one file in each change

"Move all to Recycle Bin" got slower on Windows for changes of one file each, while it got faster for a change of many files. This packet takes out the reading that only changes of many files need.

| | |
| --- | --- |
| Branch | `claude/kept-files-single-speed`, PR 172, a draft against `lead/integrate-20` |
| Exact base | `0cb74c7a43ed138be3e0a9cc39fa5ec76f5d29a5`, the tip of PR 154 and of batch 20 |
| Code and tests | `git diff 0cb74c7a c86abb3d` |
| State | Not compiled and not run yet. Whether it helps on Windows is open: see "Unverified" |

## The numbers that it starts from

`manyOfThem` on Windows, one run each:

| | `0fe98563` | `0c6b0473` |
| --- | --- | --- |
| 250 changes of one file | 2.7 s, 11 ms for each file | 8.4 s, 33 ms for each file |
| One change of 500 files | not done after 120 s | 13.3 s, 26 ms for each file |

The check of the list before it took the same time in both runs, so the machine as a whole wasn't slower.

**What is suspected, not measured:** since `0c6b0473`, the record was opened and read again right after each entry was written. On Windows, opening a file that has just changed may have to wait, for example for a virus scanner.

## What changed

- **`KnownRecord`** (`src/app/operation_journal.cpp`, `operation_journal_internal.hpp`): after an entry, only the record's file, size and time are looked at. The entry is read when the next file belongs to the same record. With one file in each change that never happens.
- **The hook `ReadPart`**, for tests: `items()` or `trashBackup()` is about to open a record to read a few of its lines. `Scan` was there already. It changes nothing in the program.
- **`ui/RestartReport.qml`**: when an entry of the list changes its height, whatever has the focus in the list is brought back into sight. Before, only the open row and the button of a folder did that. It is a note of the review of PR 154.
- **`docs/contracts/OPERATION-JOURNAL.md`**: one sentence about when the entry is read.

The record's format, the locks, the order of the steps and the public header are unchanged.

### Why a later read can't take another window's entry for its own

What is known is used for a move only with the operation's lock held, and only if all of this holds at that moment:

- It is the same file, with the same time as right after the entry was written.
- It is exactly as long as what was read before plus this one entry, by its path and as an open file.
- It ends with exactly the bytes of this entry.
- Read on from the end of what was known, it has one good record up to its end.

Another window's entry would come after this one, so the record would be longer. In every other case all of the record is read again, and the kept copies are listed again. These are the same comparisons as before.

A look at the list during the move doesn't take the lock, as before. It makes the same comparisons, and what it reads isn't kept for the moves.

## Decisions taken

| Decision | Why, and what else was possible |
| --- | --- |
| The record's file, size and time are still looked at right after the entry | The comparison stays as it was, and it needs the time from that moment. If this look turns out to be what takes the time on Windows, the test shows it by itself |
| The last line is still read before the first move out of a record | It is what the next comparison needs when the trash refuses the file |
| A look between two moves of one record reads the new entry, and the next move reads it again | To keep the result of the look would mean that something read without the lock is used for a move. In a change of many files it is one more short read for each file |
| `theWorkGrowsWithTheFiles` has 200 and 400 files in all rows | With 500 and 1,000 the program took 207 seconds on Windows. Its times can't be compared with those of the earlier runs. `manyOfThem` keeps its sizes |

## Tests

| Test in `tests/kept_files_clear_tests.cpp` | What it shows |
| --- | --- |
| `aChangeOfOneFileIsNotReadAgain`, new | 100 changes of one file: no record is opened to read after the entry of its file. It prints how often each record is opened, the bytes, and the time by step |
| `aRecordThatIsAnotherIsReadAgain`, three new rows | "its last line another one": as good and as long as the one that was there. "looked at, then left": a look in between has the new entry, and the next move doesn't list the copies again. "looked at, then another window adds to it": a look in between doesn't replace the comparison |
| `theWorkGrowsWithTheFiles` | Smaller sizes, the same limits |

The failure cases are those of `KEPT-FILES-CLEAR-HANDOFF.md`. Each row of `aRecordThatIsAnotherIsReadAgain` now changes the record while its last entry hasn't been read yet.

## Fail-before evidence

**Not run yet.** Each fault has its own name; its `mut_` entry has to fail, and `ok_kept_files_clear_tests` has to pass.

| Fault | Test that should fail |
| --- | --- |
| K39: the entry is read at once, as at the base | `aChangeOfOneFileIsNotReadAgain` |
| K40: the new entry is left out | `aRecordThatIsAnotherIsReadAgain`, the rows "looked at" |
| K28 to K38, adapted to the new code | As in `KEPT-FILES-CLEAR-HANDOFF.md`. K30 now fails in the row "its last line another one" |

The base has no hook for reading a few lines, so the base itself can't run the new test. K39 puts its behaviour back.

## Grant check

`git diff --name-only 0cb74c7a..HEAD`: `src/app/operation_journal.cpp`, `src/app/operation_journal_internal.hpp`, `src/app/operation_journal_reconcile.cpp`, `tests/kept_files_clear_tests.cpp`, `ui/RestartReport.qml`, `docs/contracts/OPERATION-JOURNAL.md`, this file, and `docs/handoff/KEPT-FILES-CLEAR-HANDOFF.md`, which the lead asked to bring up to date here. All are granted.

## Test output

None yet.

## Unverified

- Everything until the runs are through, on Linux and on Windows.
- Whether the time on Windows comes from that reading. The Windows plan runs `kept_files_clear` at the tip, and then the same test with K39, so that both ways are timed on the same machine.
- That a change of 500 files doesn't get slower on Windows (13.3 s before).
- The change in `ui/RestartReport.qml` has no test that fails without it. The case, an entry above the focused button that gets its height one layout later, was read from Qt's source and not seen.
- The time by step counts from one observed moment to the next. What lies between two of them belongs to the first.

## Skills

The ones that `KEPT-FILES-CLEAR-HANDOFF.md` names were read for this window. The one line here changes when an existing function is called, not how anything looks.

## Open questions for the lead

None that block.
