# FILE-SAFETY-02 handoff, part a: links in copied folders, and sources compared at the end

- **Branch:** `claude/file-safety-02`, PR [dvortsis/glancelot#155](https://github.com/dvortsis/glancelot/pull/155) (draft), against `lead/integrate-19`
- **Exact base:** `a38fd11a52b24b78d94f6531a0075d61f3372e5c` (`lead/integrate-19`)
- **Code tip:** `d1461ff1052673fc284ecaccec47575efd173f78`. Later commits change only this document unless they say otherwise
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

- Copying a folder that holds a link to another folder copies everything else and lists the link: "It's a link to a folder, so it was left where it was." The link counts as one item that wasn't copied, and the folder itself as copied. A move already does this. What the link leads to isn't counted as work.
- A link that was picked itself is treated as before. A link behind it isn't followed.
- Folders and files that OneDrive or another cloud service keeps are no links. They are copied as before.
- A copy compares its source at the end. If the source changed, the item is listed as changed and the destination has no copy of it. With Overwrite, the old file in the destination stays.
- A move from a drive without a change time, such as most memory cards, reads the original once more before it goes, and with Overwrite also before the old file in the destination is replaced. The status says "Checking ..." meanwhile. It can be paused and cancelled.

## How it works

- `link_policy.hpp`: `tagLeadsElsewhere` and `leadsElsewhere`, moved from `file_operations.cpp`, decide for deletes, copies and moves what a link is. The mark of a cloud folder doesn't count.
- `conditionAfterReading` asks the open handle for size, times and change time after the last read, before the copy is saved or named. If only the change time moved, or a program has the file open for writing, the contents are compared with the unfinished copy.
- `removeIfUnchanged` can compare the contents too. On Windows it reads through the handle that removes the original and lets nobody write meanwhile.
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
tests/file_safety_02_tests.cpp
tests/operation_journal_service_tests.cpp
```

All of them are granted by the row or by the lead's brief (`copy_safety.hpp`, and in `copy_move_service.cpp` more than the classification). In `CMakeLists.txt` it is one include line, in the queue only this row's state, branch and pr. `ui/`, the journal's sources and the translations are untouched.

## Tests

| Test | What it covers |
|---|---|
| `whichMarksAreLinks` | Ten Windows marks: three links, seven others, OneDrive's among them |
| `aCopyLeavesALinkInAFolder` | In a folder, deeper, and on Windows one whose target is gone: the message, the counts, the copied files, and the linked folder's file unchanged |
| `aLinkThatWasPicked` | As before, and a link behind it isn't followed |
| `aLinkToAFileIsStillCopiedAsAFile` | As before |
| `otherMarkedFolders` (Windows) | Another kind of link is left alone; a mark that is no link isn't called one |
| `aCopyComparesItsSourceAtTheEnd` | New copy, Overwrite and in a folder; changes that matter, and changes that don't (attributes, and outside Windows a new name, a removal, a replacement). An unchanged source is read once |
| `aSourceThatIsOpenForWriting` | Copy and move, also with Overwrite, while another program has the source open |
| `aCopyWhoseSourceCannotBeLookedAtAgain` | "Unreadable", not "Changed", and no copy |
| `aMoveWithoutAChangeTime` | Four moments, each as a new copy and with Overwrite, and what the destination holds afterwards |
| `aMoveWithAChangeTimeReadsOnce` | No second read where none is needed |
| `theComparisonDoesNotEnd` | Unreadable and cancelled, copy and move |
| `operation_journal_service`: `aCopyWhoseSourceChangedIsRecordedSo` | The journal's outcome |
| `asset_group`: `aLinkBackUpTheSourceIsNotFollowed`, `aDanglingLinkIsReported` | Changed expectations: the link is named, and the folder around it is no longer incomplete |

A drive without a change time is a test hook (`noChangeTimeHookForTesting`). No test uses a real card.

**Runs.** Output follows when they have ended.

- Linux, targeted, on the code tip: queued
- Linux, with deliberate faults, one for each new or changed assertion that Linux can show: queued
- Windows, targeted and with the faults: planned, to be started by the lead

## Decisions taken

- **The link's message has its own words for a copy** and the same code, `LinkKept`, so it counts and shows as in a move. The alternative was the move's sentence, which says "moved".
- **If only the change time moved, the contents decide.** Setting an attribute or fetching a file from the cloud moves that time too. Refusing those copies would be wrong; ignoring the time would be unsafe. It costs a second read, in this case only.
- **Without a change time, the contents are compared and the original goes.** Always keeping the original would make a move from a card useless.
- **An unknown file system counts as one without a change time.** A second read is the cheaper mistake.
- **With Overwrite, a move from such a drive compares twice:** before the old file is replaced, and before the original goes. That is a third read, for these moves only.
- **A link to a file in a folder is still copied as the file it leads to**, in a copy and in a move, as before.

## Open questions for the lead

1. `ui/TransferFlow.qml` isn't granted. For a copy, "so it was left where it was" and "It changed after you confirmed, so it was left in place" fit less well than for a move. Proposed for a copy: "It's a link to a folder, so it wasn't copied." and "It changed while it was being copied, so it wasn't copied. Try again."

## Not verified

- Everything on Windows: junctions, other marks, shortcuts, and a source that is open in another program
- A real FAT or exFAT card, a real OneDrive folder, and a network drive
- How long the second read takes on a slow card

## Part b at this base

| Part | State |
|---|---|
| F-117, long and odd paths | Largely done by LONG-PATHS: `systemPath()` in `src/core/system_path.hpp`, used for reading, listing and copying, with tests. The commands that change a file refuse a path of 260 characters or more with a reason, so "a 300-character path goes to the trash" in the row's acceptance isn't met, and is a question for the lead |
| F-125, delete planning | Open. The loop in `planDeletion` that looks for duplicates compares every item with every other and doesn't ask whether it was cancelled. The loops around it do |
| F-127, settings import | Open. `importSettings` takes over every key of the file except `schema`. There is no allow-list |
