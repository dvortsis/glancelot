# C1B review: the rule for the rating copies that are kept

**Verdict: APPROVED** (December 31, 2026), by reading. Nothing blocks. Nothing of this head had been compiled or run when it was reviewed.

| | |
| --- | --- |
| Pull request | 131, branch `claude/c1b` |
| Reviewed | `git diff b1369aab7f99841a7269e2438cfa1ee4116346f4 bd2d03b3e1411e00ba43d54d8e0c330fb16b4879`: the code and tests in `0035c86d`, the documents in `bd2d03b3` |
| Also read | `db213d00`, which came during the review. It changes only the contract's step 9 and the handoff, and it agrees with the code |
| Before | `C1B-REVIEW-LAST.md` (branch `claude/review-c1b-last`), two blocking findings at `b1369aab` |
| How | By a fresh reviewer who never worked on C1B. Nothing was built or run |

Line numbers are those of `bd2d03b3`. S0 is the sidecar before the first write, F1, F2 and so on are what the service wrote.

## The code and the rule

The code does what the rule says, with one deviation that costs nothing (point 1 under "Not blocking").

| The rule | In the code |
| --- | --- |
| An unconfirmed write removes what it moved aside only if that is exactly the chain's last file, and the chain's copy is still there | `src/app/sidecar_service.cpp:891` and `895`. The content is compared with the checksum of what was read (and the copy in the journal with that), the identity once for the file that was sealed and once more for the file that was moved aside. `removeBackup` then compares the content again |
| A confirmed write releases the copy only if it replaced exactly the chain's last file | 891 to 893. Compared is the file that was read and sealed, not the one that was moved aside (point 1). A new sidecar has no checksum of earlier content, so it never matches |
| The chain ends with a confirmed write in any case | `end()` (111) takes it out before anything is decided, and only the unconfirmed branch puts one back (907) |
| Nothing is searched or taken over | `keptCopies()` of `Record` and the search are gone. The function of the same name in `OperationJournal` is another one and is in use |
| `releaseBackup()` leaves the record when another item has a sealed copy | `src/app/operation_journal_reconcile.cpp:1262-1267`. If the copies can't all be listed, the record stays too |
| Stop is checked between copies | 929 to 933 |
| What can't be read counts as unknown | No file number (0), a missing snapshot, a link or a folder is never the same file (121). Without a snapshot of the file that was moved aside, of the new file before, or of it after the replace, no chain goes on (900, 904) |

## The two findings of the last review

**Finding 1, a copy that is out of date costs the last confirmed state: closed.**

- A copy that couldn't be released is no longer in any chain, so it can't stand for a later state. The next unconfirmed write keeps the confirmed one.
- After a stop or a crash between the confirmed write and the release, the chain is gone with the service. The copy stays.
- Another window's confirmed write gives the sidecar another file number, so this window's chain ends at its next write. The same holds for the service's own last content, written again by another window.
- Another program's version at the last moment starts a chain of its own. `releaseBackup()` never removes it, because it isn't the sealed content. An unconfirmed write after it removes only the service's own file.
- Another photo of the same name, and a volume with another number: another identity, so nothing goes.

**Finding 2, the sidecar was lost and made anew: closed.** In the same run the new file has no earlier content, so the chain ends without a release, and the second confirmed write finds no chain. After a restart there is no chain at all.

**Finding 3 (the record with other sidecars' copies), 5 (stop) and 6 (the search) are closed too.** For 4, a new sidecar that nobody could ask about still counts as confirmed, and it releases nothing.

## Attempts to break the rule

- **What can be lost at most.** The last file of a chain was written by this service and is unchanged since. What another program wrote is in the chain's copy or in a file that stays. That holds also when the chain began with another program's version from the last moment: the service's file wasn't made from that one then, but `releaseBackup()` refuses to remove it, because it isn't the sealed content. So at most this service's own marks can be lost, and only together with the file in place.
- **Steps and crashes.** The copy is checked before the last file goes, and a confirmed write releases only after its record is finished. If an outcome can't be recorded, `release()` isn't reached. If the replace fails, the chain stays as it was, and the next write compares again.
- **Two windows or processes.** Each removes only files that it moved aside itself. A window can't release the copy of another one's chain. Between the confirmed write and the release, `releaseBackup()` compares the sidecar with what was saved.
- **Two spellings of a folder, a link to it, hard links.** One chain for each path, and the comparison of the file decides. A change through another hard link changes the content.
- **A file number that is given again.** The size, the time in the drive's own unit and the SHA-256 have to agree as well. A file that agrees in all of that says the same, so no content is lost.
- **Renamed or moved with the photo.** At the new path there is no chain. Back at the old path, the chain goes on only if it is still the same unchanged file. Point 2 says what that leaves open.
- **Put back, moved to the trash, or removed by hand.** The copy is no longer the one that was kept, or the sidecar isn't the last file. Both keep what is there. The accepted case is described in the contract since `db213d00`.
- **The moment between the seal and the replace.** An edit by another program is noticed, whatever the drive says (`code`, 882 to 888), and nothing is released or removed. Point 1 has the two cases that a confirmed write doesn't notice.
- **Writes that wait.** One that has confirmed a sidecar and waits for another file releases at its end. A later write that could share a sidecar makes it finish first.

## Windows, by reading

- Microsoft's page for `ReplaceFileW` says that the resulting file has the file ID of the replacement file. The code compares the temporary copy before the replace with the sidecar after it (861, 872, 904), which is the right pair. The file that was replaced is the one under the backup name, and it is compared with the chain's last file (895). The fallback with two `MoveFileExW` calls keeps both numbers on NTFS.
- If a volume behaves otherwise, the comparison fails and a copy stays. No path was found on which a wrong number removes something.
- The snapshots open only attributes and share everything, so a scanner that has the file open doesn't make them fail.
- The long-path form is used for all of them. `QSet` and the other headers that are still needed are included where they are used.

## Not blocking

1. **A confirmed write releases the copy in two cases in which it didn't replace exactly the chain's last file** (`src/app/sidecar_service.cpp:891-893`). `end()` compares the file that was read and sealed. What happens to the name between the seal and the replace isn't compared:
   - another window puts a file with the very same content there. It has another number, and the copy is released all the same;
   - on Windows only, the sidecar is removed in that moment. `replaceFileAtomically()` then just gives the new file its name and reports success (`src/app/copy_move_service.cpp:1244-1252`), so the code is `Written` and the copy is released although nothing was replaced. On Linux the replace fails instead.

   Neither loses anything: the content that the drive confirmed was made from the bytes of the chain's last file, and `releaseBackup()` checks that it is in place. Releasing only when nothing of this happened would be the letter of the rule; it isn't needed for safety.
2. **A way to the accepted case without a second window.** F1 isn't confirmed because nobody could ask the drive for a moment, and S0 is kept. The person renames or moves the photo with its sidecar in the app and takes that back. This saves the name, and the file is still the same one. The next write isn't confirmed either, so F1 goes, although the drive had it by then. A later flush of the same folder for another photo can do the same. What is at stake is only this service's own marks in F1, and only if the new file is lost too. S0 stays, and F1 is sealed in the journal until that record is pruned. It is the same weighing as in the accepted case, but it isn't on the list of what the lead accepted, so it is named here. No change is asked for.
3. **Four guards have no test that fails without them:**
   - `code == Code::Written` for the release (893): a chain, another program's edit in the last moment, and a confirmed write. Expected: the chain's copy and the other program's version both stay;
   - the file number 0 in `isSame()` (122): no row of the sidecar tests uses `noFileIndexForTesting`. Expected: two unconfirmed writes leave two copies;
   - the file that was moved aside compared with the last one (895). The fault runs m and n take it out only together with the comparison in `end()`. A row in which `beforeReplace` puts another file with the same content and time there, before an unconfirmed write, would show it: both copies stay;
   - the new file before and after the replace (904).
4. **`src/app/sidecar_service.hpp:24` still describes the old rule:** "The earlier sidecar is kept beside it until a write is confirmed." After a restart, a new file or another program's version it stays. One sentence, with the next change.
5. **The chains have no limit of their own.** One entry stays for each sidecar whose last write wasn't confirmed, until it is written again or the service ends. With its paths that is, by estimate, somewhat under a kilobyte, so some tens of megabytes for 50,000 photos after an error. The path in `last` repeats the key and could go. A limit would be safe too, since a dropped chain only costs a copy.
6. **On Windows, a sidecar with a named stream,** such as the mark of a downloaded file, may get a later time when `ReplaceFileW` carries the stream over. Then no chain starts, and each unconfirmed write of it leaves a copy. Safe, but worth one look in the Windows run.

## Tests and fault runs j to n

Traced by reading, each named row fails for the reason that it names.

- In `aFileThatIsNotOursEndsTheChain`, one half changes only the content (same file, size and time) and the other only the file (same content and time), each with a confirmed and an unconfirmed write. So the runs j and m each hit their own comparison.
- `closingStopsBetweenTwoCopies` holds the thread at the first copy until closing has asked it to stop, so the order decides and not the time.
- `releaseKeepsARecordWithAnotherCopy` also shows that the record goes with normal pruning.
- The rows that lost their old meaning (a copy that goes after a restart, two windows with one copy) were replaced by rows for the new rule, as decided.
- No fixed sleep was added.

## Unverified

- That it compiles and passes, on Linux and on Windows. The runs at `0035c86d`, with the fault runs, were still queued.
- The behaviour of `ReplaceFileW` with file numbers and times, by Microsoft's page and not by a run.
- FAT, exFAT, ReFS, network drives and a drive that really reports errors.
- The time with many kept copies, which belongs to JOURNAL-SPEED.

## Confirmation at `a975192021264ee4a99c8c4a6308ca20db447ac2` (January 1, 2027)

**Verdict: APPROVED** for that head, by reading. Nothing blocks. Nothing was built or run for this round.

**The answer to the points above, `git diff bd2d03b3 b4da09a2`.** No line of code changed, only tests, one comment and two documents.

- Point 2: the contract and the handoff now name the way with one window among the accepted cases.
- Point 3: each of the four guards has a row, and each row fails for its own reason when its guard is taken out (fault run o).
  - Another program's edit before a confirmed write: without `code == Code::Written` the first copy would go.
  - No file numbers: without the check for 0, two files without a number would count as one, and the first version would go.
  - The same content in another file before an unconfirmed write: `end()` has compared the sealed file by then, so only the comparison of the file that was moved aside keeps it.
  - The same content in another file after the replace: it comes while the drive is asked, when the new file already has the name. Without the comparison before and after the replace, the next write would take it for the service's own.
  - The rows check that the other program's step took place (`came`), so they can't pass without it. No fixed sleep.
- Point 4: the comment in `sidecar_service.hpp` describes the new rule. It says that what the service didn't write itself is kept; the first version of a new sidecar is kept as well. That is one more copy than it says, and needs no change now.
- Point 6: a test for Windows only checks that the first content stays, and prints how many copies there are.
- Points 1 and 5 stay as they are, which is fine.

**The merge `67993cf0` with `4f3c94fc`.** Git's own result, nothing was resolved by hand (`--remerge-diff` is empty). Both sides changed four files:

- `viewer_controller.hpp` and `.cpp`: this packet adds the service, its accessor and an include. The base makes "Reveal in File Manager" answer later. They share no state. The late answer is bound to the controller, so it can't arrive after the controller and its services are gone.
- `CMakeLists.txt`: one include each in different places. The new test programs of the base that compile the controller link `glancelot_platform`, which has the sidecar service, as the older ones do.
- `translations/glancelot_en_XA.ts`: a context of its own on one side, one message in another context on the other. Both are there.

What could differ in meaning without a conflict:

- **The order at start is the same as before.** The base didn't touch `app/main.cpp`, the journal, the sweep of old temporary files or the check at the start. The journal is installed before the controller, so a rating is recorded from the first moment. The check runs once the first picture is there and takes only operations whose window is gone. The service releases nothing at start and takes nothing over. If the check has a record at the moment when a copy should go, the copy stays, as the rule says.
- **The window for kept files.** A kept sidecar is listed as long as its record holds the file. The report looks again after each finished write, and the service removes copies before it reports the write, so a copy that went isn't listed any more. A record that is left only for another item's sealed copy holds no file and isn't listed. "Show" on a file that went in that moment says that it may be gone, which is right for a released copy too.

**Unverified for this head:** the main run and the fault runs at `67993cf0`, including run o, were still queued, and nothing was built on Windows. The handoff has a green Linux run at `0035c86d`, before the new tests and the merge.
