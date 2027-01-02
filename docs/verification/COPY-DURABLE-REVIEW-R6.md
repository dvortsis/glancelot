# COPY-DURABLE review, rounds 7 and 8

**Verdict: CHANGES REQUIRED, by reading only.** The lead has the blocking finding and some related ones, which aren't described here. The fix is small. The six findings below are low and don't block.

| | |
| --- | --- |
| PR, branch | 126, `claude/copy-durable` |
| Reviewed | `git diff 80f9ff88d50bc1079e3d6dd6a08706e869c25550 c6f6aabdfe52439dd23c1cb00d168d3c943fdee3` |
| Earlier rounds | `COPY-DURABLE-REVIEW.md`, `-R2.md` to `-R5.md`; not repeated here |
| Reviewer | Fresh context, implemented nothing here, reviewed no earlier round |
| Built, run or measured by me | **Nothing** |
| Skill `application-interface-design` | Read before the UI part |

## What I read

| Part | By reading |
| --- | --- |
| An error for a folder is remembered | The folder is found by volume and number, through links, and for folders below, and it is asked about by one at a time. Nothing waits on the GUI thread |
| Recovery in a folder that waits | Holds. The second name is added without replacing anything, nothing is recorded, and both names stay. A crash or power cut before, between or after these steps leaves at least the name that the file had before. Without hard links, for folders and links, and without a file number, nothing is touched |
| "Put back" with both names | Holds. The other name goes only after the first one was asked about |
| The list of kept files | Holds. A file with both names isn't called an older copy, and has no action |
| Read-only file with two names on Windows | Holds by reading. It uses the same call as the removal of a moved original. Only Windows can prove it |
| A folder that can't be opened | Holds for a move: the item fails and its original stays |
| The notice | Holds. It can always be closed, by mouse, Enter or Escape. It stays below the bar at the top, or waits for the end of the transfer |
| Two notices | The last two are shown together, each once |
| Texts | True and plain, and each says what to do. All five new ones are in `translations/glancelot_en_XA.ts`, and the one that was replaced is gone |

## Two things that were left on purpose

**On Windows the first original moves back in one step, without a second name. Acceptable.** Nobody knows about the error before that flush. NTFS keeps a journal of renames, so the file has its old name or its new one after a power cut. FAT and exFAT don't promise that, but they have no hard links either, so a second name wouldn't help there.

**"Put back" by a person moves in one step on Windows, or without hard links, in a folder that waits. Acceptable** for the same reason: the person asked for it, and the message says that the drive reported an error. The contract should name both exceptions; it says "keeps both until then" for every original.

If the lead wants it stricter: on Windows, add the second name, ask, then remove the first, as elsewhere, and rename only where there are no hard links.

## Can it block a person for good?

No. A new start asks again, and copying works in the meantime. A folder whose drive always reports an error is never settled, but recovery reports it once and not at each start. Findings 1 and 2 are about waiting longer than needed.

## Tab

- **The photo.** Without the filmstrip, Tab now goes on to the next control. With it, and in the Both view, nothing changes. Shift+Tab has its own handler and still opens or enters the folder tree. No command uses Tab.
- **The folder's address field.** With a suggestion, Tab takes it, as before. Without one it goes on. Shift+Tab was never held there. See finding 3.

## Findings, none blocking

### 1. Low: another drive at the same place waits too

`src/app/copy_move_service.cpp:427`

**Scenario:** a USB stick reports an error and is pulled out. Another one gets the same letter or mount point. Moves to it are refused until Glancelot is restarted, because the path is remembered as well. The text says to restart, so the way out is clear. **Fix, if wanted:** don't go by the path alone when the folder there is on another volume.

### 2. Low: a full disk counts like a broken one

`src/app/copy_move_service.cpp:397`

A folder whose flush fails for lack of space also waits until the next start, although freeing space would solve it. **Fix, if wanted:** don't remember that one error.

### 3. Low: a quick Tab leaves the address field

`ui/FolderTree.qml:547`

Suggestions come 120 ms after typing, and again after one was taken. **Scenario:** a person types part of a name and presses Tab at once, or presses it twice to go two folders down. The keyboard leaves the field; before, that key did nothing. **Fix:** while suggestions are on their way, wait for them, but not for longer than a moment.

### 4. Low: "An older copy" when a second name can't be removed

`src/app/operation_journal_reconcile.cpp`, `lookForHeld`

If the removal of a second name fails, recovery still reports it as an older copy of the file. It is the same file. The list of kept files already has the right words. **Fix:** use them here as well.

### 5. Low: Windows doesn't remember an error of a copied file

`src/app/copy_move_service.cpp`, `TemporaryCopy::place` and `syncName`

There, a file's own flush covers its name. When that reports an error, the item fails and its original stays, but the folder isn't remembered, and the next item is tried. Each original still depends on its own answer, so nothing is lost. The contract says that an error counts whichever part of the program got it. **Fix:** a sentence in the contract, or remember it. The Windows rows of `afterAnErrorNothingIsMovedThere` show only an error that the test makes up.

### 6. Low: a third notice drops the first

`ui/DeleteFlow.qml`, `keepNotice`

Only the last two stay. Three folders that couldn't be removed are rare, so this can stay as it is.

## Tests

- **Each new assertion can fail,** by reading. The changes listed for rounds 7 and 8 fit the tests they name.
- **No fixed sleeps.** One wait of 300 ms shows that nothing happens, and carries its `sleep-ok` reason. All deadlines are 10 s or more.
- **Folders.** The tests write only in temporary folders that they made.
- **The split.** Two tests moved from `asset_group_ui` to `lasting_notice_ui`. All their cases are there, and four were added: the filmstrip, right-to-left, and Escape in the grid and in full screen.
- **The moved tests run nowhere yet.** The root `CMakeLists.txt` doesn't include `cmake/LastingNoticeTests.cmake`. The include line has to be in the commit that is merged.
- **Missing:** a direct check that Tab with a suggestion still takes it. The address field without one is only on the way of the "photo" cases.

## Grants

The packet's queue row names no files, so I compared with the handoff. It names all 20 files, and the two lines outside of the grants: Tab in `ui/Main.qml` and in `ui/FolderTree.qml`. Both are needed and small. No shared header and no root CMake file is changed. The queue change is the packet's own row.

## Results that I could read

| Commit | On Linux |
| --- | --- |
| fe32a4fe | `operation_journal`, `operation_journal_service`, `path_writes`, `asset_group_ui` and `lasting_notice_ui` passed (5 of 5) |
| 7b7f810d | `operation_journal`, `operation_journal_service` and `path_writes` passed (3 of 3) |
| c6f6aabd | Changes only the handoff since 7b7f810d. Its log was empty when I finished |

## Not verified

- **The run with deliberate faults.** Its log was empty when I finished, so by a run it isn't shown that these tests can fail.
- **The other programs of this branch at round 8,** among them `folder_grid`, `failed_open_ui`, `stack_confirm_ui`, `b1_followup_opened_ui` and `translation_coverage_ui`.
- **Everything on Windows.** Nothing since round 1 has been compiled with MSVC. Only Windows can prove:
  - removing one of two names of a read-only file, with its attribute kept: `afterAnErrorItsFolderWaits(read-only originals to put back)`;
  - a second name for an original, also a read-only one, and the one-step move of the first;
  - that a folder is recognised by its number, through a junction as well;
  - `aWholeCopyThatCannotBeChecked` and `aSavedCopyInUseSaysSo`.
- **Real drives:** one that reports an error, one that is pulled out, FAT and exFAT, a network drive.
- **On a screen and with a screen reader:** the new texts, two notices together, right-to-left.

## Next round

The fix diff only. If it stays as small as proposed, the same reviewer may confirm it.
