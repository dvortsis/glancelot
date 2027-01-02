# JOURNAL-SPEED handoff

- Branch `claude/journal-speed`, PR 148 (draft), stacked on `claude/c1b` (PR 131).
- Base: `a975192021264ee4a99c8c4a6308ca20db447ac2` of `claude/c1b`, merged in with `c8a570d4`. The packet's own changes are `git diff a9751920 <tip>`.
- The merge had no conflict. Both sides changed `docs/contracts/OPERATION-JOURNAL.md`, `src/app/operation_journal_reconcile.cpp` and `tests/operation_journal_tests.cpp`, in different functions. Where they meet: `releaseBackup()` of C1B now asks for the other copies of the record before it removes it, which is one more listing of the folder. C1B no longer looks for kept copies in the journal, so a write doesn't read the list of operations any more.
- Approved by reading at `e92f6e928796a42dfbba5dba3144b5b603791aab`, before the merge (`JOURNAL-SPEED-REVIEW.md`). The first round was at `70ac2c938881ad96e96c83cdd53618f3de028411`. The answers are `f986e3dc` with `4c1a4987` and `e51d4d92` (B1), `ca160d8a` (N1, N2) and `bb27371d` (N4, N5); N3, N6 and N7 are in this document, the contract's "Bounds" and the fault runs.
- **Nothing of it has been compiled or run yet**, on Linux or on Windows.

## Why

Each rating is one operation in the journal. Before, a write measured the whole journal at its beginning, when it sealed the earlier content and at its end, and once more when the history was full. Each measurement looked at every record several times. The check at the start of the app listed the folder once for each record that keeps a file, so it grew with the square of their number.

## What changed

- `begin()` of a sidecar write records the header and a grant for the earlier content in one append. The grant is 1/64 of what is free, at most 1 MiB, and none below 4 KiB. A sidecar that is larger than the grant asks for more, as before.
- Sidecar writes that run, and the one that begins, count against the limit of the history for sidecar writes. So nothing is pruned or measured when one ends.
- `Core::withRoom()` takes names, sizes and times of all records and copies from one listing under `journal.lock`, and looks at each record once. Changed records are read without the lock, then the folder is listed again, once.
- When everything has room, the new operation begins first and what is too many goes afterwards, without the lock and without measuring again.
- An operation can end while the folder is being listed, and the listing then has only a part of its copy. The copies of a record that changed since the listing began, or up to a moment before, are looked at by their paths. A record that said "running" is read again when its window is gone by now, and its copies are looked at too. The base had this gap too.
- The record is closed when the operation ends, because Windows can change a file's time when it is closed, and the next measurement would read it again. A late outcome opens it once more, under the operation's lock and at its known size. If it can't be opened for a moment, the next try may work.
- `reconcile()` lists the folder once for all finished records. `claim()` believes that listing only for a finished record whose size hasn't changed, in a listing that came to its end. For any other record, an interrupted one for example, it still lists the folder itself, so that part grows with the number of interrupted records.

The public header is unchanged, and so is the format: the grant is the same line that `sealPreimage()` has always written. An older build reads such a record.

## What stays true

| Promise | How | Test |
|---|---|---|
| The size limit holds with a second window | The total comes from the listing and the records under `journal.lock`. A grant counts from the moment it is in the record, and the record is written under the same lock. | `whatAWindowMayUseCountsForOthers`, `whatAWindowMayUseCountsForOthersLater`, `aCopyThatIsFinishedDuringTheListingCounts`, `sizeLimitHolds` |
| An operation that ends or is lost during the measurement counts | See above | `whatEndsAfterTheRecordsWereReadCounts`, `aLargeOperationThatJustEndedCountsAsItIs` |
| A late outcome is recorded after the end | See above | `aLateOutcomeIsRecorded`, `recordsRoundTrip` |
| The number of kept records holds with a second window | Running sidecar writes have their place already. Between the beginning of a write and the removal of the oldest record there can be one too many for each window. | `twoWindowsKeepTheLimitOfTheHistory` |
| A record in use is never pruned | `remove()` needs the operation's own lock and decides from the record itself | `aRecordInUseIsNeverPruned` |
| A crash between two steps loses nothing | One record too many until the next write; a torn grant is cut off like any torn last line | `aCrashBeforeTheOldestGoesLosesNothing`, `aCrashWhileTheGrantIsWrittenLosesNothing`, and the existing crash tests |
| A record whose end is lost is found | `claim()` lists again unless the record is finished and unchanged | `aChangeAfterTheListingIsNoticed` |
| A folder that can't be listed doesn't hide records | They are then found one by one | `aFolderThatCannotBeListedStillCounts` |
| The listing really is used | Its sizes and times are the ones that the index has. Otherwise every record would be looked at by its path again, and only the speed would show it. | `theListingAgreesWithTheIndex` |

## Decisions taken

- **A listing is trusted only for finished records.** Windows can keep an old size in the listing while another program has the file open. A record that runs, or that the index doesn't know with this size and time, is looked at by its path. Alternative: look at every record by its path, which is most of the cost that this packet removes.
- **The grant is a line of its own**, not a field of the header, so the format and its reader stay as they are. A record of a sidecar write now has its grant before the intent instead of after it.
- **No cached total.** It would be faster still, but another window may have changed it.
- **Surplus goes after the new operation began.** Before, `begin()` made room first. It still does when the size limit needs it.
- The late outcome reopens the record. Leaving it open until the operation goes would be less code, but on Windows the next write would then read it again and list the folder twice, which is the cost that this packet removes.
- `src/app/operation_journal_internal.hpp` holds the internal declarations and is covered by the lead's grant. It also has one more point for the tests, `AskOwners`. `include/glancelot/operation_journal.hpp` is unchanged.

## Tests that had to change

Some tests damage a line of a record by its number. The grant now stands before the intent in a sidecar write, so they look for the intent or use the new number: `aRecordThatBreaksTheRulesIsDamaged`, `otherVolumeAtTheSamePlaceIsNotJudged`, `damagedRecordNamesTheHeldFile`, `stillHeldOnlyLooks`, `damageNeverHidesAFile`, `discardWaitsForAFolderThatItCannotFind`, `discardRemovesWhatNothingElseCan`, `folderThatCannotBeListedCountsAsAway`, `acceptUnreadableLooksOnceMore`. What they assert is the same. `damageNeverHidesAFile` puts the intent before the grant for its older rows, and has three new ones with the order that is written now. `everythingIsSyncedBeforeTheCallerGoesOn` expects one write less when it seals, and that the grant is in the record after `begin()`.

## Known limits

- When the folder can't be listed to its end, the records are still counted, but not all copies. That is as in the base.
- **"Measured once" holds while there is room.** When the journal is full by size, `begin()` measures, removes what is oldest and measures again. What is free is then often too little for a grant, and sealing the earlier content does the same. So a person with many photos, whose journal is full by size, has more than one measurement for each write, though each one is cheaper than before. The measurement below has a case for it.
- **Two windows that write in turn** each find a new record of the other one, read it and list the folder again, so each write lists twice. The limits hold all the same.
- An interrupted operation with more than 64 items costs one more listing for each measurement until the next check at the start settles it.
- When the grant is damaged, the record counts as damaged before its intents. The file that is held is still found and nothing is removed, but a copy inside the journal can no longer be shown with the name of its sidecar.
- `releaseBackup()` of C1B lists the folder once by itself and once more when the record is removed.
- On Windows a listing can be behind a file that is open. The Linux runs imitate that with a patch (rows s0 and s1 below).

## Changes that must fail

Each letter is the test program `operation_journal` built with the changes of that letter and no others. All letters are built in one run, each from its own copy of the sources, next to one copy without a change, which must pass. **None has run yet;** the output follows here.

| Run | Change | Rows that must fail |
| --- | --- | --- |
| a | a listed record is believed although it has grown | `aChangeAfterTheListingIsNoticed` (a finished record that has grown) |
| a | a listed record is believed although it isn't finished | `aChangeAfterTheListingIsNoticed` (an interrupted one) |
| a | records aren't looked for one by one when the listing stops | `aFolderThatCannotBeListedStillCounts` |
| a | removing a record lists the folder once more | `aSidecarWriteMeasuresOnce` (the history is full) |
| b | sidecar writes that run have no place in the history | `twoWindowsKeepTheLimitOfTheHistory` |
| b | a record in use is removed | `aRecordInUseIsNeverPruned` |
| b | a late outcome closes the record but doesn't read it again | `aLateOutcomeIsRecorded` (the last check) |
| b | the copies of what has just ended aren't looked at | `aCopyThatIsFinishedDuringTheListingCounts`, `whatEndsAfterTheRecordsWereReadCounts` (it ends, and its copy counts; its window is gone, and its copy counts) |
| c | the write that begins has no place in the history | `twoWindowsKeepTheLimitOfTheHistory`, `aSidecarWriteMeasuresOnce` (the history is full), `whatEndsAfterTheRecordsWereReadCounts` (it ends, and it is one of the history) |
| c | the listing's time differs by a millisecond from the index's | `theListingAgreesWithTheIndex` |
| c | one failed try to open the record again ends it for good | `aLateOutcomeIsRecorded` (after the record is back) |
| d | the grant isn't written | `whatAWindowMayUseCountsForOthers`, `everythingIsSyncedBeforeTheCallerGoesOn`, `aCrashWhileTheGrantIsWrittenLosesNothing`, `aCopyThatIsFinishedDuringTheListingCounts`, all rows of `whatEndsAfterTheRecordsWereReadCounts`, `aLargeOperationThatJustEndedCountsAsItIs`, and the rows of `damageNeverHidesAFile` with the grant |
| e | the index is believed without comparing size and time | `whatAWindowMayUseCountsForOthersLater`, `theListingAgreesWithTheIndex`; probably also `twoWindowsKeepTheLimitOfTheHistory` |
| f | a record whose window is gone isn't read again, and its copies aren't looked at | all rows of `whatEndsAfterTheRecordsWereReadCounts` |
| f | an operation with many items counts with its whole grant | `aLargeOperationThatJustEndedCountsAsItIs` |
| g | the record isn't opened again for a late outcome | `aLateOutcomeIsRecorded`, `recordsRoundTrip` |
| s0 | Linux lists sizes as Windows can: as they were when the file was opened | none: the code allows for it |
| s1 | the same, and a record that runs isn't looked at by its path | `whatAWindowMayUseCountsForOthersLater` |
| base | the code of the base under these tests | the rows about the single measurement, the single listing and the grant, `damagedRecordNamesTheHeldFile`, because the grant stands elsewhere there, and `aLateOutcomeIsRecorded`, because the record is never closed there |

On the base the three rows of `whatEndsAfterTheRecordsWereReadCounts` and `aCopyThatIsFinishedDuringTheListingCounts` are red too, but that proves nothing about the gap they test: the record has no grant at its beginning there, and nothing calls the hook that the three rows use. Runs f and b prove them.

## Measured

Not yet. Before and after are measured on the same commit of C1B, on Linux with a stand-in for the drive: with 3,000 records that keep a file, with a history that is full by number (1,000), and with a journal that is full by size.

## Unverified

- Everything on Windows: that the listing's sizes and times are the ones that the index has (`theListingAgreesWithTheIndex`), that closing the record before it is read settles its time, and the speed.
- Speed on a real drive.

