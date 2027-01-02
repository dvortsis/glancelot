# The source in the record of a copy: review (COPY-DURABLE, round 12)

**Verdict: APPROVED by reading, if the runs below are as they should be.** Nothing blocking.

- Range: `41504d5ee8bc1507925566c451b720ee9c62b307..1d93593c4478c2bd4f648b00dbc88a06e988b2f7`, branch `claude/copy-claim` (PR 194).
- It closes point A1 of `BATCH-24-FIXES-REVIEW-R3.md`, and A2, A6, C1 and C2 of its notes.
- Reviewer: fresh, wrote none of it. Method: reading. Nothing was built or run for this review.
- **No log shows yet that this head compiles.** All runs were still waiting. Reading found no compile error.

## What was checked

1. **The record names the file that is read.** `copied` has an identity, size and time only when the first look, the look at the name and the open file are one file. Otherwise it has only the path, and recovery keeps the copy. All three places that record a temporary file use it (`src/app/copy_move_service.cpp`, lines 2975, 3084 and 3237).
   - A record made ahead that names another file is replaced before the temporary file exists.
   - The claims without `copied` are new folders and renames on one drive, which make no temporary file. When a rename fails and the file is copied, line 2975 corrects the record.
   - Skip goes through the same code. Overwrite isn't recorded, so merging isn't either. Files in a folder take the same way as single ones.
2. **Recovery still cleans up.** For an unchanged original the record matches, so the unfinished copy goes: `copyKilledPartway` and the row "there" show it. A record with only a path passes the journal's checks, has the same format and can be read by an older version. The list of operations uses only the path. Undo doesn't exist yet.
3. **Ordinary files are recorded once.** Both looks come from the same function, so time resolution, kind, a cloud service's mark and a drive without file numbers give the same values. `copiesGoThroughARecordedPartial` would fail if a file were recorded twice.
4. **The smaller changes.** The dropped `notCompared` branch couldn't be reached: such a copy is whole, so it is kept and has its message, and a cancel has its own before that. In `originalAt`, `!now` is asked first, so nothing empty is read, and the copy stays.
5. **The tests can fail.** The new rows end the program between the new record and the name, or let recovery go by the record alone. "there" is a real control: with a record that has only the path, its temporary file would stay and the row would be red. The control for warnings runs in a program of its own.

## Not blocking

- **N1.** A file that is reached through a symbolic link is always recorded twice, and so is one whose number changes between the two looks, as some network and FUSE drives do. That is two more writes to the journal for each such file, not the "one more line" that the handoff names. Folders full of links are rare, so it can stay.
- **N2.** The record that is replaced before the copy starts is closed with "it goes on under another name", although the name is the same. Nobody sees it in the window.
- **N3.** `!now` in `originalAt` has no test, as the handoff says. `readTarget` has no place for a fault.
- **N4.** For a link that didn't change, recovery's text in the record says that the original is "gone, replaced or changed". Here it only couldn't be told.
- **N5.** Two private findings, `src/app/copy_move_service.cpp` and `src/app/operation_journal_reconcile.cpp`. Neither comes from this change. The details went to the lead.

## Runs that the verdict needs

Each on the commit named, and each has to compile.

1. **Linux, `41504d5e` with only the tests.** In `operation_journal_service` exactly these nine rows are red, and "gone" and "there" are green:
   - `aCopyThatIsToBeCheckedStays`: "move, cancelled, late", "copy, cancelled, late", "move, not saved, late", "copy, not saved, late", each at the last comparison, after `reconcile()`
   - `aCopyThatNeedsAnotherNameSurvivesAnyCrash`: "replaced", "replaced, not saved"
   - `theRecordNamesTheFileThatWasCopied`: "replaced before it is recorded", "a link that leads to another file now", "recorded ahead, replaced, and back again"
2. **Linux, `1d93593c` and the joined head, all tests:** green. By name:
   - the nine rows above, and the rows "gone" and "there"
   - `copyKilledPartway`, `copiesGoThroughARecordedPartial`
   - `window_slots`: `theMainThreadsWarningFailsATest`, both rows
3. **Linux, faults on `1d93593c`:**
   - `original`: red as planned for the last round, and also `aCopyThatNeedsAnotherNameSurvivesAnyCrash` ("replaced", "replaced, not saved"). `theRecordNamesTheFileThatWasCopied` stays green.
   - `second`: red as planned for the last round, and also `theMainThreadsWarningFailsATest(the main thread)`. The other new rows stay green.
   - `fault`: red as planned for the last round. The new rows stay green.
4. **Windows, `1d93593c`:**
   - `plain` and `header`: green.
   - `record`: exactly seven rows red, the four "late" ones, the two "replaced" ones, and "recorded ahead, replaced, and back again".
   - `faults`, `mismatch`, `original`, `second`: as their plan says.

## Unverified

Real FAT, exFAT and network drives, drives whose file numbers change, and a real power cut were judged by reading only.
