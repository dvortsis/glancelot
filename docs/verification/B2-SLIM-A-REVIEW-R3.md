# B2-SLIM-A: operation journal engine, review round 3

**Verdict: APPROVED.** Nothing blocks part A. Part B must settle four points before the feature is switched on; see "For part B".

- Reviewer: a fresh session (Opus) that implemented none of this and did no earlier round.
- Head: `307e1e008f451e8199212244508ca5c7eaa0f60c`, PR 38.
- Fix: `git diff 6261600 c68aef8`. The merge of `main` at `3ab753c` has no conflict resolution and leaves the journal files as they were. `307e1e0` changes only the handoff.
- Windows, MSVC, Release, Qt 6.8.3. Generated files only, with a fake trash.

## The two findings of round 2

Both are fixed. I wrote my own probes and ran them against the old and the new code. Outcome 12 is `OriginalDisplaced`, 11 is Unknown, 1 is Done. `dismiss=5` is `Conflict`.

**R2-1, a failed write that turned into Done.** The third start, then pruning with the limit at 0, then Dismiss:

```text
                              old code                          new code
control                       item 11, listed=1, preimages=1    item 11, listed=1, dismiss=5, preimages=1
stop during the hash          item 1,  listed=0, preimages=0    item 11, listed=1, dismiss=5, preimages=1
name open in another program  item 1,  listed=0, preimages=0    item 11, listed=1, dismiss=5, preimages=1
preimage open elsewhere       item 11, listed=1, preimages=1    item 11, listed=1, dismiss=5, preimages=1
```

After the second start the new code still says 12. The old code had already changed it to 11 without a reason.

**R2-2, Dismiss on a record that was cut short.** Two items were sealed and replaced, then both files were lost:

```text
of 7 lines keep 1             old: notStarted=2, dismiss=0, preimages=0    new: unknown=2, dismiss=5, preimages=2
of 7 lines keep 1 and a half  old: notStarted=2, dismiss=0, preimages=0    new: unknown=2, dismiss=5, preimages=2
of 7 lines keep 5             old: notStarted=1, dismiss=0, preimages=0    new: unknown=1, dismiss=5, preimages=2
of 7 lines keep 5 and a half  old: notStarted=1, dismiss=0, preimages=0    new: unknown=1, dismiss=5, preimages=2
of 7 lines keep 6 or 0        both: dismiss=5, preimages=2
```

## Randomised model test

The program was in my scratch folder and is not in the repository. One "world" is a temporary profile with generated files. Each step is one of these, chosen at random:

- a small service that seals, writes a partial, replaces, fails, or dies between any two steps; also copy, move and rename
- another program that edits, replaces, deletes or creates files, held files included, or adds a second name (hard link)
- one to three starts in a row, Put back, Move to Trash, Dismiss, and pruning with a low count or size limit
- a record cut to a random length, or a torn last line

Journal calls randomly die at any hook, get a stop request, find files opened exclusively by another program, or fail to look, write, sync or move. The model compares all file contents before and after every journal call. It knows by itself whether a write really landed.

| Code | Seeds from | Worlds | Time | Records cut | Violations |
| --- | --- | --- | --- | --- | --- |
| `307e1e0`, failed replaces | 5000 | 2,031 | 300 s | no | 0 |
| `307e1e0`, failed replaces | 7000 | 2,029 | 300 s | yes | 0 |
| `307e1e0`, everything mixed | 100000 | 183 | 300 s | yes | 0 |
| `307e1e0`, everything mixed | 300000 | 178 | 300 s | no | 0 |
| `6261600`, failed replaces | 5000 | 672 | 100 s | no | 1 (R2-1) |
| `6261600`, failed replaces | 6000 | 669 | 100 s | yes | 4 (R2-1) |
| `6261600`, everything mixed | 1000 | 56 | 100 s | yes | 0 |
| `6261600`, everything mixed | 2000 | 57 | 100 s | yes | 2 (R2-2) |

So the model does find both old faults. In the four runs of the new code no file at an ordinary name was overwritten or removed, and no original was lost while the journal still had evidence against it.

The first drafts of the model raised false alarms, which I used to correct it. The last long runs before the final version still reported four on the new code: seeds 5456, 7237 (twice) and 300100. I followed each one:

- **5456 and 300100 were errors in my model.** It had missed that the user overwrote a file through its second name, and it had counted another operation's record.
- **7237 is a real loss of a last copy, and I count it as a known limit.** It is the look-alike below. The model had not marked it as one.

I corrected the model and ran it again in full, on both versions of the code. The table shows only those runs.

Three things the model counts but does not call violations, because neither the record nor the disk tells the journal about them:

- **The open case**, an edit at the file's own name. See the next section.
- **A look-alike of a finished write.** This is the closest thing to a breach of the rule. In seed 7237 the service recorded Unknown for a failed replace, removed the partial and ended the operation. Another program created a file at the empty name. The next start recorded Done while the original was still at its held name. Then the held file was deleted, and pruning removed the preimage, the last copy, without a click. A write that landed and whose outcome was never recorded looks exactly the same, and the contract's table asks for Done. The copy went 25 times, 15 of them by pruning. Part B can prevent it: see point 2 below.
- **Evidence lost with a cut record**, 2 times. The model counts a copy that goes after this together with the look-alikes, so up to 2 of the 25 above may belong here. I made the worse case by hand: a final state, then reconcile records a final Unknown, then exactly those last lines are lost, then another program creates the file. The next start says Done, and pruning removes the preimage without a click:

```text
before the cut: state=6 unknown=1 item0=11 "the file is gone; its earlier content is kept in the journal"
next start:     state=6 done=1    item0=1  undo=16
pruned:         listed=0 preimages=0
```

  This needs synced lines to be lost, and nothing on the disk shows the cut, unlike in R2-2. The handoff names this limit. Its table is too optimistic, though: "the final state is the last line and is lost first" isn't true for the lines that reconcile adds later.

The model kills by throwing at the journal's hooks, and syncs were switched off for speed. Real process deaths are covered by the author's `killPoints`.

## The open case

Reconcile dies after it removed the partial or moved the original back, and before the record is written. The user then edits the file. I tried six variants:

```text
original in place or away, no final state:    next start: item 1 (Done), undo=16; pruning keeps it, Dismiss removes the preimage
the same, final state Failed, no outcome:     next start: item 1 (Done), undo=16; pruning removes the preimage
the same, final state, outcome Unknown:       next start: item 1 (Done), undo=16; pruning removes the preimage
name="the user's own edit" in all six
```

**No stored original is lost that the user still had.** Before the edit, the original was back at its own name, proven by its checksum. What goes later is only the preimage of the version that the user replaced. The edited file is never touched. This is the same case that round 2 accepted.

The result itself is wrong, though: it says Done and offers `RestorePreimage`. It must be settled before 1.1 has undo, because undo would then replace the user's edit.

## Can keeping more make the journal unusable?

Yes, in time. Several kinds of records have no way out today. Each row ends with the journal at its size limit:

| What is kept | Pruned | Dismiss | Then `begin` |
| --- | --- | --- | --- |
| File gone, final Unknown | no | `Conflict` | `LimitExceeded` |
| Record cut short | no | `Conflict` | `LimitExceeded` |
| Record damaged in the middle | no | `Corrupt` | `LimitExceeded` |
| Partial that can't be deleted (read-only) | no | `Conflict` | `LimitExceeded` |
| Drive that never comes back | no | `Conflict` | `LimitExceeded` |
| Preimage that can never be read | no | `Conflict` | `LimitExceeded` |
| Interrupted, everything resolved | no | `Ok` | `Ok` after Dismiss |

The user would see "the journal is full, and everything in it is still needed". Sidecar writes and lossless transforms would then be refused for good. Trash, copy, move and rename would go on without a record and without undo. Sidecars are small, so 1 GiB lasts long. With transforms of 10 MB files, about 100 kept copies fill it.

Nothing is lost, and nothing uses the engine yet, so this doesn't block part A. It must be solved before the feature is switched on: point 1 below.

## Not blocking

### For part B, before the feature is switched on

1. **Discard needs engine work, not only a button.** The lead's answer is "Save a copy" and "Discard" behind a confirmation. `dismiss` refuses six of the seven rows above, and the frozen header has no other call that removes a record. A forced discard needs a lead-approved header change. It must also work for cut and damaged records and for unreachable drives.
2. **The service must record a failed replace as `OriginalDisplaced` before it removes the partial.** The handoff allows "Unknown or `OriginalDisplaced`". With Unknown, or with no outcome, and the partial gone, a file that another program puts at the name reads as our result. If the held file is deleted too, pruning removes the last copy without a click, as in seed 7237. With `OriginalDisplaced` recorded, the copy stays. A stronger cure for this and for the open case is to record the checksum of the new content before the replace. Done would then need proof that the content is ours.
3. **Sealing stays off the GUI thread.** The handoff says so clearly, under "Threads and I/O" and "What is left for part B". One addition: a measurement holds `journal.lock` and the journal's mutex. So `list()` in the same process waits too, and so does another window. Other windows give up after 4 s with `Busy`.
4. **A cut record holds up its intact items.** An original held by one of them is not put back, and Put back returns `Corrupt`. The report should name the held path. The contract should say what happens to a cut record. Today it describes only damaged ones; it is incomplete there, not wrong.

### Smaller

5. **"Displaced" can be out of date for one start.** When the original was put back but could not be hashed, the summary says `displaced=1 held=1` although the file is at its name. The header says such a file is still held. Put back, Move to Trash and Dismiss all refuse, and the next start resolves it. The report shouldn't claim that a file is hidden without looking.
6. **A record damaged in the middle still lists its missing items as "not started"** (`operation_journal.cpp:337`, the `open()` test skips `Corrupt`). A cut record now says unknown. Both should say the same.
7. **One protection has no test of its own** (M11 below). Without it a last copy can go, so part B should add the test. My probe shows the case.
8. The contract's Copy and Move row about partials is still out of date, as round 2 noted. The handoff lists it for part B.

## Mutations

One protection removed at a time, rebuilt, relink checked, source restored. The tests are `operation_journal`.

| # | Protection removed | Result |
| --- | --- | --- |
| M1 | An unresolved verdict records nothing | 4 cases fail |
| M4 | A judged Unknown is final even when the service recorded Unknown | 1 fails |
| M6 | A preimage that can't be deleted keeps its record | 1 fails |
| M7 | A cut record is not claimed | 6 fail |
| M8 | Only settled operations go into `index.json` | 2 fail |
| M10 | A preimage that can't be read is looked at later | 1 fails |
| M12 | Put back but not readable is recorded as displaced | 1 fails |
| M13 | Items of a cut record are listed as unknown | 6 fail |
| M14 | An unchanged record is not read again | 1 fails |
| M2 | The `before` part of the early return in `resolve` | Survived |
| M3 | The `item.final` part of the same line | Survived |
| M5 | `mayRemove` refuses a preimage that no item names | Survived |
| M9 | A seal record that can't be read is looked at later | Survived |
| M11 | "Put back in this pass" counts as not landed | **Survived** |
| M15 | A preimage name that can't be parsed counts as unknown | Survived |

- **M2, M3:** by reading, without them more is recorded, but never Done. No copy can go.
- **M5:** second check. M7 keeps such a record from ever being reconciled, so Dismiss refuses anyway. The handoff removed both at once, and 6 cases failed.
- **M9:** by reading, the item would become a final Unknown, and its preimage stays.
- **M15:** the journal never writes such a name.
- **M11:** this one matters. Killed while the original was away, the partial gone, and the held file edited in place. The code is right, and no test sees it:

```text
as written:  unknown=1 undo=0  "the file is not the original; its earlier content is kept in the journal"   dismiss=5 preimages=1
mutated:     done=1    undo=16 ""                                                                           dismiss=0 preimages=0
```

## Tests

```text
1/2 Test #37: copy_safety ......................   Passed    0.71 sec
2/2 Test #38: operation_journal ................   Passed   20.58 sec
Totals: 100 passed, 0 failed, 1 skipped, 0 blacklisted, 20514ms
```

Hosted CI on `307e1e0` is green: `guard`, `core`, `viewer`, `linux-viewer` and `ci-ok`. From the `linux-viewer` log:

```text
38/65 Test #38: operation_journal ................   Passed    3.36 sec
100% tests passed, 0 tests failed out of 65
```

## Unverified

- My probes, the model and the mutations ran on Windows only. macOS was not built.
- The handoff's sealing times. I did not measure them again.
- Real power loss, real swapped cards, network shares, and volumes without a file index.
- The full Windows gate, which is the tester's.
