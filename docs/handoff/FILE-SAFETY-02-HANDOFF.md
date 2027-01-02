# FILE-SAFETY-02 handoff, part a: links in copied folders, and sources compared at the end

- **Branch:** `claude/file-safety-02`, PR [dvortsis/glancelot#155](https://github.com/dvortsis/glancelot/pull/155) (draft), against `lead/integrate-19`
- **Exact base:** `a38fd11a52b24b78d94f6531a0075d61f3372e5c` (`lead/integrate-19`)
- **Code tip:** `27fae8e208efcb8ab54fd8353ab0e06b9cdebb5d`. Later commits change only this document unless they say otherwise
- **Review:** `docs/verification/FILE-SAFETY-02-REVIEW.md` on `claude/review-file-safety-02` read `630fff04`. The second round, `docs/verification/FILE-SAFETY-02-REVIEW-R2.md` on `claude/review-file-safety-02-r2`, read `1156ee6f`. The points of both are in the code tip
- **State:** neither compiled nor tested yet. Two Linux runs are queued, and the Windows runs are planned. See "Tests"

## What was open at the base

| Claim | At the base | Now |
|---|---|---|
| A `.lnk` shortcut in a transfer is an ordinary file | Done, with a test: `asset_group`, `aShortcutIsAnOrdinaryFile`, copy and move | Unchanged |
| A move never takes files out of a linked folder | Done for symbolic links and junctions, with a test: `aMoveLeavesALinkedFolderAlone` | Also for every other kind of link to a folder |
| A copy doesn't enter a link inside a folder | Open. On Windows a junction was entered. Elsewhere a symbolic link to a folder gave "Cannot open source file." and made the folder incomplete | Done |
| On a volume without file IDs, different items aren't taken for duplicates | Done (`provenSame`), with a test in `file_operations` | Unchanged |

These come from reading the code. The tests that show them are in the queued runs.

## What a person sees

- Copying a folder that holds a link to another folder copies everything else and lists the link: "It's a link to a folder, so it wasn't copied." The link counts as one item that wasn't copied, and the folder itself as copied. A move already does this. What the link leads to isn't counted as work. The list opens under "Copied, with 1 thing to check", or the number of things.
- A link that was picked itself is treated as before. A link behind it isn't followed.
- Folders and files that OneDrive or another cloud service keeps are no links. They are copied as before.
- A copy compares its source at the end. If the source changed, the destination has no copy of it, and the list says "It changed while it was being copied, so it wasn't copied. Try again." With Overwrite, the old file in the destination stays. There is one exception, by an older rule: if the source can't be found any more at that moment, the finished copy is kept and reported as unconfirmed.
- If such a copy has to compare the contents, the status says "Checking ..." meanwhile.
- A move from a memory card (FAT, FAT32 or exFAT, on this computer) reads each file once on Windows. Until the original goes, other programs can read it but not write to it.
- Where that can't be had, the original is read once more before it goes: on Linux, when another program had the file open for writing first, on network drives, and when the move rested for more than ten seconds, as in a pause. The status says "Checking ..." meanwhile. It can be paused and cancelled.
- When a move with Overwrite had to compare the contents and couldn't, it replaces nothing. If, in this case only, the original can't be found or reached any more, the finished copy is kept under a free name beside the old file.
- A copy or move that couldn't compare the contents says "It couldn't be compared with its copy, so the copy was removed. Try again." when it took the copy back.

## How it works

- `link_policy.hpp`: `tagLeadsElsewhere` and `leadsElsewhere`, moved from `file_operations.cpp`, decide for deletes, copies and moves what a link is. The mark of a cloud folder doesn't count.
- `conditionAfterReading` asks the open handle for size, times and change time after the last read, before the copy is saved or named. If only the change time moved, or a program has the file open for writing, the contents are compared with the unfinished copy.
- `removeIfUnchanged` can compare the contents too. On Windows it reads through the handle that removes the original and lets nobody write meanwhile.
- `openHeld` (Windows) opens the source for reading and shares it for reading and deleting, not for writing. The copy reads through this handle, and it stays open until the original is removed. It isn't opened for deleting itself, because programs that don't share that, and that is most of them, then couldn't read the file. The handle that removes the original is opened while the first one is still open, and both must show the same file number, size and times.
- What is held goes by what the volume says of itself: its file system is called FAT, FAT32 or exFAT, it isn't on a server, and it can name the disk it is on (`namesItsDisk`). A program's own driver can call its drive FAT32 too. Without a disk behind it, its files aren't held, and the contents are compared. A driver that names a disk as well isn't recognised. File number, size and times are compared in any case.
- The handle lives as long as the step for this file. Pausing, the journal's records, and a search for another free name all happen within it. A new attempt by the person begins with a new handle and reads the file again.
- `Rest` notices when the source went unread for more than ten seconds, by a clock that goes on while the computer sleeps. A card could have left its reader meanwhile, so the contents are compared then.
- `keepsChangeTime` knows the file systems that keep a change time. Any other counts as one that doesn't. On a network drive the file's own two times have to differ.

## Files changed

```text
$ git diff --name-only a38fd11a52b24b78d94f6531a0075d61f3372e5c..HEAD
CMakeLists.txt
cmake/FileSafety02Tests.cmake
docs/WORK-QUEUE.yaml
docs/handoff/FILE-SAFETY-02-HANDOFF.md
src/app/copy_move_service.cpp
src/app/copy_safety.hpp
src/core/file_operations.cpp
src/core/link_policy.hpp
tests/asset_group_tests.cpp
tests/asset_group_ui_tests.cpp
tests/file_safety_02_tests.cpp
tests/operation_journal_service_tests.cpp
translations/glancelot_en_XA.ts
ui/TransferFlow.qml
```

All of them are granted by the row or by the lead's brief (`copy_safety.hpp`, and in `copy_move_service.cpp` more than the classification). In `CMakeLists.txt` it is one include line, in the queue only this row's state, branch and pr. In `ui/TransferFlow.qml` the lead granted the titles and texts for copies. The title has words for a copy, and four sentences are new; one older sentence, "so it was left in place", now says "so it wasn't copied" for a copy. Nothing else in the interface changed, so no design skill was used. The test language's entries were written by hand in its pattern, because nothing is built on the PC.

## Tests

| Test | What it covers |
|---|---|
| `whichMarksAreLinks` | Ten Windows marks: three links, seven others, OneDrive's among them |
| `aCopyLeavesALinkInAFolder` | In a folder, deeper, and on Windows one whose target is gone: the message, the counts, the copied files, and the linked folder's file unchanged |
| `aLinkThatWasPicked` | As before, and a link behind it isn't followed |
| `aLinkToAFileIsStillCopiedAsAFile` | As before |
| `otherMarkedFolders` (Windows) | Another kind of link is left alone; a mark that is no link isn't called one |
| `aCopyComparesItsSourceAtTheEnd` | New copy, Overwrite and in a folder; changes that matter, and changes that don't (attributes, and outside Windows a new name, a removal, a replacement). An unchanged source is read once, and the status says when one is compared |
| `aSourceThatIsOpenForWriting` | Copy and move, also with Overwrite, while another program has the source open |
| `aCopyWhoseSourceCannotBeLookedAtAgain` | "Unreadable", not "Changed", and no copy |
| `aMoveWithoutAChangeTime` | Five moments, a pause among them, each as a new copy and with Overwrite. On Windows other programs can read the file and can't write to it, and it is read once. On Linux the change is found |
| `aMoveWhoseNameIsTakenMeanwhile` | The source stays held while the copy looks for another name |
| `aMoveWhoseSourceCannotBeHeld` | Another program had it open for writing first and closes it before the original would go: the contents are compared |
| `aMoveAfterALongRestReadsAgain` | The ten seconds, made shorter by a test hook |
| `aMoveWithAChangeTimeReadsOnce` | No second read where none is needed |
| `theComparisonDoesNotEnd` | Unreadable and cancelled, copy and move, and a move with Overwrite: the old file stays |
| `anOverwriteWhoseSourceGoesAway` | The contents had to be compared, and the source is removed or its drive doesn't answer: the old file and the copy both stay |
| `asset_group_ui`: `aLinkLeftOutOfACopyIsSaid` | A copied folder with one link and with two: the title, the count, the sentence |
| `asset_group_ui`: `aCopySaysWhatItLeftOut`, `aCopySaysWhereItsUnfinishedCopyIs` | The sentences for a copy, and the move's as before |
| `operation_journal_service`: `aCopyWhoseSourceChangedIsRecordedSo` | The journal's outcome |
| `asset_group`: `aLinkBackUpTheSourceIsNotFollowed`, `aDanglingLinkIsReported` | Changed expectations: the link is named, and the folder around it is no longer incomplete |

A drive without a change time is a test hook (`noChangeTimeHookForTesting`). With Overwrite, the first replace is made to fail, as between two drives, and each row checks that the file was copied. No test in the repository uses a real card. A separate run on the Windows machine is prepared, with a real FAT32 and a real exFAT volume in a disk file that it makes and deletes itself.

**Runs.** Output follows when they have ended.

- Linux, targeted, on the code tip: queued
- Linux, with deliberate faults, one for each new or changed assertion that Linux can show: queued
- Windows, targeted and with the faults: planned, to be started by the lead

## Decisions taken

- **The link's message has its own words for a copy** and the same code, `LinkKept`, so it counts and shows as in a move. The alternative was the move's sentence, which says "moved".
- **If only the change time moved, the contents decide.** Setting an attribute or fetching a file from the cloud moves that time too. Refusing those copies would be wrong; ignoring the time would be unsafe. It costs a second read, in this case only.
- **Without a change time, the source is held, or else the contents are compared, and the original goes.** Always keeping the original would make a move from a card useless, and reading everything twice would make it slow.
- **Only FAT, FAT32 and exFAT volumes that aren't on a server and can name their disk are held.** Behind a server or another driver a file can change without Windows being asked. A volume that can't answer costs a second read, no more.
- **A move with Overwrite replaces nothing when the original had to be compared and couldn't be.** In this case both files are kept, also when the original is gone.
- **Linux keeps the second read.** A read lease only delays a program that opens the file for writing, until `lease-break-time` runs out. It needs the owner's rights, and the manual ([F_GETLEASE](https://man7.org/linux/man-pages/man2/F_GETLEASE.2const.html)) doesn't say which file systems support it.
- **An unknown file system counts as one without a change time.** A second read is the cheaper mistake.
- **With Overwrite, a move from such a drive compares twice:** before the old file is replaced, and before the original goes. That is a third read, for these moves only.
- **A link to a file in a folder is still copied as the file it leads to**, in a copy and in a move, as before.

## Open questions for the lead

None.

## Not verified

- Everything on Windows: junctions, other marks, shortcuts, and a source that is open in another program
- A real FAT or exFAT card, a real OneDrive folder, and a network drive
- How long the second read takes on a slow card
- On a real card, that the original goes as soon as both handles are closed

## Part b at this base

| Part | State |
|---|---|
| F-117, long and odd paths | Largely done by LONG-PATHS: `systemPath()` in `src/core/system_path.hpp`, used for reading, listing and copying, with tests. The commands that change a file refuse a path of 260 characters or more with a reason, and go on doing so in 1.0 (lead's decision, January 1, 2027) |
| F-125, delete planning | Open. The loop in `planDeletion` that looks for duplicates compares every item with every other and doesn't ask whether it was cancelled. The loops around it do |
| F-127, settings import | Open. `importSettings` takes over every key of the file except `schema`. There is no allow-list |
