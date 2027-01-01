# JOURNAL-SPEED review

- Reviewed: `git diff b1369aab7f99841a7269e2438cfa1ee4116346f4 70ac2c938881ad96e96c83cdd53618f3de028411`, PR 148, stacked on `claude/c1b`.
- Scope: `operation_journal.cpp`, `operation_journal_internal.hpp`, `operation_journal_reconcile.cpp`, `operation_journal_tests.cpp`, the eight planned fault runs and the measurement patch. By reading only; nothing was built or run.
- Verdict of the first round: **CHANGES REQUIRED**, for one point.
- Verdict of the second round, head `a7fd309d64cefaebb12e2cb4e68cfa3c2e17e7c6`: **CHANGES REQUIRED**, for one new test that did not compile.
- **Third round, head `e92f6e928796a42dfbba5dba3144b5b603791aab`: APPROVED**, by reading. See "Third round" at the end.

## Blocking

**B1. An outcome that comes after the end is no longer recorded.** `Operation::setState()` now closes the log after a terminal state (`operation_journal.cpp:910`), and `Log::close()` marks it as broken (`operation_journal_internal.hpp:125`). `recordOutcomes()` (`operation_journal.cpp:873`) still accepts outcomes after the end, but `Log::append()` now answers `Unwritable` (`operation_journal_format.cpp:379`). This holds for every kind of operation, not only for sidecar writes.

- The contract says under "Generation fencing": "Late outcomes from a cancelled worker are still recorded (that is the truth), but they cannot reopen a terminal state."
- `recordsRoundTrip` checks it: after `setState(State::Failed)` it expects `Code::Ok` for a late outcome (`operation_journal_tests.cpp:521`). By reading, that line fails now, and with it every run of this program on this code, also the fault runs. Only the run with the base's sources isn't affected.
- No service does this today. All of them record their outcomes before the end, so nothing is lost in the app at this commit. The item would stay without a result, and the next start would judge it from the disk.
- Possible fix: reopen the log for a late outcome, at its known size, while the operation's lock is still held, and read the entry again afterwards. That keeps the reason for closing it. Leaving the log open until the operation goes also works; on Windows the next measurement may then look at that record once more.
- The comments that say a finished record doesn't change should mention this case. The decisions built on them stay right: `remove()` reads the record itself under the operation's lock, and `claim()` needs that lock and compares the size.

## Not blocking

**N1. An end between the two loops of `withRoom()` isn't counted.** The records are looked at in one loop (from line 339), and who still runs is asked in a second one (line 371). Take a write whose last line is more than 100 ms older than the listing and whose copy is being made while the folder is listed. If it seals, ends and gives its lock back between the two loops, the entry still says "running", the owner is gone, and size and time are as listed. So line 378 doesn't look at its copies, and its grant isn't counted either. It is missing from the number of writes that run and from the finished ones too. The total is then too small by what the listing missed of that operation's copies, and the history can be one over, until the next measurement. Before, the ending write waited up to 200 ms for `journal.lock` with its own lock held, so this was harder to reach. Looking at the copies also when the entry says "running" and the owner is gone closes it.

**N2. More than 64 items.** For an operation with more items that has just ended, line 380 charges the whole grant, for about 100 ms, or 3 s where times are whole seconds. Near the size limit that can remove history that could have stayed.

**N3. "Once for each write" holds only while there is room.** When the journal is full by size, `begin()` measures, removes and measures again, what is free is then too little for a grant, and sealing does the same. With two windows that write in turn, each one finds the other's new record and lists twice. Both are correct and no worse than before. The measurement covers a history that is full by number, not by size; the handoff should say so.

**N4. Tests that name a line by its number.** `damagedRecordNamesTheHeldFile` writes into `lines[3]`. In the fault run that leaves the grant out of the record there is no such line, only the empty rest after the last line end, so the test writes outside it and may end the program before the rows that this run is about. Finding the seal from the intent's place avoids that.

**N5. Nothing damages the grant any more.** Three tests used to damage the grant line and now damage the seal. That keeps the state they test (the intent can be read, what follows can't). But the grant now stands before the intent, so damage there hides all items from the scanner, and `keptCopies()` then can't name the sidecar of a copy. `damageNeverHidesAFile` puts the old order back before it damages anything. A row with the order that is written now, with the grant damaged and with the line end between grant and intent lost, would cover it. By reading, the held file is still found.

**N6. Expected rows of the fault runs.** `aCopyThatIsFinishedDuringTheListingCounts` also needs the grant, so it is red too on the base and in the run without the grant. In the run that believes the index without comparing, `theListingAgreesWithTheIndex` is red too, and probably `twoWindowsKeepTheLimitOfTheHistory`. These are gaps in the lists, not in the tests.

**N7. Documents.** The handoff isn't on the branch yet. The contract's "Bounds" should say that sidecar writes that run count towards the history, and that `begin()` already records a grant. `roomFor()` in the tests says that it leaves nothing behind, but it leaves a finished record.

## What was checked and holds

- **Limits with a second window.** The total, the number and the grant are decided under `journal.lock`, from a listing made under it. Only reading changed records happens before, and the folder is listed again after that. A record that the index knows as running is looked at by its path. A grant is in the record before `journal.lock` is given back. Except for N1, what an operation uses at its end is no more than what was counted for it, so leaving out the measurement at the end doesn't let the journal grow unnoticed.
- **Number of records.** Running sidecar writes have their place. Between the beginning of a write and the removal of the oldest there is one too many for each window, and after a crash or a failed removal until a later `begin()`.
- **Pruning.** `remove()` still needs the operation's lock and decides from the record and from a fresh listing of its copies. A record in use, one with an unclear item, and one that holds a file stay.
- **Crash and versions.** Header and grant are one append. A cut leaves no record, a header, or a header with a torn end, and all three are handled. The scanner didn't change and doesn't depend on the order, so older records are read, and older versions read the new ones.
- **The one listing of `reconcile()`.** `claim()` uses the copies only to find one that no intent names. It believes the listing only when that came to its end, the record is finished and has the listed size. A record that vanished is skipped, and one that has grown is listed anew.
- **Grant.** It is at most 1/64 of what is free and is counted with the total. A larger sidecar asks for more. It ends with the operation or its process.
- **Errors.** When a write to the record fails, the new record is removed and nothing is pruned. When the folder can't be listed to its end, the records are found one by one; copies can be missed, as before. A lock that can't be had answers as before.
- **Changed tests.** Ten tests were changed, and one comment. `aRecordThatBreaksTheRulesIsDamaged`, `otherVolumeAtTheSamePlaceIsNotJudged`, `stillHeldOnlyLooks`, `discardWaitsForAFolderThatItCannotFind` and `discardRemovesWhatNothingElseCan` look for the intent and check the same. `acceptUnreadableLooksOnceMore` and `folderThatCannotBeListedCountsAsAway` damage the seal instead of the grant, still a line in the middle. In `damagedRecordNamesTheHeldFile` it is now the last line, which is whole, so it still counts as damage; `damageInTheMiddleIsNeverActedOn` covers the middle. `damageNeverHidesAFile`: see N5. `everythingIsSyncedBeforeTheCallerGoesOn` expects one write less at the seal and checks that the grant is there. The rows of `cutRecordKeepsItsPreimages`, where only the comment changed, still cover every cut. None is weaker for what it checked.
- **New tests and fault runs.** Each fault is aimed at the line that its rows are about, apart from N4 and N6. No fixed sleeps and no deadline under 10 s.
- **Measurement.** It times one write from `begin()` to the end, with few and with many records, and the existing test times the check at the start. It uses one window at a time on Linux and says nothing about Windows or two windows at once.

## With the newer C1B (looked at up to b4da09a2)

- The merge has no conflict. The tests of both packets have to run on the joined head.
- `releaseBackup()` there lists the folder once more by itself before `remove()` lists it again. It is correct, and one listing could serve both.
- `keptCopies()` of a record in `mutation_journal.cpp` is gone, so a limit that names it is out of date.
- The measurement patch was made for the older `sidecar_write_tests.cpp` and has to be made again. Before and after must be measured on the same C1B commit.

## Unverified

- That it compiles, on Linux and on Windows. No compile error was found by reading.
- All test results, the eight fault runs, and the numbers before and after.
- That sizes and times in a Windows listing equal those that the index has. `theListingAgreesWithTheIndex` shows it once it runs there.

## Second round

- Reviewed: `git diff 70ac2c938881ad96e96c83cdd53618f3de028411 a7fd309d64cefaebb12e2cb4e68cfa3c2e17e7c6`, and the planned fault runs and the measurement patch as they are now. By reading only; nothing was built or run.
- Verdict: **CHANGES REQUIRED**, for B2. The fix is mechanical and only in the test.

### Blocking

**B2. `aLargeOperationThatJustEndedCountsAsItIs` doesn't compile, and would fail if it did** (`operation_journal_tests.cpp`).

- Line 4120 gives a `QString` to `Rig::file()`, which takes only a `const char*` (line 267). So the whole test program doesn't build, and no run of it can start, the fault runs included.
- Line 4125 records 65 intents in one call. `recordIntents()` refuses more than `kMaxIntentBatch`, 64, with `LimitExceeded` (`operation_journal.cpp:742`).
- Line 4126 seals them all afterwards, but `sealPreimage()` only knows the items of the last batch. Each batch has to be sealed before the next one is recorded.
- Possible fix: take the path from `rig.media()`, and record and seal in batches as the test around line 3728 does, with the end of a batch limited to the number of items as in line 2263, because 65 is not a multiple of 64.

### The points of the first round

- **B1 is resolved.** A late outcome opens the record again while the operation still holds its lock, and only writes when the file has its known size. Then it is closed and read again. A write that fails is cut off and the next try works, as `aLateOutcomeIsRecorded` checks; after a failed sync the log takes nothing more, as before. On Windows, a second window that reads at that moment doesn't hinder it, because both sides share reading and writing. Nothing prunes the record meanwhile, because that needs the operation's lock.
- **N1 is resolved.** A record that said "running" is read once more when its window is gone, and its copies are looked at. This can't loop: it is one more look for each record in each measurement, and an unchanged record comes from the index. It isn't read while it is being pruned in a harmful way either: the owner's lock for pruning is taken under `journal.lock`, and a record that has vanished is skipped. Its listed copies may then still count, which errs on the safe side, as before. `AskOwners` does nothing in the app: no hook is set there, and its answer isn't used.
- **N2 is resolved.** The real copies count. When they can't be listed to the end, the larger one of copies and grant counts.
- **N3, N6 and N7 are resolved** in the handoff, the contract and the fault runs, except for the rows below. The measurement now has a case for a journal that is full by size.
- **N4 and N5 are resolved.** The seal is checked by its type, and three rows damage the grant in the order that is written now.

### Is run f enough for the three rows of `whatEndsAfterTheRecordsWereReadCounts`?

Yes. On the base these rows are red only because the hook never fires, so that red proves nothing, and the handoff should say so. Run f keeps the hook and takes only the fix away. "It ends, and it is one of the history" depends on reading the record again, and "its window is gone" on looking at the copies, so each half has a row of its own. When the output is there, check that the red is at the comparisons at the end and not at `QVERIFY(right)`.

### Not blocking

- **Expected rows.** In run d `aLargeOperationThatJustEndedCountsAsItIs` is red too: the grant isn't in the record, so `grantIn(record)` is 0. On the base `damagedRecordNamesTheHeldFile` is red too: there the line after the intent is the grant, not the seal. Both are missing from the lists.
- In run f `aLargeOperationThatJustEndedCountsAsItIs` is red only when the measurement begins within about 100 ms after the end. On a slow machine it can be green by chance. The test itself stays right.
- One failed try to open the record again ends the log for good, for example when another program has the file without sharing it. Only a wrong size has to be final. The item then stays without a result and the next start judges it from the disk.
- The last check of `aLateOutcomeIsRecorded`, one listing, can't show that `recordOutcomes()` reads the record again, because `journal->list()` just before does that anyway.

### Unverified

- That it compiles apart from B2, on Linux and on Windows. No other compile error was found by reading.
- All test results, all fault runs and the numbers before and after.
- Windows: the sizes and times in a listing, and opening the record again.

## Third round

- Reviewed: `git diff a7fd309d64cefaebb12e2cb4e68cfa3c2e17e7c6 e92f6e928796a42dfbba5dba3144b5b603791aab`, and the fault runs that changed with it. By reading only; nothing was built or run.
- Verdict: **APPROVED**. Nothing blocking is left. The merge with the newer C1B isn't part of this.

**B2 is resolved.** The paths come from `rig.media()`, the 65 items are recorded and sealed in batches of at most 64, and the end of a batch is limited to the number of items. Read against the signatures in use, no compile error is left. The record gets a time 30 s ahead, in whole seconds, so the test and run f no longer depend on how fast the machine is.

**A record that can't be opened for a moment** (`Log::append()`, e51d4d92). A failed open changes nothing, so the next try starts from the same state. While another window does something:

- It can't prune or discard the record: both need the operation's lock, which the operation keeps after its end.
- If the record is gone all the same, it is opened only when it exists. So no empty record is made, and each try answers `Unwritable`.
- If its size is different, the log takes nothing more, and nothing is written or cut off.
- Damage that keeps the size isn't noticed here, as it wasn't while the file stayed open. The checksums of the lines show it when the record is read, and it then counts as damaged.

### Not blocking, in the fault runs

- **Run b doesn't prove the last check of `aLateOutcomeIsRecorded`.** It takes away the whole call of `ended()`, so the log also stays open after the first failed write. On Linux the write then succeeds while the record is renamed, and the test is red there already, where it expects `Unwritable`. To reach the last check, the run has to keep the closing and leave out only the reading: `d->log.close();` in place of `d->ended();`.
- **`aLateOutcomeIsRecorded` is now red on the base too**, for the same reason: the log is never closed there. The row is missing from the base's list.

### Unverified

- That it compiles, all test and fault runs, the measurements, and everything on Windows.
