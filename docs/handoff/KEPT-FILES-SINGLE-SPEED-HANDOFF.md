# KEPT-FILES-SINGLE-SPEED handoff: "Move all" with one file in each change

"Move all to Recycle Bin" got slower on Windows for changes of one file each, while it got faster for a change of many files. This packet takes out the reading that only changes of many files need.

| | |
| --- | --- |
| Branch | `claude/kept-files-single-speed`, PR 172, a draft against `lead/integrate-20` |
| Exact base | `0cb74c7a43ed138be3e0a9cc39fa5ec76f5d29a5`, the tip of PR 154 and of batch 20 |
| Code and tests | `git diff 0cb74c7a e3e6ac03` |
| Reviewed | `KEPT-FILES-SINGLE-SPEED-REVIEW.md` on `claude/review-kept-single`, at `dfa625b4`, by reading: the journal part approved, CHANGES REQUIRED for one line of the window. New since then: `git diff dfa625b4 e3e6ac03`, see "After the review" |
| State | `c86abb3d` was built with MSVC and passes on Windows. What came after it is one line of the window, two tests of it and one limit in a test, and hasn't been compiled. Nothing has run on Linux |

## The numbers that it starts from

`manyOfThem` on Windows, one run each:

| | `0fe98563` | `0c6b0473` |
| --- | --- | --- |
| 250 changes of one file | 2.7 s, 11 ms for each file | 8.4 s, 33 ms for each file |
| One change of 500 files | not done after 120 s | 13.3 s, 26 ms for each file |

The check of the list before it took the same time in both runs, so the machine as a whole wasn't slower.

**Cause, measured on Windows at `c86abb3d`:** since `0c6b0473`, the record was opened and read again right after each entry was written. Opening a file that has just changed waits there. Which program it waits for wasn't looked at; a virus scanner is likely.

| | `0c6b0473` | `c86abb3d` |
| --- | --- | --- |
| `manyOfThem`, 250 changes of one file | 8.4 s | 2.8 s, 11 ms for each file |
| `manyOfThem`, one change of 500 files | 13.3 s | 13.4 s |

`aChangeOfOneFileIsNotReadAgain`, 100 changes of one file, with and without the old reading (fault K39) right after each other on the same machine:

| For each file | With K39 | `c86abb3d` |
| --- | --- | --- |
| The record is opened to read all of it, and a part of it | 2 and 3 times | 1 and 3 times |
| Reading the record | 24.2 ms | 3.5 ms |
| Looking at the record after its entry, until the next moment that is observed | 0.2 ms | 2.0 ms |
| Writing, flushing and closing the entry | 5.4 ms | 3.8 ms |
| The whole run, 100 files | 3.2 s | 1.1 s |

**Limit:** a change of many files still takes about 26 ms for each file on Windows, because there the next file needs the entry. The lead accepted that for 1.0.

## What changed

- **`KnownRecord`** (`src/app/operation_journal.cpp`, `operation_journal_internal.hpp`): after an entry, only the record's file, size and time are looked at. The entry is read when the next file belongs to the same record. With one file in each change that never happens.
- **The hook `ReadPart`**, for tests: `items()` or `trashBackup()` is about to open a record to read a few of its lines. `Scan` was there already. It changes nothing in the program.
- **`ui/RestartReport.qml`**: when an entry of the list changes its height, whatever has the focus in the list is brought back into sight, if the entry is that one or stands above it. Before, only the open row and the button of a folder did that. It is a note of the review of PR 154.
- **`docs/contracts/OPERATION-JOURNAL.md`**: two sentences about when the entry is read.

The record's format, the locks, the order of the steps and the public header are unchanged.

### Why a later read can't take another window's entry for its own

What is known is used for a move only with the operation's lock held, and only if all of this holds at that moment:

- It is the same file, with the same time as right after the entry was written.
- It is exactly as long as what was read before plus this one entry, by its path and as an open file.
- It ends with exactly the bytes of this entry.
- Read on from the end of what was known, it has one good record up to its end.

Another window's entry would come after this one, so the record would be longer. In every other case all of the record is read again, and the kept copies are listed again. These are the same comparisons as before.

A look at the list during the move doesn't take the lock, as before. It makes the same comparisons, and what it reads isn't kept for the moves.

## After the review

| Point | Answer |
| --- | --- |
| Blocking: with the focus on a row below a heading, the list could make an entry below it anew again and again, and each time bring the row into sight again | Only an entry above the shown one, or that one itself, does it now. `aListComesToRestWithTheFocusOnARow` waits until the list no longer moves, in six heights of the window; fault U31 |
| 1: line 659 can hide fault U25 | Faults for the step alone, the old line alone and both together: U25, U30, U29 |
| 2: the place of the contract's sentence | It follows the sentence about the kept copies, and says what a look in between does |
| 3: the limit of `theWorkGrowsWithTheFiles` | 2.5 times the work for twice the files. 2.057 was measured on Windows; the old code comes to about four |
| 4: this file | Up to date |

## Decisions taken

| Decision | Why, and what else was possible |
| --- | --- |
| The record's file, size and time are still looked at right after the entry | The comparison stays as it was, and it needs the time from that moment. On Windows it costs 2 ms at most |
| The last line is still read before the first move out of a record | It is what the next comparison needs when the trash refuses the file |
| A look between two moves of one record reads the new entry, and the next move reads it again | To keep the result of the look would mean that something read without the lock is used for a move. In a change of many files it is one more short read for each file |
| `theWorkGrowsWithTheFiles` has 200 and 400 files in all rows | With 500 and 1,000 the program took 207 seconds on Windows. Its times can't be compared with those of the earlier runs. `manyOfThem` keeps its sizes |

## Tests

| Test in `tests/kept_files_clear_tests.cpp` | What it shows |
| --- | --- |
| `aChangeOfOneFileIsNotReadAgain`, new | 100 changes of one file: no record is opened to read after the entry of its file. It prints how often each record is opened, the bytes, and the time by step |
| `aRecordThatIsAnotherIsReadAgain`, three new rows | "its last line another one": as good and as long as the one that was there. "looked at, then left": a look in between has the new entry, and the next move doesn't list the copies again. "looked at, then another window adds to it": a look in between doesn't replace the comparison |
| `theWorkGrowsWithTheFiles` | Smaller sizes, and room up to 2.5 times |

| Test in `tests/restart_report_ui_tests.cpp` | What it shows |
| --- | --- |
| `aButtonComesIntoSightWithTheFocus`, now with four rows | Two new rows scroll far up or down in a list of 300 files in folders of different heights, and check that the list doesn't have the row any more before Shift+Tab. The others: right after the window opened, and after the list was read again |
| `aListComesToRestWithTheFocusOnARow`, new | See "After the review" |

The row "the row" of `aResultLeavesTheFocusInSight`, from PR 154, also passes without that packet's fix: it guards against a later mistake and is no evidence.

The failure cases are those of `KEPT-FILES-CLEAR-HANDOFF.md`. Each row of `aRecordThatIsAnotherIsReadAgain` now changes the record while its last entry hasn't been read yet.

## Fail-before evidence

On Windows, K39 failed as it should: 99 of the 100 records were read again. **The others haven't run yet.** They are in one run on Linux, where each `mut_` entry has to fail, and the two `ok_` entries have to pass.

| Fault | Test that should fail |
| --- | --- |
| K39: the entry is read at once, as at the base | `aChangeOfOneFileIsNotReadAgain` |
| K40: the new entry is left out | `aRecordThatIsAnotherIsReadAgain`, the rows "looked at" |
| K28 to K38, adapted to the new code | As in `KEPT-FILES-CLEAR-HANDOFF.md`. K30 now fails in the row "its last line another one" |
| U25: no step to the row by index before its button is measured | `aButtonComesIntoSightWithTheFocus`, `itFitsASmallWindowWithLargeText` |
| U27: the button isn't remembered; U28: U25 and U27 together | The same |
| U30: the height handler of an entry as in PR 154; U29: U25 and U30 together | The same. U30 alone may pass |
| U26: nothing when the list gets lower | `aResultLeavesTheFocusInSight`, row "a button" |
| U31: every entry brings the focus into sight again | `aListComesToRestWithTheFocusOnARow` |

**Open:** at `0cb74c7a`, U25 passed, so the test of that time didn't show that the step is needed. U25 to U31 tell which part keeps the button in sight. If U25 passes again by itself, the step is a precaution.

The base has no hook for reading a few lines, so the base itself can't run the new test. K39 puts its behaviour back.

## Grant check

`git diff --name-only 0cb74c7a..HEAD`: `src/app/operation_journal.cpp`, `src/app/operation_journal_internal.hpp`, `src/app/operation_journal_reconcile.cpp`, `tests/kept_files_clear_tests.cpp`, `tests/restart_report_ui_tests.cpp`, `ui/RestartReport.qml`, `docs/contracts/OPERATION-JOURNAL.md`, this file, and `docs/handoff/KEPT-FILES-CLEAR-HANDOFF.md`, which the lead asked to bring up to date here. All are granted.

## Test output

`c86abb3d`, Windows, built with MSVC:

```
Totals: 62 passed, 0 failed, 0 skipped, 0 blacklisted, 156368ms
1/1 Test #101: kept_files_clear .................   Passed  157.13 sec
1/1 Test #123: mut_K39 ..........................***Failed   14.89 sec
```

The program took 206 seconds before, with the larger sizes of `theWorkGrowsWithTheFiles`.

## Unverified

- Everything on Linux, and on both systems what came after `c86abb3d`. The normal runs of this packet are those of batch 21.
- Which part of the window's change keeps the button in sight, see "Fail-before evidence".
- The list that never rests was read from Qt's source by the reviewer and not seen. Fault U31 tells whether the new test reaches it.
- An entry above the focused button that gets its height one layout later was read from Qt's source too. Fault U30 tells whether a test reaches it.
- The time by step counts from one observed moment to the next. What lies between two of them belongs to the first.

## Skills

The ones that `KEPT-FILES-CLEAR-HANDOFF.md` names were read for this window. The one line here changes when an existing function is called, not how anything looks.

## Open questions for the lead

None that block.
