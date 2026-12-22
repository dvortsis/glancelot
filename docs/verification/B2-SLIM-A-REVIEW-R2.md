# B2-SLIM-A: operation journal engine, review round 2

**Verdict: CHANGES REQUIRED** (two blocking findings, each a few lines to fix)

- Reviewer: a fresh session (Opus) that implemented none of this and did not review round 1.
- Head: `6261600786070422a73c1e4cad088b212b163934`, PR 38. Fix range: `git diff 99e6227 0fef051`. After `0fef051` only the handoff changed.
- Read against `docs/contracts/OPERATION-JOURNAL.md`, the header, and round 1 (`docs/verification/B2-SLIM-A-REVIEW.md` on `claude/review-b2-slim-a`).
- Built with MSVC, Release, Qt 6.8.3. All files were generated, in temporary folders, with a fake trash.

The round 1 findings B1 and B2 are fixed for the paths they named. Two other paths still delete a stored original without proof. No service calls the journal yet, so no user is affected today.

## Blocking

### R2-1. A write that never landed can still turn into Done, and pruning then deletes the last copy

`src/app/operation_journal_reconcile.cpp`, `Pass::resolve`, the line `if (!verdict.resolved) { ...; if (after == before) return true; }` and what follows it.

"Can't be read now" normally records nothing. If a held file was reported at an earlier start and is gone now, `after` differs from `before`, so the code goes on. It replaces `OriginalDisplaced` with a plain Unknown that is not `final`. The record no longer says that our replace failed, so the next start judges the file again.

1. A sidecar write ends with error 1177. The service records `OriginalDisplaced`, then `Failed`.
2. Start 1: the move back fails. The item stays `OriginalDisplaced`, held `RestoreFailed`.
3. The held file disappears, and another program writes the sidecar.
4. Start 2: the sidecar can't be hashed. Either the viewer is closing, so the stop token is set, or another program has the file open. Unknown is recorded, not final.
5. Start 3: the content differs from the seal, so the item is recorded as Done with `RestorePreimage`.
6. The operation is finished and has no Unknown item. Pruning deletes the preimage, which was the last copy of the original.

Probe output, with the retention limit lowered to 0. Outcome 12 is `OriginalDisplaced`, 11 is Unknown, 1 is Done:

```text
DISPLACED FORGOTTEN: control
  after start 3: state=6 done=0 failed=0 unknown=1 ... reconciled=1
    item 0 outcome=11 undo=0 "the file is not the original; its earlier content is kept in the journal"
  after pruning: listed=1 preimages=1
DISPLACED FORGOTTEN: stop requested during the hash
  after start 2: ... item 0 outcome=11 undo=0 ""
  after start 3: ... item 0 outcome=1 undo=16 ""
  after pruning: listed=0 preimages=0
DISPLACED FORGOTTEN: file open in another program
  after start 2: ... item 0 outcome=11 undo=0 ""
  after start 3: ... item 0 outcome=1 undo=16 ""
  after pruning: listed=0 preimages=0
```

This breaks the contract's new sentence: a write known not to have landed is never Done.

**Fix:** record nothing while the verdict is unresolved, so the item keeps `OriginalDisplaced` until it can be judged. Add a test for both causes in step 4.

### R2-2. Dismiss deletes sealed preimages that the record no longer mentions

`src/app/operation_journal.cpp`: `Core::mayRemove` asks only about the items it finds in the record. `Core::remove` then deletes every `pre-<id>-*.bin`.

Round 2 handles a record that is empty. A record cut short after its header, or between two batches, still counts as good. Its missing items are listed as "not started". Reconcile marks the operation as reconciled, and Dismiss returns `Ok`.

1. An in-place write seals its preimage. The process dies.
2. File system damage cuts the record short, as in the empty-record case the author fixed. The sidecar is lost too.
3. The next start reports one item as not started. The preimage is on the disk, which proves that the item did start.
4. The user presses Dismiss. The last copy is deleted.

```text
CUT record keeps 1 line(s), killed at replaced
  list: state=3 done=0 failed=0 unknown=0 notStarted=1 displaced=0 held=0 reconciled=1
  dismiss=0 preimages after=0
CUT between two batches: item 0 finished, item 1 sealed and replaced
  b.xmp gone, preimages=2
  list: state=3 done=1 failed=0 unknown=0 notStarted=1 displaced=0 held=0 reconciled=1
  dismiss=0 preimages=0
```

It makes no difference whether half a line follows the cut. If the intent survives and only the seal record is lost, the item is Unknown and Dismiss refuses (`dismiss=5 preimages after=1`). Automatic pruning is safe in all these cases, because the final state is the last line and is lost first.

This needs damage to synced data and a click, so it is rarer than R2-1. It blocks because a stored copy goes without proof, and the user is told that nothing was started.

**Fix:** in `mayRemove`, refuse while a preimage on the disk belongs to no item with a known result. Showing such an operation as damaged, as for an empty record, would also correct the "not started" count.

### Trial of both fixes

I tried both in my own copy; nothing was pushed. Every probe above then kept its preimage (`listed=1 preimages=1`, and `dismiss=5`, which is `Conflict`). The author's tests still passed:

```text
Totals: 85 passed, 0 failed, 1 skipped, 0 blacklisted, 19616ms
```

## The open case: killed right after the seal, then another program edits

**Not blocking.** Moving it to part B is fine.

- What can be lost is the version that the other program itself overwrote. The edited file is never touched.
- After a real process death the operation has no final state, so 1.0 never prunes it. Only Dismiss removes the preimage.
- Pruning needs a final state without an outcome, which means that the outcome could not be written but the state could. The probe confirms that the preimage goes then.
- The file index was the same before and after the edit, so the planned evidence works on NTFS.
- It must be settled before 1.1 offers undo. The item carries `RestorePreimage`, and undoing it would replace the other program's edit.

R2-1 is a different case: there the journal already knew that the write had not landed.

## Everything that deletes, replaces or truncates

My own list from the code, compared with the handoff's table:

| Place | What goes | Judgement |
| --- | --- | --- |
| `Core::remove` from pruning | Preimages, record, lock file | The rule is right, but R2-1 gets around it |
| `Core::remove` from `dismiss` | The same | R2-2 |
| `makeRoom`, record without a header | Record, lock file | Safe: only when no preimage exists |
| `begin` fails | New record, lock file | Safe: created by this call, under both locks |
| `sealPreimage` fails | The new copy | Safe: `NewOnly`, and the item may not run |
| `flush` | Preimages of "not started" items | Safe: content proven, or never sealed and the file unchanged |
| `removePartial` | A partial | Safe. By reading, an edit that keeps identity, size and time is not seen; what goes is a part of the version that edit replaced |
| `lookForHeld`, extra name | One name of a file with two | Safe. Between check and delete another program could replace the other name; the window is tiny |
| `moveBack` | Nothing | Safe: never replaces |
| `trashBackup` | Moves the held file | Safe: the user asked, and the backend refuses permanent deletion |
| `Log::open` | A torn last line | Safe |
| `Log::append` fails | The new bytes | Safe |
| `probe.tmp`, `index.json` | Rewritten | Safe: no user data, and `remove` never decides from the index |

The handoff's table leaves out `Log::open`, `Log::append`, `trashBackup`, the lock files, `probe.tmp` and `index.json`. None of them loses data.

Situations tried by probe or by reading:

- **Long, non-ASCII paths:** a 413-character folder with `ü` and `夏`, killed at three steps, plus a case-only rename. All originals came back.
- **Drive gone or swapped:** by reading, and `otherVolumeAtTheSamePlaceIsNotJudged` guards it (N8).
- **Clock changes:** they change only which finished operation is pruned first.
- **Two instances:** `journal.lock` and the operation lock cover every deletion, and `remove` reads the record again under both.

## Not blocking

1. **A renamed folder strands a held original.** Killed while the original was at its held name; the folder is renamed before the next start. The item becomes a final Unknown. When the folder gets its name back, the original is not put back and there is no finding, and the message doesn't name the hidden file. For a case-only rename, Dismiss then removes the only pointer to it. Nothing is deleted, but the photo stays hidden. Part B should name the held path, or look again.
   `original still under held name=1, name exists=0`
2. **Dismiss can leave a preimage behind.** `Core::remove` ignores a failed delete. With the preimage open in another program, Dismiss returned `Ok`, the record went and the file stayed. It counts against the size limit forever. The comment there says that this can't happen.
   `dismiss=0 listed=0 preimages=1`
3. **A read-only partial is never cleaned up.** The item is looked at again at every start, and Dismiss refuses.
4. **Messages that don't match:**
   - Put back on an edited file says "its preimage is kept in the journal" even when there is none (`preimages=0` in the probe). `earlierContent` already has the right check. "Preimage" is also not a word for users.
   - With the seal record cut off, the message says "there is no copy of its earlier content" while the copy is on the disk.
5. **Contract:** the Copy and Move table still says that a partial is removed and the item is not started. The code keeps the partial when the source is gone or edited, which is safer. The table should say so.
6. **Handoff:** it says that a partial with the same path as the source is refused when the intent is recorded. By reading, `intentProblem` has no such check. `removePartial` does refuse to delete the source itself where the volume has a file index.

The contract's new paragraph, the new table row, and the header comments for `restoreBackup` and `dismiss` describe the intended behaviour correctly. R2-1 and R2-2 are where the code doesn't follow them.

## What I ran

Targeted tests on the pinned head:

```text
1/2 Test #37: copy_safety ......................   Passed
2/2 Test #38: operation_journal ................   Passed   28.10 sec
100% tests passed out of 2
```

### Cost of sealing

4 KiB files, batches of 64, other builds running on the same PC. "Measured" counts how often the whole journal was measured.

| Journal | Items | Average per item | Slowest | Measured |
| --- | --- | --- | --- | --- |
| Empty, 1,000 items | 1-100 | 7.8 ms | 42 ms | 1 |
| | 301-400 | 8.9 ms | 189 ms | 1 |
| | 701-800 | 10.3 ms | 321 ms | 1 |
| | 901-1000 | 7.9 ms | 15 ms | 0 |
| 60 finished operations of 64 items, 1,000 items | 1-100 | 17.3 ms | 930 ms | 1 |
| | 701-800 | 23.9 ms | 1,732 ms | 1 |
| | 901-1000 | 6.3 ms | 8 ms | 0 |
| 60 interrupted operations of 64 items, nearly full, 512 items | 1-100 | 8.8 ms | 432 ms | 1 |
| | 301-400 | 4.6 ms | 6 ms | 0 |
| | 401-500 | 31.1 ms | 1,114 ms | 5 |
| | 501-512 | 872 ms | 1,030 ms | 22, with 10 items refused |

The nearly full journal stayed under its limit (3,417,249 of 4,191,728 bytes), and the refusals were `LimitExceeded`.

The cost no longer grows with every item, so the round 1 finding is fixed. The handoff's description of the nearly full case is right too. Each measurement is a pause, though: up to 1.7 s with only 60 other operations. When the journal is full, every refused item costs about two of them. That is acceptable on a worker thread, but part B should stop sealing after the first refusal that can't be helped.

### Mutations

Each was built, the relink was checked, and the source was restored.

| # | Protection removed | Result |
| --- | --- | --- |
| N1 | Pruning skips Unknown items | 7 cases fail |
| N2 | Dismiss refuses while an Unknown item has a preimage | 6 fail |
| N3 | Put back moves only the original | 1 fails |
| N4 | A write that did not land is never Done | 2 fail |
| N5 | A final Unknown is not judged again | 1 fails |
| N6 | Trashing another file keeps the item Unknown | 1 fails |
| N7 | A partial still there means that the replace did not land | 2 fail |
| N8 | The folder's volume is compared | 1 fails |
| N9 | A partial is kept when its source was edited | 1 fails |
| N10 | Empty record: check in `entry()` | 1 fails |
| N11 | Empty record: check in `mayRemove` | Survived |
| N12 | Both N10 and N11 | 1 fails |
| N13 | A preimage goes only after the outcome is on the disk | **Survived** |
| N14 | An edited held file is not "not started" after Put back | 1 fails |
| N15 | Granted room counts for others | 1 fails |
| N16 | An unsealed preimage stays when the file changed | 1 fails |
| N17 | `remove` checks the record itself | Survived |
| N18 | An extra name needs a link count of 2 | Survived |

- **N11, the author's claim:** correct. N10 and N12 fail, so the behaviour is tested and N11 is a second check.
- **N13:** `preimageOutlivesACrashInReconcile` stops the process only after the outcome is written, so it can't see this order. A crash in between would lose no content, because the file was just proven equal. The item would become Unknown for no reason. A failing `Append` hook in reconcile would test it.
- **N17:** today it repeats what its two callers check. It protects against a stale index, so keep it.
- **N18:** by reading, two different names with one identity already imply two links.

## Unverified

- Linux and macOS: read only. Hosted `linux-viewer` covers the Linux build and tests. No probe or mutation ran there.
- Real power loss, real swapped cards, network shares, and FAT or exFAT volumes. The record damage in R2-2 was made by hand.
- An edit that keeps size and time: my probe could not restore the time, so this is by reading.
- The full Windows gate, which is the tester's.
