# Review of the joining work of batch 26

**The fixes up to `ae5d83d2` are confirmed, on condition of their runs: see "Second look" at the end.** What stands before that is about `536ea72e`.

**No run shows yet that this head compiles.** The logs of both runs were still empty when this was written. This review was done by reading only.

- **Verdict: APPROVED, on condition of the rows under "What the lead checks".** Nothing blocking was found.
- **Reviewed:** `lead/integrate-26` at `536ea72e4f82fd0d282c19ed5604fbc059de76f4` (pull request 198), on `lead/integrate-25` at `0c2497aa`.
- **Also reviewed:** `0c2497aa..1ea9efbf` on the base, which is `9274a7a4` (more time for the grid's tests) and `1ea9efbf` (a larger stack for copying).
- **Scope:** what the join itself made. The four packets have reviews of their own.
  - the conflict resolutions in `b8243a07` (D3) and `38c5307f` (cloud files), read with `--remerge-diff`, and `71ff55be` (ICO), which had none
  - the commits `ed8c4010`, `cc1b4193` and `536ea72e`
  - places where two packets, or a packet and batches 22 to 25, meet without a conflict
- **Reviewer:** a fresh session that wrote none of it.

**This isn't the head that will be merged.** `1ea9efbf` isn't in `536ea72e`, and `lead/integrate-25` has gone on to `8a2e2973`, which only gives one test more time. `git merge-tree` joins them without a conflict. The base has to be merged in before the gate.

## Findings

None of these blocks. The first two are small and should be fixed before the gate.

### 1. Important: a compared photo can be downloaded again without a new press

`src/app/compare_controller.cpp:469-478`. `m_asked` holds the photos that a person has put into a pane. A photo leaves it when it is shown, and when its download fails. It stays in it in two other cases:

- it was downloaded, and the decoder still says that it is only online (`job.fetched`, line 471)
- it was downloaded, and couldn't be decoded (`failed()`, line 543)

If the file then changes on disk, `folderChanged()` asks for it again with a new job, whose `fetched` is false. The name is still in `m_asked`, so the photo is downloaded although nobody asked. An example: a damaged photo is compared, and the sync program later frees its space while the comparison is open. With a program that gives the file a new version each time and leaves its mark, this could repeat.

It is rare and ends with the comparison. But the join's own rule is that a pane only offers what it reads again by itself, and the photo view does that (`offerContent()` clears the wish).

Possible fix: `m_asked.remove(fs_watch::key(job.path))` once the download has ended, whatever its result.

### 2. Important: on a drive that doesn't answer, a double press closes a window that shows nothing

`ui/SavingMarks.qml:26`. In a window that shows nothing, closing again counts only after one second, so that a key that is held or pressed twice closes nothing (line 33). `mayClose()` runs before that, and lets the second press through at once when the dialog is open and `viewer.culling.stalled` is true. If the drive was already known to be stuck at the first press, the second one closes the window, however soon it comes. The marks may then be lost before anybody has read the warning.

`closingUnseenWaitsForTheMarks` doesn't see it, because its drive is slow but not `stalled`.

Possible fix: in line 26, `stalled` counts only when `askedUnseen` is 0 or at least 1,000 ms ago. Leaving it out altogether while `askedUnseen` is set would be wrong: that value stays when the card is back, and closing again would then do nothing on a stuck drive.

### 3. Minor: the same second is missing for the other questions

`ui/UnseenClosing.qml:50` and `:54`. For a rename, a new folder or a paste that is being checked, and for a message that is still to be read, the second press counts at once. No file is lost, but a message can go unread.

### 4. Minor: for a moment after a download, a mark goes to the photo before it

`src/app/viewer_controller.cpp:654` and `:1433`, `ui/Main.qml:119`. When the download ends, the cover goes and `shown()` returns to the picture on screen. That is still the previous photo until the new one is decoded. What is marked is what is visible, as with every photo that loads, so the rule holds. But the person has looked at the new photo's name for seconds, and a mark pressed in that moment lands on the other one. With a large photo the moment is longer.

Possible fix: keep the cover, and `path` for the marks, until the decode has ended.

### 5. Minor: Escape in the address field of the tree doesn't stop a download

`ui/FolderTree.qml:585`. The field for the filter in the grid does, since `536ea72e`, and the box says "Press Esc to stop". In the address field the first press only leaves the field. The second one stops the download.

### 6. Minor: one stuck download holds up the other panes

`src/app/compare_controller.cpp:481`. Panes download one photo at a time, and the viewer sets no limit to how long that may take. Windows may end it with a timeout of its own. Until then the other panes wait. Ending the comparison or choosing another photo for that pane ends it.

### 7. Minor: two rare cases in which a photo is offered instead of downloaded

- Another program renames a photo while a pane downloads it: `m_asked` has the old name. The handoff names this for the photo view only.
- `ui/Main.qml:266`: if the picked photo is open by the time `previewDebounce` ends, the function returns and sends no `download-photo`.

F5, or the button in the pane, helps in both.

### 8. Minor: what `aReadyDecoderTakesTheWord` leaves open

It shows that a ready decoder accepts a request that starts with `--opened`. It doesn't show that the version in it is used, because its file isn't online. By reading, it is (`src/worker/main.cpp:531`).

## The questions of the review

**Downloads.** Only a person's act starts one in the photo view: opening, a step, a pick, Back and Forward, "Try again", F5. What the app opens by itself, a new name, and a change on disk start none. Each one ends: when it is done, with a reason, with Escape or "Stop", and when another photo is opened. One that the system never answers waits for the person. In a comparison, findings 1 and 6 are the exceptions. Reading ahead, thumbnails, metadata, ratings and sidecars ask first whether the content is here, and the ready decoder gets the same word as the others. One exception is in the handoff: writing a mark into a sidecar that is only online downloads it.

**File commands.** Every check of the cloud packet is still in the joined code, compared line by line. The one before the Recycle Bin is used with and without the journal, for a file and for what is in a folder. What looks at files again after a restart (the journal) reads nothing that is only online. Copying, moving to another drive and exporting read the source and so download it, as in the packet: the person asked for that. They have no check of their own.

**Marks.** While a photo is downloaded, the photo before it is covered wherever `shown()` names the new one. When the cursor of the grid is on another photo, the keys belong to the grid and mark that one. The exception is at most the 120 ms before the preview follows. No mark goes to a photo that is held back, by key or by button.

**Closing.** Each way through `onClosing` was followed: nothing open, files being copied or moved, a rename or a new folder, marks that are saved, that fail and that hang, and something still to be read. None hangs, and none closes without a word while something is unsaved. What closes too easily is in findings 2 and 3. As before the join, a list of files that had a problem isn't mentioned again if it was open already when the graphics card was lost.

**After the graphics card was lost.** The photo view, the panes and the window of a detached preview all use the same canvas and the same watch, so each comes back in the same way. The keyboard returns to where it was. That is from reading. How the notice and the download's box look in a detached window wasn't seen.

**Compiling.** No error was found by reading, in the Windows-only parts either: `link_policy.hpp`, `file_operations.cpp`, `read_target.hpp`, `sidecar_service.cpp`, `metadata_keys.cpp`, the worker and the lists of sources. Only a build can show it.

**Text.** The catalog `glancelot_en_XA.ts` has 1,827 texts, none twice, and every marked text of `ui` and `src` is in it. The new sentences are plain and say what helps.

**The tests.** The eleven functions test what they say. The only sleeps are in a hook on a thread of its own and in the test's own worker, and no deadline is under 10 s.

## The larger stack (`1ea9efbf`)

Right, and enough by reading. The size is set before either pool starts a thread, and the limit of 100 folders stays. At the old limit of 1 MB, 100 folders need more than 10 KB each. Now there are about 80 KB for each, as on Linux.

Nothing else in `src/app` or `src/core` goes into folders by calling itself on a small stack. `processItem` and `collectStats` are the two that do, and they run in the two pools that got the larger stack. The sweep for leftovers looks at one folder only, and the look into a folder before it is deleted keeps its own list instead of calling itself. `targetPresence` goes up through parents that are missing, on the copying thread.

## What the lead checks

1. **The base is merged in**, and the head compiles on Linux and on Windows.
2. **The whole Linux suite**, above all `batch26_join`, `cloud_files`, `cloud_files_ui`, `render_reuse`, `render_reuse_app`, `view_quality`, `compare_panes` and its UI tests, the culling tests, `recovery_ux`, `command_routing`, `persisted_format`, `path_writes`, `folder_grid` and `input_ui`.
3. **`diagnostics`**, because `src/worker` changed: the decoder has to stay small.
4. **On Windows**, `cloud_files` with `aFreedFileIsAnotherVersion` and its line "ALLOCATED", the tests of copying with folders 100 deep, and the full gate.
5. **The run with the faults.** All thirteen are in one build, so a red test alone proves little: it can fail for another fault, or because of the test before it. Compare the line that failed.

| Fault | Test | Where it has to fail |
|---|---|---|
| `onlyOnline()` doesn't ask who wanted the photo | `aPaneDownloadsWhatThePersonPutThere` | line 187, never offered |
| Back and Forward are no wish | `backAndForwardDownload` | line 95 |
| `shown()` without the download | `aMarkDuringADownloadIsForThatPhoto` | line 175 |
| "Try again" is no wish | `tryingAgainDownloads`, both rows | line 114 |
| The wish is turned round for a new name | `aNewNameIsNoWish` | "offered" at 154, "on its way" at 153 |
| The ready decoder doesn't know `--opened` | `aReadyDecoderTakesTheWord` | line 201 |
| Enter doesn't try the photo again | `aComparedPhotoIsLeftOut` | line 218 |
| The bar's buttons don't ask `heldBack` | `nobodyMarksAPhotoThatIsHeldBack` | line 238 or 239, in the second round (the button) |
| A pick isn't remembered | `aPickWhileAFolderIsWaitedForDownloads` | line 140 |
| Escape in the tree doesn't stop it | `escapeInTheTreeStopsTheDownload` | line 166 |
| Closing says nothing about the marks | `closingUnseenWaitsForTheMarks`, all rows | line 268 |
| The box ignores the culling bar | `nothingLiesOverTheDownload` (`cloud_files_ui`) | "cullingBar lies over it", in the photo view |
| `nearest` isn't read | `thePreferencesAreRead` (`persisted_format`) | line 85 |

The lines are those of `tests/batch26_join_tests.cpp` at `536ea72e`, where no other file is named.

## Not verified

- Everything that only a run can show. Nothing was built or run for this review.
- A real sync program, a real loss of the graphics card, and a screen reader.
- How anything looks: no picture of the window was seen.

## Second look: the fixes at `ae5d83d2`

**APPROVED, on condition of the runs named below.** Nothing blocking was found. Nothing shows yet that this head compiles: the logs of both new runs were empty when this was written.

- **Reviewed:** `git diff 536ea72e ae5d83d2`, by the same reviewer, by reading only.
- **Left out:** what came with `fc7753f8`, the merge of `lead/integrate-25`. It had no conflict and brought `1ea9efbf`, reviewed above, and longer limits for two tests.

### The findings

| Finding | Result |
|---|---|
| 1. A compared photo is downloaded again | Fixed. `fetchEnded()` takes the photo out of `m_asked` whatever came of the download. No wish gets lost by it: the job goes on by itself and reads the photo that has come in |
| 2. A double press on a drive that doesn't answer | Fixed. `stalled` counts when the warning was never said in a window that shows nothing, or was said at least a second ago. So closing again also works once the card is back |
| 3. The same second for the other questions | Fixed, in `onClosing`. That is the right place: `TransferFlow.mayClose()` runs first, and lets the second press through by itself when its question is open or a rename has failed |

Notes 4 to 8 are left for 1.1, and so are the two points that the author found. That is fine.

### Can a window that shows nothing now stay open for ever?

No.

- **Presses in quick succession.** `saidAt` is set when something is said for the first time, and not by a press. So a press within the second doesn't make it longer, and the first press after it gets through.
- **A question that comes again.** `saidAt` starts anew only when `asked`, `toRead` or `marksProblem` changes, which means that there is something else to read. That can happen one after the other: a rename is waited for, it fails, the marks are being written, one couldn't be saved. Each step takes one second and one press at most, and none of them starts again by itself.
- **The window closes by itself.** `TransferFlow` sets `closePhase` back before it closes the window, and that takes back `asked` at once. So its own closing isn't refused. A mark that was lost less than a second ago does refuse it. That is right, because the message has just come, and the next press counts.
- **A clock that is set back or forward** can end the second early, or make it last a moment longer, but never hold the window.
- **A key that is held** closes nothing for a second. Held longer, it closes the window, if the system repeats the key. Marks had that before this fix too. Minor: the comments in `UnseenClosing.qml` and `SavingMarks.qml` promise more than that.

### Does a window that shows everything close as before?

Yes. `tooSoon()` is only asked when the window is blind, and the rest of the line is unchanged. `askedUnseen` is 0 there, so a drive that doesn't answer lets the window close at once, as before. One case is new, and meant: the card comes back within a second of the warning. The dialog can be seen then, and "Close anyway" works at once.

### The tests

- **`closingWhileFilesAreMoved`** still proves what it was for. The first message and the warning are compared as before, and so are the files. For the row "to the trash, which refuses", `problem` is read before the first new press, and the test fails if it stays empty or if the window closes by itself before. What it no longer shows is that one press is enough. That isn't true any more within the second, and `closingUnseenCanBeReadFirst` has both sides of it.
- **`closingUnseenCanBeReadFirst`** presses again and again, in short steps, until the window is gone. So it would also see a second that each press makes longer.
- **The three faults** are each aimed at the changed line. With them the new function for finding 1, all five rows of `closingUnseenCanBeReadFirst`, and three rows of `closingUnseenWaitsForTheMarks` have to fail ("they fail" and the two with "no answer").
- No fixed sleep and no deadline under 10 s was added. No compile error was found by reading.

### What the lead checks for this head

1. **The plain run:** `batch26_join` is green with all its rows, within its limit of 240 s.
2. **The run with the faults:** exactly the rows above are red, each at its second press or, for finding 1, where the photo should be offered.
3. **The whole suite** on this head, above all `render_reuse_app`, `culling_ui` (`aDriveThatDoesntAnswerLetsTheWindowClose`), `b1_followup_ui`, `operation_journal_ui` and `compare_panes_ui`.
4. What is listed above for Windows and for the thirteen faults.
