# B2-SLIM-B1: what the services need from the journal, review

**Verdict: CHANGES REQUIRED.** Three findings block: two ways in which `discard` drops the only pointer to a hidden original, and a protocol step that loses another program's edit. No header signature has to change.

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
