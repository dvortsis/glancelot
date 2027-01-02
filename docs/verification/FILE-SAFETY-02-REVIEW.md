# FILE-SAFETY-02 review, part a: PR 155

**Verdict: CHANGES REQUIRED.** One point blocks: the title of the results is wrong for a copy. The file handling itself has no blocking finding.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this packet.
- **Reviewed:** `git diff a38fd11a52b24b78d94f6531a0075d61f3372e5c 630fff04b80473fd2fc4e10d0019f17a106ae06c` on `claude/file-safety-02`. The code is that of `c58c4b175e8e972a2c623326c4e5d167af820865`; the later commit changes only the handoff.
- **How:** by reading only. Nothing was compiled or run, here or on a test machine. The packet's own runs hadn't ended.

## Blocking

**B-1. Copying a folder that holds a link is reported under the title "Moved, with 1 thing to check"** (`ui/TransferFlow.qml:776`).

- The link is now a failure of its own, and the folder around it counts as copied. So every pasted item was transferred, `untransferredCount` is 0, and the list of results opens because of the link.
- The title then takes its last branch, which has words only for a move. The line below it says "1 of 1 items were copied."
- Before this packet, a copy couldn't get there: a failed item inside a folder made the folder incomplete, and the only remark a finished copy can have isn't listed. Now it happens with every such folder, in the case that the packet is about. The person is told that their originals are no longer where they were.
- `aCopySaysWhatItLeftOut` asks `failureText` directly and never opens the dialog, so it can't notice.

Needed: the title for a copy (one and several), its entries in the test language, and a UI test that pastes a copied folder with a link and reads the dialog, as `aLinkLeftBehindByAMoveIsSaid` does for a move. The grant for `ui/TransferFlow.qml` covers two sentences, so the lead has to extend it.

## Not blocking

- **N-1.** `ChangedCopyLeft` has words of its own for a copy in the service, but the list still shows the move's sentence ("It changed after you confirmed, so it was left in place. An older copy couldn't be removed."). It needs a changed source and an unfinished copy that can't be removed, so it is rare.
- **N-2.** The handoff says that the destination has no copy of a source that changed. There is one exception, by an older rule: when the source can't be found any more at that moment, the copy is kept and reported as unconfirmed. One sentence in the handoff is enough.
- **N-3.** A copy that has to compare the contents shows "Copying ..." meanwhile, and a move shows "Checking ...". With a large video the progress stands at its end for a while. The same status would fit.
- **N-4.** The comment at `openHeld` says that only drives run by Windows itself are held. The check goes by the name of the file system, and another driver can report "FAT32" too; the virtual drive of a cloud service may. Size, times and file number are still compared there. The comment should say what is checked.

## What I checked

| Question | Result |
| --- | --- |
| When the original goes | Only after the copy has its name, was seen there whole, and the source is the same file with the same size and times. Each way to "unknown" keeps it |
| The two handles | The first one reads and shares reading and deleting; the second one deletes and shares the same. They allow each other. Programs that only read, but don't share deleting, can still read while the first one is open |
| A name that stays until the last handle closes | The first handle is closed right after the removal, before the journal's "done", before the next file, and before the folder's own removal |
| Handles after an error, a cancel or an early return | Each belongs to an object of this one step, so it closes with it |
| Programs that open, rename or delete the source meanwhile | Another file under the name has another file number, or the held one gets another. Then the contents are compared or nothing is removed. A source that is being deleted counts as unknown, and the copy stays |
| A read-only source | As at the base |
| The ten seconds | Measured from read to read and up to the removal, for each file. The clock goes on during sleep. A slow read or a slow flush can only lead to one more comparison |
| Journal | The order of intent, outcome and clean-up is unchanged. A crash during the comparison leaves the source and the whole copy, which the contract's table calls unknown. A changed source of a copy is recorded as changed before the unfinished copy goes |
| Links | Symbolic links, junctions, mounted folders and any other tag with the system's "name surrogate" bit are left alone in a folder, and not counted as bytes. OneDrive, deduplication, compression and app aliases don't have the bit. A dangling junction is named, and a dangling symbolic link stays a broken link, as before. A link to a file is still copied as a file. A picked link is treated as before |
| False alarms | Reading doesn't matter. When only the change time moved, or a program has the file open for writing, the contents decide. A new modified time alone refuses the copy, with "Try again" |
| Cost of an ordinary copy | Windows: one more open and two questions to an open file. Linux: two questions. No second read. A move to another drive also asks for the file system once per file |
| Sentences | The two new ones are right, and matched before the general ones |
| Compile errors, also in Windows-only code | None found by reading |
| Fixed sleeps, short deadlines | None |
| Files | All within the grant. `pr_guard.py` against the base: no error |

**Other pull requests.** PR 154 changes one comment in `copy_move_service.cpp` and makes the sweep of old temporary files need the journal; that doesn't touch what this packet does. PR 131 and PR 148 change none of its code. PR 144 also changes `link_policy.hpp`, in another function. All of them, and PR 126 and PR 128, join without a conflict in this packet's files. The conflict of PR 131, PR 148 and PR 154 in `src/worker/main.cpp` exists with the base alone, and so does that of PR 141 in `CMakeLists.txt`.

**Fault runs.** There are 27. By reading, each is aimed at the line that it names, and the Linux ones must fail. Three of the Windows ones (C4, C5 and M7b) fail only if Windows doesn't show a writer's new times before it closes the file. If one of them passes, that is the reason to look at first. No fault covers the title of B-1.

## Not verified

- Anything compiled or run.
- A real FAT or exFAT drive. The tests put a hook on an ordinary drive, where a removed name is free at once. So the older form of removal, and the name that stays until the first handle closes, were only read. A run with a small virtual FAT32 and an exFAT drive on the Windows test machine would show both, with a folder move among them. I recommend it before the merge.
- A real OneDrive folder and a network drive.
