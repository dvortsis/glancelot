# C1B review, last round: what stays of a sidecar when the drive doesn't confirm a write

**Verdict: CHANGES REQUIRED** (December 31, 2026), by reading. Two findings block.

| | |
| --- | --- |
| Pull request | 131, branch `claude/c1b`, head `b1369aab7f99841a7269e2438cfa1ee4116346f4`; last commit with code `8d498e6eec6ecd16ef2e89b3626aa32bbcb6e061` |
| Reviewed | `994deab6`, `8beb0656`, the merge `0fd6f1f1` with `3f0226cf`, the later merges `4888b427`, `4d5e5bac` and `8d498e6e`, and the new part: `2ac6f20a`, `a511c828`, `d4af7727`, `a61d7a87` |
| Earlier reviews | `C1B-REVIEW.md` to `C1B-REVIEW-R4.md`, `C1B-MERGE-REVIEW.md` |
| How | By a fresh reviewer. Nothing was built or run for this round |

Line numbers are those of `b1369aab`. S0, S1 and so on are the contents of one sidecar, in the order in which they were written.

## Blocking

### 1. A kept copy that is out of date costs the last state that the drive has confirmed

The contract (`docs/contracts/OPERATION-JOURNAL.md`, protocol step 9) says that what stays is "the last state that the drive has confirmed". The code only asks whether any file is kept for that path: `isLastConfirmed()` (`src/app/sidecar_service.cpp:895-900`) answers no as soon as `Kept::hasCopy()` (105-108) finds one, and line 873 then removes what the write moved aside. A kept copy can be older than a write that was confirmed since. Then the newer, confirmed state is the one that goes.

Shortest way there, in one window:

1. S0 is on the drive. A write isn't confirmed, for example because a virus scanner has the new file. S1 is in place and S0 is kept.
2. The next write is confirmed (S2, `Written`). `release()` tries to remove S0, but a program has that file open: `Busy`. S0 stays, and it stays in `kept_.copies` (907).
3. The next write isn't confirmed (S3). It moved S2 aside. S2 isn't in `own`, but `hasCopy()` finds S0. So `removeHeld()` removes S2.

Beside the sidecar there is now S0, which lacks the marks of step 2, and S3, which the drive didn't confirm. The app had reported step 2 as saved without any reservation.

Step 2 has more ways to leave S0 behind, without any program that has it open:

- **The app closes or crashes between the confirmed write and the release.** After a stop request, line 585 skips `release()`. The next start finds S0 in the journal (`mutation_journal.cpp:113`) and counts it.
- **Two windows.** `release()` searches the journal only once in the life of the service (903). A copy that another window kept after that isn't released by a confirmed write in this one. The next write that isn't confirmed does search (898), finds it, and removes the confirmed state.
- **Another program's version is held.** `WrittenOverEdit` in a write that wasn't confirmed is recorded as `Failed` and held. After a restart it counts as the kept copy. `releaseBackup()` rightly never removes it, so from then on every confirmed state of that sidecar is unprotected until the person clears the file.
- **The volume has another number** after it was connected again (Linux). `releaseBackup()` answers `Unwritable` each time, and the copy still counts.
- **Another photo with the same name.** The photo and its sidecar were moved away, the kept file stayed, and another card brings a file of that name with a sidecar of its own. The copy of the first photo stands for the second one's state.

The sealed copy in the journal usually still has S2, so it can mostly be recovered by hand. That isn't certain: the record of step 3 holds nothing for this sidecar, so it can be pruned, and finding 3 can remove it at once. It also isn't what the contract, decision 25 and the comment at 894 promise. Decision 25 says that a file which a confirmed write couldn't remove doesn't count. That is true only for the file which that same write moved aside (recorded as `Done`, covered by `aLeftoverDoesntStandForTheLastState`), not for an earlier kept copy.

**What has to hold:** a file that was moved aside is removed only when it is known not to be a confirmed state, or when the kept copy is known to be newer than the last confirmed write. In doubt one more copy stays. For example:

- a copy that a confirmed write has superseded is still offered to `release()`, but no longer counts in `hasCopy()`;
- after a restart and for other windows, the same has to come from the journal: a later `Done` write of that sidecar supersedes the copy;
- a held file whose content isn't the sealed original doesn't count either, and neither does one whose presence is `Unknown`;
- `own` (897) can be out of date as well: another window may have confirmed the same bytes since. The rule has to cover both halves of the condition.

**Tests that would fail today:** `aCopyInUseGoesWithALaterWrite` with a write that isn't confirmed after the one that couldn't release; the same after a restart, with the release skipped; `twoWindowsKeepOneCopy` with a confirmed write by the other window in between; and `anotherProgramsVersionStaysBesideTheCopy` with a confirmed write and then one that isn't. Each expects the content of the confirmed write among the copies.

### 2. The copy is deleted when the sidecar was lost and is made anew

This is the case for which the copy is kept. The write that the drive didn't confirm is lost, and the next mark removes S0 for good, also on a drive that confirms everything again.

1. `IMG.xmp` is S0, perhaps with another program's edits. In `holdAndReplace()` S0 is set aside and that is saved; the new file gets its name and the drive reports an error. The result is `Unconfirmed`, S0 is kept, the item is `Failed`.
2. The power goes. Afterwards the kept file is there, and `IMG.xmp` isn't.
3. At the next start `lookForHeld()` (`operation_journal_reconcile.cpp:429-430`) finds the name free. The state was recorded, so nothing is moved back; the item is only reported.
4. The person marks the photo again. It has no sidecar now, so a new one is made, with the same name (`sidecar_server.hpp:108-112`; `IMG.xmp` for `IMG.CR2`). `placeNewFile()` gives no text, so the write counts as confirmed (`sidecar_service.cpp:857-858`, `877`).
5. `release()` finds the record by the sidecar's path. In `releaseBackup()` (1235-1265) the name has the new content and the held file is the sealed one, so S0 is deleted. The record has no `Done` item, so it goes too, with the sealed copy.

What is left is a new sidecar with one mark. S0 is gone from both places, with everything that another program had written in it. Nothing is said to the person. The same happens without a power cut when someone deletes the sidecar, which the app's own text about an empty sidecar advises (`sidecar_service.cpp:694`).

The checks in `releaseBackup()` prove that the new content is in place and that the held file is the sealed one. They don't prove that the new content came from the held one, and here it didn't.

**What has to hold:** only a confirmed write that goes on from the sidecar that took the copy's place may release the copy. Once the sidecar was gone and was made anew, the copy is left to the person, in the window for kept files. Leaving out the release after a write that makes a new file isn't enough, because the next confirmed replace of that new file would release S0 all the same. It has to hold after a restart too.

**A test that would fail today:** a write that isn't confirmed, remove the sidecar, `startAgain()`, a confirmed write, then a second confirmed write. S0 is still among the copies after each of the two.

## Not blocking

3. **`releaseBackup()` removes the earlier contents of the record's other sidecars too** (`operation_journal_reconcile.cpp:1261-1263`). A record without a `Done` item goes with all its sealed copies. If one write covered sidecars X and Y, and Y's moved file was removed because Y had a copy already, a confirmed write of X alone removes the only sealed copy of what Y said before. Y may still be unconfirmed. Decision 26 relies on that copy ("Its content stays in the journal like that of every write"). It should be fixed together with findings 1 and 2, because it takes away what they can be recovered from: leave the record to the normal pruning when another of its items has a sealed copy.
4. **A new sidecar that nobody could ask about counts as confirmed** (`sidecar_service.cpp:857-858`). That is the contract for the outcome. It must not release a copy either; a fix of finding 2 covers it.
5. **`release()` doesn't look at the stop request between two copies** (904-909). After a large write with many kept copies, closing waits its two seconds and then leaves the thread behind in the middle of it. Each step is safe by itself. The speed belongs to JOURNAL-SPEED, the missing check doesn't.
6. **The first search can miss a record that the start-up check hasn't settled yet.** `keptCopies()` leaves it for the next call, but `release()` doesn't search again (903). The copy stays until a later write that isn't confirmed. A fix of finding 1 should cover this.

## Looked at, and in order

- **The merge `0fd6f1f1`.** The resolution differs from Git's own only in the three named places. `docs/WORK-QUEUE.yaml` is the same as in the base `cfeda6a6` since `3f0226cf`. The end of `replaceInPlace()` keeps the waiting of this branch and the wider meaning of the base: after any text nothing is removed. The comment says the same. No other line is lost.
- **`994deab6` and `8beb0656`.** As `C1B-MERGE-REVIEW.md` describes them. The three later merges had no conflict, and the difference to the base is only this packet's.
- **Steps of one write and a crash between them.** The intent, the seal, the replace, the removal of what was moved aside, the outcome: after a crash at each point, the next start finds the earlier content held or sealed. If the removal was done and the outcome wasn't recorded, the content decides, and the drive is asked before anything is called done.
- **`releaseBackup()` itself** does what its comment says; what it can't prove is in finding 2. It takes the operation's lock, accepts only an item with a clear result, compares the sidecar with the content that was just saved, and removes the held file only through `removeIfContent()` with the sealed checksum. A second call, a wrong record, a file with both names and another program's version are refused or harmless. On Windows the lock is kept and the record closed before it is deleted.
- **Pruning.** A record that holds a copy is never pruned, and no sweep removes a `.~gb` file.
- **Threads.** `Kept` belongs to the writing thread and outlives the writes that wait. Nothing of the new part runs on the GUI's thread.
- **`restart_report.cpp`.** The class that passes calls on covers all four functions of `Journal`. The new functions are on `Record`, which it returns as it is, so nothing is dropped (decision 28).
- **`landed()` for `Unconfirmed`.** The content is flushed and in place, so "saved, but the drive reported an error" is true. `note` comes only after a real error and once for each folder. When nobody could ask, nothing is said to the person; decision 22 names that.
- **Tests and fault rows a, b, c, g and i to m, as far as they are about this part.** By reading, each named row fails for the reason it names. There is no fixed sleep. What is missing are the cases in findings 1 and 2.
- **Windows.** The new part has no Windows-only line in `src/`. Read again, with the calls below it: `heldOpen()`, `synced()`, `syncName()`, `ReplaceFileW` and the fallback, `removeIfContent()`, the sharing modes and the long paths. Nothing was found that shouldn't compile or that removes the wrong file.

## Unverified

- That it compiles and passes at `8d498e6e`, on Linux and on Windows. The runs for that commit are still queued, the fault runs too.
- Findings 1 and 2 were traced through the code and not reproduced in a run.
- Network drives, FAT and exFAT, a full drive and a drive that really reports errors: by reading only.
