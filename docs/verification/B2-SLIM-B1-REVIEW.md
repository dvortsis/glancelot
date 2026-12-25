# B2-SLIM-B1: what the services need from the journal, review

**Latest: round 3, at the end of this document: APPROVED** for `f8eb9f72`.

**Verdict of round 1: CHANGES REQUIRED.** Three findings block: two ways in which `discard` drops the only pointer to a hidden original, and a protocol step that loses another program's edit. No header signature has to change.

- Reviewer: a fresh session (Opus) that implemented none of this.
- Head `cd7b234632cdf8563acd9a52bba03871c873d74b`, code tip `ed79b61c`, base `a3df49fc`, PR 100.
- Windows, MSVC, Release, Qt 6.8.3. Generated files only, with a fake trash. My probes used the test file's own small service and are not in the repository.

Codes in the output: 0 `Ok`, 1 `Busy`, 4 `LimitExceeded`, 5 `Conflict`. Items: 1 Done, 11 Unknown.

## Blocking

### B1. A record damaged before the intent hides a held original, and `discard` then drops the record

`scanFile` stops at the first bad line. Intents after it are never read, even though each line has its own checksum. So reconcile reports no held file, and `discard` finds nothing that stands in its way.

```text
sidecar, original away, damage in the header:          damaged=1 findings=0 discard=0 record=0 copies=0 heldFile=1
sidecar, original away, damage in the intent:          damaged=1 findings=0 discard=0 record=0 copies=0 heldFile=1
sidecar, original away, damage after the intent:       damaged=1 findings=1 discard=5 record=1 copies=1 heldFile=1
photo of batch 2 away, damage in batch 1:              damaged=1 findings=0 discard=0 record=0 photo at its name=0 at the hidden name=1
```

In the last row the photo exists only as `.tmp_rename_0a`. No message named it, and the record that did is gone. The contract promises the opposite: reconcile "reports each file that is at a held name they mention", and `discard` refuses "a record whose file is still at a held name". `damagedRecordNamesTheHeldFile` damages only a line after the intent, so it can't see this.

**Fix:** for `heldNames`, read on past a bad line and use every later line whose own checksum is right, also without a usable header. When a line can't be read at all, `discard` can't know what it named. It must still be possible then, but the caller needs to be told, so that the confirmation can say so. Add tests for damage in the header, in an earlier batch and in the intent itself.

### B2. `discard` skips its check when the record can't be opened

An open that fails counts as `Corrupt` in `scanFile`, which `discard` accepts. `heldNames` returns an empty list when its own open fails. `remove` then deletes the kept copies before it tries the record. A virus scanner or backup program that has the file open for a moment is enough:

```text
record readable:                               discard=5
opened elsewhere, no sharing:                  discard=1 (the record is in use)  record=1 copies=0 heldFile=1
opened elsewhere, sharing delete only:         discard=0                         record=0 copies=0 heldFile=1
opened elsewhere, sharing read:                discard=5                         record=1 copies=1 heldFile=1
```

Row 2 answers "in use", which reads as if nothing happened, and the kept copies are gone. In row 3 the pointer to the original is gone too. By reading, a newer version's record loses its protection the same way, because its version can't be read.

**Fix:** tell "can't be read now" from "damaged". `discard` answers `Busy` or `Unwritable` then and changes nothing, and `heldNames` must be able to say that it couldn't look. The same mix-up makes `list()` and reconcile call a healthy record damaged.

### B3. Step 7 of the protocol deletes another program's edit

Step 7, new in this diff, says that an item removes its own held file before its outcome is recorded. Nothing asks whether that file is the original that was sealed. If another program saves the sidecar after `sealPreimage` and before the replace, its version is what the replace moves to `backupPath`. My probe follows the steps exactly:

```text
seal (rating=3), then another program writes "Lightroom's new edit", then replace, remove the held file, record Done:
recordOutcomes=0 item=1 kept copy='rating=3 of an old sidecar' name='rating=4 of a new sidecar!'
```

The edit exists nowhere any more, and the item says Done. The seal's own checks end when it returns, so they can't cover this window.

**Fix:** the contract and the header say that an in-place write names a `backupPath`, and that its held file is removed only when its content equals the sealed preimage. Otherwise the file stays and is reported. A small engine helper that compares and removes would keep part 2 from getting this wrong. It needs a test.

## Should be fixed in the same round

1. **`discard` says nothing about a partial that is all that is left.** For an interrupted move whose source is gone, reconcile keeps the partial because "it may be all that is left of the file". `discard` then drops the record that names it: `item=11 | kept copies=0 discard=0 record=0 partial=1`. The hidden name is one the directory sweep is allowed to delete. Suggested rule: `Conflict` while a partial is there and its source isn't proven untouched. A partial that merely can't be deleted stays discardable.
2. **`saveCopy` calls a copy that is known to be bad "could not be checked".** With altered bytes and an intact checksum it returns `0 'the copy was saved, but it could not be checked'`. The user may then discard the record and trust that file. A mismatch needs its own text.
3. **Looking for the held files of a damaged record can't be cancelled.** After a stop request at the first look, 298 more followed. On a network share that is away, that holds up closing the viewer at every start. `heldNames` needs the stop token.

## Not blocking

- **Copies without a record count for ever.** If a `.gjl` file is deleted from outside, its `pre-*.bin` files still use up the limit, and no call lists or removes them: `begin=0 code=4 | listed=0 kept=1 discard=5 damaged=0 copies=1`. The journal never causes this itself, because it deletes copies first.
- **A Failed in-place item without a `backupPath` is trusted.** With nothing at its name, pruning removes the last copy (`copies=0 file=0`). Requiring a `backupPath`, as B3 does, closes most of this.
- **One changed digit in the version makes a record permanent.** A header with `"v":3` and a wrong checksum counts as a newer version, and `dismiss` and `discard` refuse it. Nothing is lost, and it is very unlikely.
- **`backupsNotListed` counts too low** when one damaged record names more than 256 held files (by reading).
- **Seals of new sidecars are not synced** (by reading). After a power cut, a lost page in the middle of several such lines makes the whole record damaged, not only the item unknown as decision 2 says. B1 makes that case worse; its fix is enough.

## What holds

- **Done by content.** `sealPreimage` hashes the finished partial before it copies the original, and Done needs exactly that content at the name. An edit after the replace becomes Unknown and the copy stays. `foreignFileAfterAFailedReplaceIsNotOurs` closes seed 7237 of round 3.
- **Order on the disk** (by reading). The kept copy is synced, then its folder on POSIX, then its record, and only then may the original be touched. Reconcile records a result before it removes the copy.
- **Locks.** Reading and deleting happen without `journal.lock`. No file is read while the mutex is held. In a probe, six windows of one process began, finished, listed, discarded and pruned 360 operations at once: none refused, no deadlock, and the needed record, its copy and the held file were still there.
- **Hard names.** A held file with a path of 330 and of 411 characters, with non-ASCII folders, read-only, and in other letter case still makes `discard` refuse.
- **Format.** Version 1 with extra keys only. Unknown keys are ignored, an unknown record type or value makes the record damaged, and `RecordDamaged` is never written.
- **Nobody has a journal.** The app target doesn't list `GLANCELOT_JOURNAL_SOURCES`; only the test target does. There is no tag and no release.
- **Grant.** Nine files, all granted. In the queue only the packet's own row changed. No fixed sleep was added.
- **Open question of the handoff.** I agree: offer Save a copy and Discard again when the journal is full. Without that, `discard` can't be reached when it is needed.

**"Deleting without `journal.lock` has no test of its own":** acceptable. What keeps this safe is the operation's own lock, not the missing journal lock. A test is cheap, though: `remove` reads the record, so the `Scan` hook can already check there that `journal.lock` is free.

## Mutations

One protection removed at a time, rebuilt, source restored. The control run has 130 passed, 0 failed, 1 skipped.

| Protection removed | Tests that failed |
| --- | --- |
| A1 (author): any other content counts as the result | `editAfterACutReconcileIsNotOurs`, `foreignFileAfterAFailedReplaceIsNotOurs` |
| B2 (author): an away original is only a leftover | `leftoverBackupIsNoticed`, `originalOnAPulledCardIsPutBack` |
| F2 (author): `discard` ignores a held file | `damagedRecordNamesTheHeldFile`, `discardRemovesWhatNothingElseCan` |
| H1 (author): records read under the lock | `measuringBlocksNobody` |
| J4 (author): a cancelled start counts as reported | `heldFileOnAnAbsentDriveIsReportedOnce` |
| M11 (author): an original put back in this pass counts as proof | `originalEditedWhileHeldKeepsItsPreimage`, `restoredFileThatCannotBeReadIsNotDoneLater` |

All six agree with the handoff. Its M11 row names one test, because it ran on the base's engine.

**To be run in round 2,** on the fixed version, because it replaces part of this code. None of these has been run yet:

| # | Protection to remove |
| --- | --- |
| N1 | `heldNames` looks at every item of a damaged or cut record, not only at the undecided ones |
| N2 | The read-only attribute stays while the file has another name |
| N3 | `sealPreimage` checks after copying that the original didn't change |
| N4 | The kept copy is synced before its record |
| N5 | Pruning releases `journal.lock` before it deletes |
| N6 | `remove` reads the record again before it prunes, instead of trusting the index |
| N7 | An empty record that still has a copy counts as damaged |
| N8 | Reconcile doesn't mark an operation as resolved when its results couldn't be written |

## Tests

```text
operation_journal: 100% tests passed out of 1, 41.17 sec
Totals: 130 passed, 0 failed, 1 skipped, 0 blacklisted, 32337ms
```

I did not run `copy_safety` and `contract_headers`.

## Unverified

- Linux and macOS. The hosted `linux-viewer` job had not finished for this head, and I have no local run. All POSIX statements are by reading.
- Real power loss, network shares, and volumes without a file index.
- Several processes at once in my probe: the windows were threads of one process.
- The full Windows gate, which is the tester's.

# Round 2

**Verdict: CHANGES REQUIRED.** All findings of round 1 are closed. The new code has three gaps, each a few lines in `operation_journal_reconcile.cpp` or `operation_journal.cpp`. The header can stay as it is, so part 2 can go on.

- Head `98cb9ed72b304b0de95945922428929016d6db7a`, code tip `03f933c2`. Reviewed: `git diff cd7b2346 98cb9ed7`. Same reviewer, who wrote none of it.
- I could judge the new API (`DiscardConsent`, `removeBackup`, `stillHeld`) independently. A second reviewer isn't needed for it.

## Round 1, checked again with the same probes

| Finding | Now |
| --- | --- |
| B1, damage before the intent | Closed. In all four cases the file is named and `discard` answers `Conflict`; record and copies stay |
| B2, record can't be opened | Closed. `Busy`, `record=1 copies=1`, in both sharing modes that failed |
| B3, another program's edit | Closed on Windows: `removeBackup=5 held='Lightroom's new edit'`. For POSIX see R2-1 |
| 1, last partial | Closed: `Conflict` |
| 2, copy that fails its checksum | Closed: "it is damaged: it is not the content that was recorded" |
| 3, looking can't be cancelled | Closed: 1 look after the stop request, 298 before |

A Failed in-place item without a `backupPath`, a non-blocking point of round 1, can't happen any more: the intent is refused.

## Blocking

### R2-1. On POSIX, `removeIfContent` can delete an edit that was made while it was reading

After hashing, it compares size, `st_mtime` and `st_ctime`. Those are whole seconds. An edit of the same size, which the contract calls ordinary for a rating, made in the same second and behind the point already read, changes none of them. The old checksum matches, and the edit is unlinked. The contract allows only "the moment between" comparison and removal, not the whole read.

A small Linux program that compares the same fields around such a write:

```text
edits missed by whole seconds: 100 of 100, with nanoseconds: 0 of 100
```

**Fix:** compare `st_mtim` and `st_ctim` (`st_mtimespec` and `st_ctimespec` on macOS), nanoseconds included. A test can write through a hook in the middle of the read.

### R2-2. `removeBackup` answers Ok when the file at the name isn't ours, and then the last copy can go

It only checks that some file is at the name. If the replace failed half way and another program created the file meanwhile, it removes the original:

```text
seal, original moved to the held name, replace fails, another program creates the sidecar, service records Failed:
without removeBackup:   after pruning: held=1 kept copies=1
with removeBackup=0:    after pruning: held=0 kept copies=0
```

Nobody was asked, and the content exists nowhere any more. The header says that the call is for a write that replaced a file, so a correct service doesn't do this. But the helper exists so that a service can't get it wrong, its own message says "the new file is not at its name", and the journal knows the checksum of the new content.

**Fix:** also keep the sealed `result`, and answer `Conflict` unless the content at the name matches it. An edit after the replace then leaves the held file in place and reported, which is the safe side. Add a row for it to `anotherProgramsEditSurvivesTheReplace`.

### R2-3. One damaged byte can make a record that can never be discarded

A name taken from a damaged line counts as a kept file as soon as anything exists there. When the damaged byte ends the string early, the path is that of the photo folder:

```text
one byte of the held name's path replaced by a quote, no file of ours left:
safe=5 accept=5   the "kept file" is the folder that holds the photos
```

The user would have to move their photo folder to get rid of the record, and the report would name that folder as a kept photo. In my fuzz run this kind of dead end came up in 5 of 897 damaged records. I confirmed the cause with the case above, not for each of the five.

**Fix:** for a name from a damaged line, count only what can be a held file: a file or link under one of our own names, or with the "(replaced)" form in `replaced`. Everything else is covered by "part of the record can't be read" and the second look.

## Not blocking

- **A folder that can be reached but not listed counts as empty in the second look.** With listing denied, `AcceptUnreadable` returned Ok while `.~gb00c0ffee.tmp` was in that folder. The user did accept unreadable folders, but the contract says that every folder that can be reached is searched. Say so there, or treat it like a folder that is away.
- **The second look can't be cancelled.** A folder with 20,000 files took 58 ms. On a slow share it takes longer, so `discard` stays off the GUI thread.
- **The folder from the header's `destination` has no test** (X3 below).
- Still open from round 1, and fine as decided: copies without a record, and a damaged version digit.

## The new API

- **`discard`, both answers.** 897 records with one to three random damages (single bytes, or runs of zeros before the last byte), each naming up to four kept files in a non-ASCII folder: never Ok while such a file was there, with either answer. Shortened records were not part of this.
- **`stillHeld` and `discard`** use the same search. In the same run they never disagreed on whether a file is kept.
- **`removeBackup` on Windows.** An editor thread tried 300 times to save into the held file during the call. All 300 edits were saved and none was lost. Comparison and removal go through one handle that shares neither writing nor deleting.
- **Hard links.** Only the held name goes; the second name keeps the content.
- **Cancel.** `stillHeld` returns nothing instead of half an answer, and reconcile stops at the item it was at.
- **Order of the second look** (by reading). Files are listed before the other records are read, and a window records a name before it creates the file. So another window's file isn't taken for a lost one.
- **Contract.** It equals the behaviour, except for R2-1, R2-3 (a `Conflict` without a kept file) and the folder that can't be listed.

## Mutations of round 2

Control run: 158 passed, 0 failed, 1 skipped.

| # | Protection removed | Result |
| --- | --- | --- |
| N1 | `heldNames` treats a cut record as complete | Survived |
| N2 | The read-only attribute stays while the file has another name | Survived |
| N3 | The original is checked again after copying | `changedFileIsNotSealed` |
| N4 | The kept copy is synced | `everythingIsSyncedBeforeTheCallerGoesOn` |
| N5 | Pruning releases `journal.lock` before it deletes | Survived |
| N6 | `remove` reads the record again before pruning | Survived |
| N7 | An empty record with a copy counts as damaged | `discardRemovesWhatNothingElseCan`, `fullJournalRefusesInsteadOfDeleting` |
| N8 | No "resolved" when results couldn't be written | Survived |
| X1 | A worthless partial doesn't stop the second look | `damagedRecordNamesTheHeldFile` |
| X2 | An unreadable record keeps its last known state in the list | Survived |
| X3 | The second look includes the header's `destination` | Survived |
| X4 | Names are collected afresh when the tail turns out damaged | Survived |

By reading, no survivor costs a file:

- **N1:** a cut record still counts as partly lost, so it needs the second answer and the second look.
- **N2:** another name of the file would lose its read-only attribute, not its content.
- **N5:** the operation's own lock protects the deletion. This is the known missing test.
- **N6:** `remove` is the last check after the index. A test for it would be worth having.
- **N8:** a failed write also marks the pass as incomplete, which prevents the same thing.
- **X2, X4:** what the list shows for a moment, and duplicate findings.

## Tests

```text
copy_safety, operation_journal, contract_headers: 100% tests passed out of 3, 61.24 sec
operation_journal: 158 passed, 0 failed, 1 skipped
```

## Unverified in round 2

- **POSIX.** The hosted `linux-viewer` job for this head had not finished. Any approval depends on it for the POSIX parts. My Linux program checks only the comparison of times, not the engine.
- macOS, real power loss, network shares, and volumes without a file index.
- The full Windows gate.

A re-review covers the fix diff only. If the three fixes stay this small, I can confirm them quickly.

# Round 3

**Verdict: APPROVED** for `f8eb9f72`. The three findings of round 2 are closed, and nothing new blocks.

- Head `f8eb9f7213e6836cc5c81794ec9fcb9d0ef2674a`, code tip `d79ac0cc`. Reviewed: `git diff 98cb9ed7 f8eb9f72`. Same reviewer, who wrote none of it.

## Round 2, checked again

| Finding | Now |
| --- | --- |
| R2-1, POSIX comparison in whole seconds | Closed by reading and by the hosted Linux run (see "Linux") |
| R2-2, `removeBackup` answers Ok when another program's file has the name | Closed: `Conflict`; after pruning the original is still there |
| R2-3, a record that can never be discarded | Closed: safe answer `Corrupt`, second answer Ok, and the photo folder isn't named as a kept file |

```text
pShortPath: our files left=0 safe=3 accept=0
pCleanupAfterFailure: removeBackup=5, after pruning: held=1 kept copies=1
pRemoveRace: edits saved=300 edits lost=0
pFuzzDamage: worlds=1378 safe discard with a kept file=0 accepted with a kept file in a folder still named=0 disagree=0 stuck=0
```

The fuzz run uses the same random seed as in round 2, where 5 of 897 records were stuck. The round 1 probes give the same good answers as in round 2.

One case where the new rule could have hidden something: a user's folder that a case-only rename left under `.tmp_rename_<hex>`, named only by a damaged line. By reading: the safe answer is `Corrupt`, and the second look does count folders, so the second answer is `Conflict`.

## `cancel`, the new parameter of `discard`

I agree with it. The second look can take long on a slow share, and existing calls stay as they are.

I requested the stop at every step at which `discard` calls a test hook, and before it starts, in four situations with both answers: a held file that is there, a damaged record with nothing left, one with a file that no record names, and one where that file belongs to another record. I compared every file of the journal and the photo folder, without the lock files, before and after:

```text
35 of 37 calls answered Cancelled: 0 files changed, `found` empty, and the same call without a stop then gave the normal answer
the other 2 were stopped after the last check and finished normally
400 stops at random moments from another thread: 371 cancelled, 29 finished, 0 half done, 0 changes in the photo folder
```

Once the removal starts, a stop request has no effect. That is right: half a removal would be worse.

## The comparison of times on Linux

Race-free enough, and named honestly. The checksum is compared first. Then come `fstat` on the open file, `lstat` at the name and `unlink`, with nothing slow between them. A write during the read changes the nanoseconds of the open file; a file put at the name has another inode. What is left is the moment between the last look and `unlink`, which the contract names.

My Linux program (kernel 6.18), with the edit 0, 1, 5 and 15 ms after the file's own last write, missed 0 of 100 edits each time with nanoseconds, and 97 to 100 with whole seconds.

## Linux

The hosted `linux-viewer` job passed on this head (run 51749874503, merged with `a3df49fc`, the base):

```text
38/92 Test #38: operation_journal .................   Passed    3.98 sec
100% tests passed, 0 tests failed out of 92
```

It passed at the first try. The job's list of skipped cases names seven of `operation_journal`, all for things that only Windows has. The row `while it is compared` isn't among them, so it ran: on POSIX it writes in the middle of the comparison and expects `Conflict` with the edit still there.

## Mutations of round 3

Control run: 165 passed, 0 failed, 1 skipped.

| # | Protection removed | Result |
| --- | --- | --- |
| P1 | `removeBackup` compares the content at the name | `heldFileStaysUnlessOurContentHasTheName`, both rows |
| P2 | A damaged line counts only names of ours | Survived |
| P3 | A damaged line never counts a folder | Survived |

P2 and P3 cover for each other in the tested case, because the shortened path is a folder and also not a name of ours. No file depends on either: with one of them missing, `discard` would refuse too often, not too rarely. The author's R2 removes the whole rule and is reported as caught. I didn't repeat that, nor the author's R3 and R4 (the two checks after a stop request), because a full gate took the machine. My probe covers the behaviour behind R3 and R4.

## Not blocking

- **Coarse times.** On a file system that stores times in steps, such as FAT with 2 seconds, an edit of the same size during the read can go unseen if the file was last changed in the same step. The original's content is still in the kept copy; the other edit would be lost. That needs three writes within about two seconds, so the code is fine, but half a sentence in contract step 7 would complete it.
- **The header comment of `discard`** doesn't say that a stop request gives `Cancelled` and removes nothing. The contract does.
- **The handoff's mutation table** has an empty line before row R1, so the rows after it aren't shown as a table.

## Tests

```text
copy_safety, operation_journal, contract_headers: 100% tests passed out of 3, 107.14 sec (other builds were running)
operation_journal: 165 passed, 0 failed, 1 skipped
```

## Unverified

- macOS, real power loss, network shares, file systems with coarse times, and volumes without a file index.
- The full Windows gate.
