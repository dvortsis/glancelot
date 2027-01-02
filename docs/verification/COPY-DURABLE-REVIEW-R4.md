# COPY-DURABLE review, round 4

**Verdict: APPROVED, by reading only.** Nothing in this round blocks. Whether the tests pass, on Linux and on Windows, is still open; the list at the end says what the test machines have to confirm. One finding was sent to the lead.

| | |
| --- | --- |
| PR, branch | 126, `claude/copy-durable` |
| Reviewed | `git diff 846db7cb310b964b8e0de5a329d568b323fdd18e e95a04f3ffaa9c5b27fdb2ee812544fdb93b066f` |
| Earlier rounds | `COPY-DURABLE-REVIEW.md`, `-R2.md` and `-R3.md`; not repeated here |
| Reviewer | Fresh context, implemented nothing here, reviewed no earlier round |
| Built, run or measured by me | **Nothing** on a real program. I wrote my own model of the flush step in Python |
| Logs of the queued Linux runs | Both files were still empty when I finished, so they count neither for nor against |

## The claims of this round

| Claim | By reading |
| --- | --- |
| 1, `FlushStep` | Holds. My model gives the author's numbers. See "The flush step" |
| 2, files from 256 KB count | Holds. After a fast drive became slow, five files of 257 KB to 1 MB bring a step of 32 MB down to about 1 to 2.4 MB. Smaller ones don't, unless one takes half a second |
| 3, `CopyNotChecked` | Holds. It is sent only when the copy has its own name and the original was just seen. The line below the list ("still where they were") stays true for it |
| 4, `aSavedCopyInUseSaysSo` | By reading it reaches its case: the other handle opens after the rename and before the question. It has never been compiled |
| 5, New folder on a worker | Holds. I found no way to create a folder twice: a second request waits, and the worker checks the name again. Findings 2 to 5 are about what is shown |
| 6, the notice in the results | Holds. It is said once, in one of the two places, and the next transfer starts anew |
| 7, a move confirms the folder above | Holds for what the app offers, when the drive answers. On Windows there is nothing to ask (finding 6). See also the finding sent to the lead |

## The flush step

Calculated with my own model, not measured. 1 GB at 100 MB/s, written in pieces of 64 KB as the program does:

| Cost of any flush | Steps of 0.5 s | Steps of 0.1 s | Now | Against 0.5 s | Longest flush now |
| --- | --- | --- | --- | --- | --- |
| 2 ms | 99.3 | 98.1 | 98.5 MB/s | 99 % | 0.21 s |
| 20 ms | 93.3 | 79.6 | 89.2 MB/s | 96 % | 0.30 s |
| 50 ms | 84.7 | 49.6 | 80.7 MB/s | 95 % | 0.37 s |
| 100 ms | 73.5 | 9.1 | 72.9 MB/s | 99 % | 0.42 s |

- **The aim, at most 10 % slower than steps of 0.5 s, is met for one large file** at every rate from 2 to 3000 MB/s and every cost from 0 to 1 s that I tried. With many files of one size it is missed twice, by about 13 %: 25 MB files at 100 MB/s, and 3 MB files at 10 MB/s, both with 50 ms. With 0.1 s steps those were 41 % and 22 % slower.
- **Arithmetic.** No division by zero: the two sizes that are compared differ by more than a quarter, and at least a tenth of the time always counts as writing. No overflow: every result is limited to 1 to 32 MB before it becomes an integer. 20,000 random sequences, with zero and negative times, empty files and absurd sizes, left the step within its limits.
- **Clock and pauses.** The timer doesn't follow changes of the system's clock. A pause of 60 s in the middle, or a first flush that takes 4 s, makes the next steps small. They grow again within a few flushes; the pause costs up to 3 % of the speed over 1 GB.
- **A slow stick** (2 MB/s) has one flush of 1.0 s at the start, because the first whole step is doubled to compare. After that they take 0.5 s.
- **A sudden drop takes longer than the handoff says.** See finding 1 and the second decision.

## Findings, none blocking

### 1. Low: "about 4 to 6 seconds" is not the longest flush

`docs/handoff/COPY-DURABLE-HANDOFF.md`, the paragraph after the table of speeds

That holds for 60 to 3 MB/s. From 100 to 3 MB/s one flush takes 9.4 s where a flush costs 20 ms, and 10 to 11 s at 100 ms. The limit is a step of 32 MB, which takes 10.7 s at 3 MB/s, plus that cost. Steps of 0.5 s had the same limit; steps of 0.1 s took 2.7 s and 0.4 s in these two cases. **Fix:** the sentence.

### 2. Low: a failure can appear behind the next dialog

`ui/RenameFlow.qml:181`, `ui/Main.qml:2262`

**Scenario:** the person closes the dialog while "Trip" is being created and opens New folder again. The drive then reports an error for "Trip". The notice appears for 6 s under the dimmed background of the open dialog, and is easy to miss. **Fix:** hold the notice until the dialog closes, or show it in the dialog.

### 3. Low: the waiting state blinks

`ui/RenameFlow.qml`, `startFolder()`

When the earlier folder is done and the waiting one starts, `folderWaiting` becomes false before `folderRunningShown` becomes true. `folderBusy` is false in between, so `folderSlow` is cleared: the line disappears and Create looks available for 0.4 s, though it does nothing. **Fix:** change `folderWaiting` last.

### 4. Low: the new states aren't announced

`ui/RenameFlow.qml` (`newFolderProgress`, `newFolderError`), `ui/TransferFlow.qml` (`transferUnconfirmed`)

A screen reader isn't told that the folder is still being created, that it failed, or that copies couldn't be confirmed. **Fix:** `Accessible.announce` when the state appears, as the grid does for a slow sort (`ui/PhotoGrid.qml:566`), or the role `AlertMessage`, as the other notices have.

### 5. Low: words about a folder that failed

- The notice says it twice: "The folder “Trip” wasn't created. Failed to create folder: the drive reported an error."
- `src/app/mutation_service.cpp:594` ignores whether the folder could be removed again. If not, the person reads that it wasn't created, and the next try says that the name is taken. **Fix:** a sentence for a folder that is still there.
- In the first 0.4 s the button says "Cancel", but the folder is still created. That is hard to see in so short a time.

### 6. Low: the contract doesn't say that Windows has nothing to ask

`docs/contracts/OPERATION-JOURNAL.md`, point 9: "A move also confirms the destination folder's name, once per transfer". `syncFolder` does nothing on Windows. The sentence before it names that exception for a new folder; this one needs it too.

### 7. Low: closing the window while a folder is being created

`ui/TransferFlow.qml:209`, `src/app/mutation_service.cpp:158`

`working` doesn't include New folder, so the window closes without asking, and the end of the program then waits up to 5 s for the drive on the GUI thread. The wait has a limit and loses nothing. It is new for New folder.

### 8. Low: tests that are missing

By my model, each row of the two `FlushStep` tests passes, and each of the four changes in the prepared run makes at least one row fail. Not covered:

| Missing | How |
| --- | --- |
| "At most halves" for one uneven flush: without it, all ten rows still pass | One small file that takes 300 ms after a fast drive; the step is at least half |
| A second New folder while the first is still being created: "Waiting to create the folder…", and that it is then created once | A row in `aNewFolderIsCreatedOnAWorker` that closes, opens again and confirms before the first is done |

### 9. Notes

- The ceiling of one second (`1000 - fixed` in `FlushStep`) changed nothing in 533 combinations of rate and cost: a step doesn't grow any more once a flush took half a second, and that alone keeps it near a second. It can go, or stay as a safeguard; no test can show it.
- `onHeightChanged` in the line about unconfirmed copies puts the list back to its beginning whenever the window's width makes the line wrap differently.
- `CopyNotChecked` says "the copy is complete" also when another program changed the copy in that moment. "Check the copy before you delete anything" covers it.
- The tests don't depend on the machine's speed. The 600 ms in `theStepGoesOnFromFileToFile` is a lower limit that a slow machine only lengthens, and it carries its `sleep-ok` reason.

## The two decisions

**Should the plain notice stay until it is dismissed? Yes.** It asks the person to check copies before deleting originals, and it may come after a long transfer, when nobody is looking. Six seconds is also short for two sentences. About 15 lines and a test:

- `ui/DeleteFlow.qml`: `showNotice` takes a third argument that keeps the text. A close button (`UiButton`, icon only, reachable with Tab) shows while such a text is there. The notice still never takes the focus. When the timer of a later, short notice ends, the kept text comes back, so that "Moved 1 item to the Recycle Bin" doesn't erase it.
- `ui/Main.qml`: pass that argument for `transferFlow.unconfirmedText` only. The signal stays as it is, so refusals still go after 6 s.
- The notice and the progress of a transfer share the bottom centre, and the notice is on top. A notice that stays would cover Pause and Cancel of the next transfer, so it has to sit above `transferHud` while that is visible.
- `ui/DeleteFlow.qml` isn't among this packet's files, so it needs a grant.

**Is one flush of 4 to 6 s acceptable? Yes, and so is the rare one of up to about 11 s.** It happens once per slowdown.

- **Cancel** waits for it, then removes the unfinished copy. The original stays.
- **Closing** asks first. "Stop and close" says "Finishing the current step first." and closes by itself when the flush ends. After 5 s it says that the drive isn't answering and offers "Close anyway"; only then does the end of the program wait up to 5 s more. If the flush takes longer still, the thread is left behind, and the original stays as long as the copy isn't confirmed.
- **A cap is simple but costs too much.** 16 MB is one constant. It gives 60 MB/s instead of 73 at a cost of 100 ms, which misses the aim, and still allows 5.3 s at 3 MB/s. A lower limit in seconds isn't possible, because nobody knows beforehand that the drive is about to slow down.

## The prepared run with one change at a time

By reading, every change for this round (P1 to P8) makes its test fail, and the three `ok_` runs show that the same tests pass without a change. N20 and N21 still fit the changed `theStepGoesOnFromFileToFile`. Missing:

- The two changes that only Windows can show: the service doesn't send `CopyNotChecked`, and recovery takes a file in use for saved. The handoff lists both.
- The two rows of finding 8, once they exist.
- P6 replaces the whole worker path, so it doesn't show that the waiting line or the notice after closing is needed by itself. The assertions for both are there.

## What the test machines must confirm

1. **Linux at the head:** the thirteen programs that are queued, not as root, and the prepared run.
2. **Windows at the head that is merged:** build and run the same programs. Rounds 2 to 4 have never been compiled with MSVC. New in this round: `aWholeCopyThatCannotBeChecked`, `aSavedCopyInUseSaysSo`, `aMoveSavesTheNameOfItsFolder`, `aNewFolderIsCreatedOnAWorker`, `whatCannotBeConfirmedIsSaidInTheResults`, `aMoveIsOnTheDiskBeforeItsSourceGoes`, and the two changes above.
3. **Speed:** one file of 1 GB, and many of 3 and 25 MB, to an SSD, a hard disk, a USB stick and a network drive, against `5511fe1c`. The step rests on a model until then.
4. **On a screen and with a screen reader:** the new texts, the waiting state, and the results at 540x360.
5. Still open from round 3: points 4 and 6 of its list.

## Merging

The PR's base is `claude/b2-slim-b2`. Against `main` the head conflicts in `docs/WORK-QUEUE.yaml` only. So the head changes before it reaches `main` and needs a new `fresh-review` status then. A resolution in the queue row alone needs no new review of the code.
