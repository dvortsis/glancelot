# B2-SLIM-A: operation journal engine, review

**Verdict: CHANGES REQUIRED** (two blocking findings, both small fixes)

- Reviewer: fresh-context session (Opus) that implemented none of this.
- Head: `99e622754d37d875a3af2a670ec8b0de6bf22e2f`, PR 38. Reviewed `git diff c26891d 99e6227`; `99e6227` only changes the handoff after `d5db06a`.
- Read against `docs/contracts/OPERATION-JOURNAL.md`, `docs/decisions/2026-12-21-b2-slim.md` and the frozen header.
- Built with MSVC, Release, Qt 6.8.3, in `.worktrees/review-b2-slim-a` through `scripts/build-slot.ps1`. All file tests used generated files in temporary folders and a fake trash.

The write order, the locks, torn and damaged records, and the "gone needs proof" rule hold up. The blocking findings are about what happens after reconcile has given up on an item.

## Blocking

### B1. Pruning and Dismiss delete the only copy of a file that reconcile promised to keep

`src/app/operation_journal.cpp:31-33` (`settled`), used by `makeRoom` (`:162-163`), `remove` (`:137`) and `dismiss` (`:353`).

`settled` accepts items that are still Unknown once the operation is `reconciled`. A finished operation in that state can be pruned, and `remove` deletes its preimages. The item's own record says "the file is gone; its earlier content is kept in the journal" (`operation_journal_reconcile.cpp:341`).

Failure sequence:

1. A sidecar write seals its preimage and replaces the file. The disk is full, so `recordOutcomes` fails and is cut off. The shorter state line still fits, so `setState(Failed)` succeeds.
2. The sidecar disappears before the next start.
3. Reconcile finds nothing at the name, records Unknown and marks the operation reconciled. The preimage is now the only copy.
4. Later operations push it past 200, or the 1 GiB limit needs room. Pruning deletes the preimage and the record.

The same happens without a full disk, after `OriginalDisplaced` (error 1177) when the held file then vanishes. Probe output, with the retention limit lowered to 0:

```text
PROBE A recordOutcomes code=2
PROBE A setState=0
PROBE A start 1: ... outcome=11 undo=0 "the file is gone; its earlier content is kept in the journal" reconciled=1
PROBE A original exists=0 preimages before=1 holds old=1
PROBE A after pruning preimages=0 listed=0
PROBE B start 1: ... outcome=11 undo=0 "the file is gone; its earlier content is kept in the journal" reconciled=1
PROBE B after pruning preimages=0 listed=0
PROBE B dismiss=0
PROBE B after dismiss preimages=0 listed=0
```

A copy whose source is gone has the same problem in a milder form: the partial stays on disk, but the only record that names it is pruned (`listed after pruning=0 partial exists=1`).

**Fix:** pruning must skip an operation with any Unknown item, reconciled or not. That is also the lead's rule for part B ("nothing unknown"), so B must not reuse `settled` as it is. `dismiss` should return `Conflict` at least while an Unknown item has a preimage; the contract lets it accept a reconciled operation, so the lead should confirm that part. Add a test for each path above.

### B2. Put back on a file that is not the original records "not started", and the real original's last copy can then be pruned

`src/app/operation_journal_reconcile.cpp:476-487` (`restoreBackup`).

After an `IdentityMismatch`, `restoreBackup` moves whatever is at the held name into place and records `Pending`, which means "nothing was changed". It never compares the file with the recorded original. The original is still missing, but the item is no longer Unknown and nothing is held, so the fix for B1 alone would not protect it.

Failure sequence: an in-place write ends with `OriginalDisplaced` and `Failed`. Another file takes the held name. Reconcile reports `IdentityMismatch`. The user presses Put back.

```text
PROBE terminal mismatch: state=2 restore=0 outcome=0 undo=0 "" preimages=1
PROBE after pruning: preimages=0 listed=0
```

**Fix:** record `Pending` only when the moved file matches the recorded original (`matches` plus the size, as `lookForHeld` does at `:256`). For any other file, one of these:

- refuse with `Conflict` and leave the file held. The contract gives `Conflict` only for a taken name, so the lead should confirm this; or
- record Unknown **and** `reconciled` together.

Recording Unknown alone is not enough (by reading, not run). The operation is finished but not reconciled, so the next start judges the item again. `byContent` sees content that differs from the seal and records Done with `RestorePreimage`, and the operation can be pruned even with B1 fixed.

Add a test that goes through the mismatch, Put back, another start and then pruning, and checks that the preimage is still there.

## Non-blocking, worth acting on

1. **A write that never landed is reported as Done** (`reconcile.cpp:337`, `:351`). If the process dies before the replace and another program then edits or creates the sidecar, reconcile records Done with `RestorePreimage` or `TrashCopy`, stores the other program's file as the result, and deletes the partial. An undo in 1.1 would pass its identity check and act on that file. The code follows the contract's table literally, so this needs a contract decision. A partial that is still present proves the replace did not happen, and Unknown would be honest. Without a partial (killed right after the seal) the case can't be told apart.
   `external edit after kill at copying: 1/0/0/1/0 outcome=1 undo=16`; `external new sidecar, partial present: 1/0/0/1/0 outcome=1 undo=8`
2. **Sealing gets slower with every item in the operation.** Each `sealPreimage` calls `makeRoom`, which reads and parses the running operation's whole file again and lists every preimage. Measured averages per seal: 42 ms for items 1-100, 125 ms, 177 ms, then 233 ms for items 301-400; intents and outcomes stay near 1.5 ms. The total grows with the square of the count. Other agents were using the PC, so the trend counts, not the absolute values. Fix it before C1B rates a large selection.
3. **A message promises a copy that may not exist** (`reconcile.cpp:341`). It appears without checking for a sealed preimage. Killed at the intent with the file then deleted: `"the file is gone; its earlier content is kept in the journal" preimages=0`.
4. **A swapped card can make a new sidecar read as Done.** `look` compares the volume only when a path is absent (`:430-441`), and the intent of a new sidecar records no volume. With another card at the same letter and path, its sidecar is taken for ours (the probe counted the item as Done; the `TrashCopy` capability is from reading `:337`). Nothing on disk changes in 1.0. Part B can record the folder's volume in `source.identity.volume` for a file that doesn't exist yet; the header allows it. By reading, cross-volume copy targets and new folders have the same limit. The handoff lists it only for POSIX mount points.
5. **Path rules are checked only when an intent is written** (`operation_journal.cpp:366`). Reconcile trusts the paths it reads. A hand-made record with a valid checksum moved a file from another folder. That needs write access to the user's profile, so the risk is low, but running the same check on read is cheap.
6. **"Intact" is decided by the file index alone** (`:294`, `matches` at `:449`). A source edited in place after the crash still counts as intact, and its partial is removed. Compare size and modified time too before deleting a partial.
7. **POSIX, by reading:** `begin` ignores a failed folder sync (`operation_journal.cpp:281`); a newly created journal folder is not synced in its parent (`:214`); an existing journal folder keeps looser permissions (`:219`), and `index.json`, which holds destination paths, gets default ones.
8. **For part B:**
   - The engine looks for a held file only while an item is undecided, displaced or in an interrupted operation. A leftover backup next to a recorded Done or Failed in a finished operation is never found. The service must remove the backup before it records the outcome, or record Unknown or `OriginalDisplaced`.
   - `list()` returns the newest 200, and interrupted operations are not pruned, so an old Corrupt one can fall off the restart report. Ask for more.

## Checked and found sound

- **Write order.** Header, intents, preimage, preimage record, outcomes and state are each synced before the call returns. A failed sync closes the log; a failed write is cut off.
- **Damage.** 199 single-byte flips and truncations of a record whose photo sat under its temporary name: no photo lost and no crash (`lost=0 put back=0 kept=199`). No damaged record led to a move back, so this shows that damage is not acted on, nothing more.
- **Two processes.** Operation locks are taken under `journal.lock`, and `claim` reads the record after both. I isolated that order with a probe: hold `journal.lock`, start `reconcile`, append another process's result, release. The late process adds nothing (`reconciled lines=1 outcomes=1`). I did not run the probe against M1, so that it would fail there is argued from the code.
- **Move back** never replaces on Windows or POSIX, and is tried once.
- **Header:** comment only. **Test seam in `copy_safety.hpp`:** a null atomic pointer that only the journal reads; no production behaviour changes.
- **Threads:** the header says worker thread only, and no production code calls the journal yet.
- **Grant:** `pr_guard: code=True, 0 error(s)`; the changed files are the granted ones plus the two source files and one private header that split the engine, which the handoff lists.

## What I ran

```text
1/2 Test #37: copy_safety ......................   Passed    0.78 sec
2/2 Test #38: operation_journal ................   Passed   21.71 sec
100% tests passed out of 2
```

### Mutations

Run against the author's test program; each source was restored afterwards.

| # | Change | Result |
| --- | --- | --- |
| M1 | `claim` reads the record before taking the locks | Exit code 1, so a test noticed. My script didn't capture which one, and a repeat run was still queued behind a gate when I stopped it |
| M2 | `byPlace`: a target of any size counts as Done | **Survived** |
| M3 | `lookForHeld`: held file's size not compared | Survived |
| M4 | `removePartial`: may remove the source itself | Survived |
| M5 | `moveBack` may replace an existing file (Windows) | **Survived** |
| M6 | `makeRoom`: running operations not charged their estimate | Survived |
| M7 | `remove`: operation lock not taken | Survived |
| M8 | `recordIntents`: growth past the reservation not checked | Survived |
| M9 | `byContent`: a link or folder at the name accepted | Survived |
| M10 | Intent check: held name may equal the original or the target | Survived |
| M11 | Unsealed row: size and modified time ignored | **Survived** |
| M12 | `byPlace`: judged although the source is unreachable and a partial exists | Survived |

The build log shows the changed file recompiled and the program relinked for each one, so the survivors are real. The code is right in all twelve places; these are missing tests, not defects. Please add tests at least for M2 (a truncated copy must not read as Done), M5 (a file that takes the name just before the move back; the `MoveBack` hook can create it) and M11 (a sidecar edited in place before the seal).

Hosted CI on this head is green: `guard`, both `core` jobs, `viewer`, `linux-viewer` and `ci-ok`.

## Unverified

- Linux and macOS: read only. The allowed WSL distribution has no Qt or CMake, so no probe or mutation ran there. That includes the POSIX link and unlink path, which hosted `linux-viewer` covers.
- Real power loss, real network shares, and real FAT or exFAT cards. File indexes on those cards may change after a rename, which would give `IdentityMismatch`: safe, but the file is not put back automatically.
- POSIX device numbers that change across a restart, as the handoff says: files stay untouched, but recovery would not happen.
- The full Windows gate, which is the tester's.
