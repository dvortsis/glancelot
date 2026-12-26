# B2-SLIM-B2 review, round 3: what came after the approval (PR 106)

**Verdict: CHANGES REQUIRED.** One finding blocks. It is a small gap in recovery, not in the design.

- Head: `000f887088778c3ef5f4eaba1c8e205314869e9c` (`claude/b2-slim-b2`).
- Reviewed: `git diff 163c4ff3 000f8870`. Round 2 covers the code before that.
- `163c4ff3` has no resolution of its own: its tree equals `git merge-tree --write-tree` of its two parents (`ad2e3535`).
- Reviewer: fresh context, implemented nothing here. "Tried" means that it ran on Windows, in a temporary folder of its own.
- Built: this head, not batch 16. In `src/app`, `src/core` and `include`, batch 16 (`e0ffd525`) is the same.

## Findings

### 1. Blocking: recovery marks a kept copy in one of three branches

The contract now says that a finished copy without a name of its own is made read-only. While a transfer runs, that holds on every route that was tried. In recovery (`src/app/operation_journal_reconcile.cpp`) only the branch at line 371 does it. The branch for an original that can't be read right now (line 368) and the one for a damaged record (lines 820 to 829) leave the file as it is. A running transfer marks it in the first of these cases (`takeBack`, `copy_move_service.cpp:2297`), so the two disagree.

Tried, both branches: the mark was missing each time. The lead has the details.

**Fix:** mark the copy in both branches, under the same conditions as at line 372. Tried for line 368: the copy is marked, and `operation_journal_tests` passes (166). For a damaged record, only where the name is one of ours and the original isn't proven to be there. Add a test for each. Marking early does no harm later: with the mark set before every decision (mutation M8), all recovery tests still pass, because `removeName` removes read-only partials.

### 2. Not blocking for this part, needed before `install()`: one refused name stops the whole transfer

Two changes meet here: names that end in a dot or a space are refused (batch 15), and items are recorded ahead (this packet). `recordAhead` (`copy_move_service.cpp:1862`) records a folder's files together without asking `name_guard`. When one of them has such a name, `recordIntents` refuses all of them, and `Recording` then counts the journal as broken.

It needs a folder with both `notes` and `notes.`, because without the neighbour Qt doesn't see the second file and `recordAhead` leaves it out. Tried, copy and move, a folder with `a.jpg`, `m.jpg`, `notes`, `notes.` and `z.jpg`:

| | Result |
|---|---|
| No journal | Four files are transferred, `notes.` is reported |
| With a journal | Nothing is transferred, and nothing after the folder runs: "Stopped, because Glancelot could no longer record the change." |

Nothing is lost, but the message is wrong. Fix: leave such an item out in `recordAhead`; `processItem` reports it when its turn comes.

### 3. Contract: Discard removes no partial

`OPERATION-JOURNAL.md` says "Reconcile and Discard can still remove a read-only partial where their own rules allow it". Reconcile can. `discard()` removes only the record. Tried: the original is away at one start and back before the next. The item is final by then, Discard succeeds, and the read-only partial stays for good, also when it is only half a copy. That is safe, but the sentence should say so. Removing it when the original is proven to be there would be better.

### 4. Tests that are missing

- **A copy that gets a name in the end is not marked.** Two mutations that leave such a copy read-only survived the tests that were run (M2, M3). By reading, the behaviour is right: `keepUnnamed` is called only after the last try to name the copy.
- **`keepUnnamed` without `release()`** (M1) survives on Windows, because Windows doesn't delete a read-only file. Linux has no such second barrier. By reading, `aKeptCopyIsNoLeftoverForAnyJournal` fails there.

### 5. Notes

- An Overwrite isn't recorded, and no confirmation offers it. So recovery doesn't see its copy. This was accepted before; settle it before Overwrite is offered.
- The in-place writes (`byContent`, lines 429 and 451) can also leave a partial unmarked. No service does one yet. C1B should look at it.
- Linux, by reading: on a file system without a no-replace rename, a finished copy has two names for a moment. After a crash right there, and if the person then renames the finished file and the original changed, the mark at line 372 also reaches that file, since both names are one file. Asking for a link count of 1 avoids it.

## The reasons in `path_writes_tests`

Each of the 23 entries was compared with the code. All hold:

- **Transfers:** `processItem` refuses source and target before any line that writes, for every mode. The temporary's folder is the target's. The reason text says "such an original of a move"; today the original of a copy is refused as well.
- **`replaceWithoutMerge`:** its only caller asks about all three names, now also about a chosen backup name.
- **The sweep:** the folder is asked about, and the names in it are our own pattern.
- **Recovery:** target, partial, backup and moved-aside paths are refused when they are recorded, for every kind. A source of that form is accepted for `Copy` only. There it reaches `look`, which uses the exact form of the path, and `moveBack`, which asks again. Nothing removes or renames it.
- **Refusals are reported:** `placeNewFile` and `replaceFileAtomically` say why. `giveName` and `makeReadOnly` refuse without a message, but no caller gets there with such a path.

Short (8.3) names: this drive makes none, so this is by reading only. A short name doesn't end in a dot or a space and leads to one folder.

## Attributes

Tried, copy and move, with an ordinary and a read-only original, in four ways: directly; with the name taken at the last moment; with the copy closed before its rename; and with the original gone and a free name. In all 16 cases the finished file is read-only exactly when the original was.

## Ends in the middle

The program ended itself at every step of the copy and journal hooks, with the original gone at the first try to name the copy and every name failing.

```
                  points  original there  marked  not yet marked  marked after recovery
move                  40              26       7               7                     14
copy                  37              23       7               7                     14
copy, Overwrite       25              19       1               5                      1
move, original stays  37              37       -               -                      -
```

The complete copy was there at every point where the original wasn't. For copy and move, recovery marks what the crash left unmarked. For Overwrite see the notes.

## Tests

On the unchanged head, Windows, Release:

```
path_writes_tests                 23 passed, 0 failed
copy_safety_tests                 11 passed, 0 failed, 1 skipped
copy_move_tests                   27 passed, 0 failed, 1 skipped
file_operation_service_tests       9 passed, 0 failed, 3 skipped
operation_journal_tests          166 passed, 0 failed, 1 skipped
operation_journal_service_tests   95 passed, 0 failed, 1 skipped
asset_group_tests                227 passed, 1 failed, 2 skipped    first run
asset_group_tests                228 passed, 0 failed, 2 skipped    second run
asset_group_ui_tests               3 passed, 0 failed               only theRootOfADriveHasOneSeparator
```

The failure of the first run was `aSourceThatCannotBeCheckedIsKept(another folder in its place, delete, folder)`: the batch didn't finish in time. Other builds were running. It isn't in the code under review.

Mutations of the reviewer. "Service" is six tests of `operation_journal_service_tests` about the copy's name and the mark (14 results); "journal" is all of `operation_journal_tests`, run for changes in the journal's own files.

| Mutation | Tests that failed |
|---|---|
| Control: a kept copy isn't marked | `aKeptCopyIsNoLeftoverForAnyJournal`, all three rows |
| M1: a marked copy isn't released | none, see finding 4 |
| M2: a copy that got a free name is marked too | none, see finding 4 |
| M3: the mark comes before the last try to name the copy | none, see finding 4 |
| M4: `giveName` doesn't ask about the names | none; its callers ask |
| M5: `makeReadOnly` doesn't ask | none; its callers ask |
| M6: recovery marks without looking at the kind of item | none |
| M7: a copy's target may end in a dot as well | `aCopyMayReadFromAFolderThatEndsInADot` |
| M8: recovery marks before it decides | none; the mark never gets in the way of a removal |
| M9: recovery marks only a copy of full size | `partialIsKeptWhenItsSourceIsGone` |
| M10: a kept copy of an Overwrite isn't marked | The row `copy that replaces` of `aKeptCopyIsNoLeftoverForAnyJournal` |

The 24-hour tests and the test for the record of a last copy that gets a free name check what they say, by reading. The separator test was run.

Speed was not measured: per file, the new work is one look at the path's text.

## Not verified

- Linux was read, not run. The mark is the owner's write bit, taken from the open file, so it also counts for root and for another person's file. Recovery can't mark a file that belongs to someone else; the record keeps it then.
- Whether a server passes the mark on between systems, for example when Windows sets it over a share and Linux reads the same folder directly.
- Drives that refuse the attribute, FAT and exFAT, real network shares, a real second volume, power loss.
- The rest of `asset_group_ui_tests`, and the full suite.
