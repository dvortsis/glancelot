# COPY-DURABLE review: a copy counts once the drive has it

**Verdict: CHANGES REQUIRED.** One finding blocks. This round is by reading only; the runs are open.

| | |
| --- | --- |
| PR, branch | 126, `claude/copy-durable` |
| Reviewed | `git diff b5ad5d4889718b28ba003240bf0c7dc59f86d888 fafb106dcf8a77886bff3505bcea4a9bf81937e3` |
| Base | `b5ad5d48` is the merge base and the approved head of PR 106. The commits after `13f5a788` change documents only |
| Reviewer | Fresh context, implemented nothing here |
| Built or run | **Nothing**, on any system. The last code commit hasn't been built by its author either |

The order in the main path is right: contents, flush, name, flush of the name, outcome, report, and only then the original. It is the same with and without a journal. An error at any of these steps ends in "failed", the original stays, and the new file goes only while the original is proven to be there. All flushes run on the copying thread.

## Blocking

### 1. A move goes on when the new folder's own name wasn't confirmed

`src/app/copy_move_service.cpp:2111`

Contract point 9 says that a move keeps its original when the drive can't confirm a save. For files that holds, through `isSaved` (line 2258). The check of a new folder stops only at `Saved::No`, for a move too. `Saved::CannotTell` passes.

On POSIX `syncFolder` gives that answer for a destination that may be written but not listed. The folder that was just made inside it can be listed, so each file in it is confirmed, and the move finishes although one step was never confirmed. A single file that is moved straight into the same destination is refused at line 2454, so the two disagree. A plan accepts such a destination (`NameSet` has a fallback for it).

**Fix:** ask by the same rule as for files: move `isSaved` up and use `if (!isSaved(syncFolder(...))) return fail(kNotSaved);`. A copy still accepts "can't tell".

**Test:** `aMoveNeedsTheNewFolderConfirmed`, row "the drive can't tell" (prepared, see "Runs"). By reading it fails at this head.

## Not blocking

### 2. The first folder flush of an in-place write is ignored. Fix before a service uses it

`copy_move_service.cpp:1054`, `holdAndReplace`, POSIX only. The original is set aside, the folder is flushed, and the answer is dropped. Linux reports such an error once, so the second flush, after the new file has its name, can succeed. `replaceInPlace` (`mutation_journal.cpp:57`) then sees no error and removes what was held. Contract point 9 says that it stays. No service calls `replaceInPlace` yet, and the journal has its own copy of the content.

**Fix:** keep the first answer and return the worse of the two. **Test:** `anInPlaceWriteThatWasNotSavedKeepsWhatItHeld`, row "when the original is set aside".

### 3. "Can't tell" and errors get lost on the replacing routes. Fix before Overwrite is offered

`confirmTransfer` refuses Overwrite, so nobody gets here today.

- `inPlace()` (line 925) turns `CannotTell` into plain success. A move that replaces a file then removes its original without a confirmation of the name.
- A move on one drive that replaces a file ignores the text in `replaceError` (lines 2172 to 2192) and reports success. The header says that the caller must not do that.
- On Windows the old file is deleted even when the flush of the new name failed (line 1105; decision 5 of the handoff). `replaceInPlace` keeps it in the same situation, and this route should too: delete it only when the flush reported no error.

**Fix:** let `replaceFileAtomically` return the `Saved` answer.

### 4. An empty folder stays when its flush fails

`copy_move_service.cpp:2111`. The item fails, but the new folder isn't removed. The window says "The copy couldn't be saved to the disk, so it was removed". A plain `rmdir` would make that true, but only for a folder that this item created: with Overwrite, line 2102 also accepts one that was there before.

### 5. A marked partial that recovery can't remove (Windows)

`keepPartial` (`operation_journal_reconcile.cpp:89`) now also marks a file on a volume that counts no names (0). `removeName` (line 69) takes the mark off only when the count is exactly 1. On such a volume a partial that turns out to be worthless stays, and its item is looked at again at every start. Nothing is lost. **Fix:** refuse only above 1.

### 6. The path rules leave some things open. Settle before `install()`

`intentProblem` (`operation_journal_format.cpp:141`) now guards reading too, which is right. It doesn't say which names a held file may have, doesn't check the path in `overwritten`, compares names by exact spelling on Windows too, and accepts paths that aren't in their clean form.

**Fix:** `backupPath` has one of our own names (`ownName`, which fits what `mutation_service.cpp:488` and `backupPathFor` make), `replacedPath` has "(replaced", `overwritten` is absolute and equals the target, and target, partial and held paths equal their `QDir::cleanPath`. Also decide whether a target has to be inside the destination in the record's header; nothing compares them now.

### 7. A move to a drive without a flush command copies everything first

Each file is copied whole, then refused and removed. The flush on the way (line 2302) already gets the answer `CannotTell` and ignores it. The message doesn't say that copying would work. A move could stop at the first such answer. This is a question of what the user sees, so it is the lead's.

Linux also has file systems that take the flush of a file and not that of a folder. Moves to them now fail. Which ones do that has to be measured on real shares.

### 8. How much is written between two flushes

It doubles while a flush takes under 250 ms, up to 256 MB, and only halves after a slow one (lines 2307 and 2308). When a drive's fast cache fills up, one flush can take many seconds, and Cancel waits for it. Working out the amount from the measured speed would fix it.

### 9. The contract's sentence about renames

"A rename on one drive isn't flushed. After a power cut the file has its old name or its new one." That is a property of file systems with a journal. The sentence should say for which it holds.

### 10. The handoff's question about folders made outside of a plan

`mkpath` (`copy_move_service.cpp:2095`) runs only for a transfer without a plan. Nothing in the app starts one, and a plan with a missing destination can't be confirmed. So this can wait. Flush the created parents before such a route is used.

## Tests

No fixed sleeps, and nothing outside the tests' own temporary folders. The kill test ends the program, not the PC, so it can't show that a flush happened; the handoff says so.

Missing:

- **A failed flush of a new folder.** Only the order is tested. Ignoring the error passes every existing test (G1).
- **A move whose contents are confirmed and whose name isn't.** `aDriveThatCannotConfirmASave` already stops at the contents, so a check of the name that lets "can't tell" pass isn't noticed (G2).
- **`replaceInPlace` after a failed flush.** Nothing covers `mutation_journal.cpp:57` (G3).
- The "replace" rows of `aCopyThatTheDriveDidNotSaveIsNeverDone` only copy. That the original stays is true there in any case.
- The tests ask the hooks, not the system. That `fsync` is really called and in which order needs one `strace` run.

`oneLineThatBreaksTheRulesIsEnough` can fail: its added line also repeats an item number, which damages the record by itself, but the missing mark depends on the path rule (M12).

## Runs

Open, all on Linux: the result of the combined run (`2733158b`), then these. Every patch passes `git apply --check` at `fafb106d`. The lead has the files.

| Patch | Must fail |
| --- | --- |
| T1, new tests, alone | `aMoveNeedsTheNewFolderConfirmed` ("the drive can't tell") and `anInPlaceWriteThatWasNotSavedKeepsWhatItHeld` ("when the original is set aside"): findings 1 and 2. The other rows pass |
| M01 contents not checked for a copy | `aCopyIsOnTheDriveBeforeItCounts`, `aCopyThatTheDriveDidNotSaveIsNeverDone` |
| M02 folder error ignored | `aCopyThatTheDriveDidNotSaveIsNeverDone` ("folder") |
| M03 unsaved replace is done | `aCopyThatTheDriveDidNotSaveIsNeverDone` ("folder, replace") |
| M04 a move trusts "can't tell", M05 a copy doesn't | `aDriveThatCannotConfirmASave` |
| M06 no flush on the way, M07 its error ignored | `aLargeFileIsSavedOnTheWay` |
| M08 a cancelled copy is flushed | `aCancelledCopyIsOnlySavedToKeepIt` ("it goes") |
| M09 a kept copy isn't flushed (W11 of the handoff, never shown) | `aCancelledCopyIsOnlySavedToKeepIt` ("it is kept") |
| M10 recorded as done before the name is saved | `aCopyIsOnTheDriveBeforeItCounts` ("copy, with a journal") |
| M11 a move doesn't look at the name | `aCopyThatTheDriveDidNotSaveIsNeverDone` ("folder, move"), `aMoveIsOnTheDiskBeforeItsSourceGoes` |
| M12 files of a refused record are marked | `oneLineThatBreaksTheRulesIsEnough` |
| M13 no path rules when reading | `aRecordThatBreaksTheRulesIsDamaged` |
| M14, M15 a partial isn't marked | `aPartialIsMarkedWhateverElseCannotBeRead`. M15 needs a user that isn't root: the row is skipped for root |
| G1, G2, G3, each with T1 | `aMoveNeedsTheNewFolderConfirmed` ("reports an error"), `aMoveNeedsItsNameConfirmed`, `anInPlaceWriteThatWasNotSavedKeepsWhatItHeld` ("when the new file has the name") |

## Unverified

- Everything above is by reading. The code tip hasn't been compiled on Linux as far as this branch shows.
- The measured times that the queue row asks for. The handoff has rough ones from a PC in use, and none for Linux, where each file also costs a flush of its folder.
- Real drives: USB sticks, FAT and exFAT, network shares, a drive pulled out during a flush, a power cut.
- On Windows: that the flush of a file covers its name on FAT, exFAT and network shares. A new empty folder is never flushed there; the contract says so.
