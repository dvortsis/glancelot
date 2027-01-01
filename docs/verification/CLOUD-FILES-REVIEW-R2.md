# CLOUD-FILES review, second round: PR 166

**Now: APPROVED by reading, at `730c8170`, on the condition of the runs named in "Confirmation of the fixes" at the end.** What follows up to there is the review of `aa72d91c`.

**Verdict on `aa72d91c`: CHANGES REQUIRED.** Two points block: a new test that can't pass, and the new Stop box, which the old status message covers in the Photo view. Notes 1 to 3 are small and should be fixed in the same round.

- **Reviewer:** a new fresh-context local Opus subagent. I implemented none of this packet and didn't write the first review.
- **Reviewed:** `git diff 335a3837cdcaf40d280109cd5e4c3fec378b1812 aa72d91c2544f0d76921006f0b69d60e3fddc8be` closely (code `542f0450ce116ad2ec83e85b644ad8fc91625156`), and the rest of the packet from `7bf51f3e1c87f1949477334fb7d0fccbc740f58a` where the changes touch it.
- **Method:** reading only. Nothing was compiled or run, by me or by the author.
- **Not up for review (lead):** nothing is downloaded without a person's wish; online-only files and folders that hold one are refused for delete in 1.0; whoever lands later takes the next protocol number.

## Blocking

### 1. `whatWasOpenedCountsAsHere` can't pass, on either system

`tests/cloud_files_tests.cpp`. The commit `542f0450` made `readMetadata()` forget a file that has no mark (`metadata_parser.cpp`, `if (!online) OpenedOnline::forget(filePath)`). In this test the mark is a file in the control folder that only the scripted worker knows. For `isOnlineOnly()` the photo is always here: on Linux by definition, on Windows because no attribute is set.

1. The first viewer opens `p1`, the worker says `kept`, and the file is remembered.
2. The photo shows. `apply()` calls `loadMetadata()`, and that read forgets the file. The read isn't cancelled when the viewer goes.
3. The second viewer opens `p2` and then previews `p1`. The request has no `--opened`, the worker refuses, and `VERIFY_SHOWS(later, place, 1)` waits in vain.

It could pass only if the details were read later than all of that. With real marks the app is right, so this is the test's fault. `aMarkThatStaysDoesNotKeepAPhotoAway` covers the same with a real mark, but only on Windows.

**Fix:** let a test say what `contentOf()` answers, on both systems. `entryHookForTesting` could return a `Content` in place of a `bool`, and be asked outside the Windows block too.

### 2. In the Photo view, the status message covers the new box and part of Stop

`ui/Main.qml`. `previewProgress` is now visible in the Photo view while a photo is downloaded. So is `statusToast`: outside the Grid and Both views it shows whenever `viewer.loading` is true, and `onCanvas` isn't asked in that branch. Both

- are centred on `workspace._clear`, `gapLg` above its lower edge,
- have an opaque background and the same text, `viewer.status`.

`statusToast` is a later child of the window with `z` 0; the box is inside `previewVisuals` with `z` -4. So the message is drawn over the box. By the sizes in the code, at normal text size, it covers the lower 33 of the box's 52 pixels and about 20 of the button's 51 pixels in width. The person sees the sentence twice, one over the other, and a button that is cut off. The same happens in full screen and with the bars hidden. A screen reader has two alerts with the same text.

`aButtonStopsTheDownload` doesn't see it: `isVisible()` stays true, and a plain `Rectangle` lets the click through.

**Fix:** no `statusToast` while the box shows the download in the same window. The row "photo view" should check that the toast is hidden then. Without the toast, the box is the only place with the whole sentence when the bars are hidden. So its text should wrap in a narrow window, as the toast's does, rather than lose its middle (note 5).

## Not blocking

1. **Stop does nothing when the preview has its own window and the main window shows the grid (please fix in this round).** The box shows there, because `paneAvailable("preview")` is true for a detached preview. `stopDownload()` returns at once for `gridMode`, so neither the button nor Esc stops the download, although the text says so. To get there: Next in the preview's window, or G during a download. `gridMode && !isDetached("preview")` is enough.
2. **What is remembered can download again without a wish (please name it in this round, better: close it).** The handoff names one way: the mark goes and comes back before the details were read. There is a second one. A program that always leaves its mark, which is the case this memory is for, can free the file later. Size and time stay the same, so a tile, the look-ahead, the details or a restored tab read it and fetch it again.
   - It is limited to versions that the person opened since the app started.
   - It also affects a wish. The decode downloads, so there is no progress, no Stop and no cause. Without a connection the message can be "damaged or incomplete", and F5 takes the same way again.
   - **Small way around it:** remember the allocated size of the file too (`FILE_STANDARD_INFO::AllocationSize`, read by handle as the probe does). Freed content takes no space on the drive, so the version no longer matches and the photo is asked for again. It belongs in `contentVersion()` only, not in `Revision`, whose comparison drives the watcher. Unverified with a real sync program; a program that never stores what it hands over isn't covered.
   - In addition, F5 and a failed decode could forget the file, so that the next try is a download with all its messages.
   - **Not** `FILE_FLAG_OPEN_NO_RECALL`: I found no promise by Microsoft for cloud files, and one project that measured it reports that the read still fetched the file.
   - For OneDrive this matters only if its mark is still there right after the last read. The runbook can show it: after step 4, free up `photo-03.jpg` again in Explorer, step to the photo beside it, go back to the grid and wait. It must keep its cloud.
3. **`--clean` follows a link in the test's own folder (please fix in this round).** A run's folder is checked for a reparse point, but `Photos` and `Album` in it aren't, and the check before each `DeleteFileW` compares only names. A junction there would have the files at its target deleted. Nothing makes one, but AGENTS.md asks for that check. It has to ask for the link bit of the tag, because a sync root and its folders are marked themselves.
4. **Litter.** A run that is broken off between making its folder and the file `in-use` leaves an empty folder that no later run removes. The same goes for the last step of `--clean`. Harmless.
5. **Narrow and large text.** In a preview of 240 pixels the sentence has about 110 pixels at normal size and 90 at 200 percent. It loses its middle, which is the numbers. Stop stays whole. While the grid shows nothing selected, the status bar has the sentence too.
6. **Right to left.** The row in the box is placed by `x`, which isn't mirrored, while its contents are. The button then has the wide margin and the spinner the 4 pixels.
7. **Other notices.** The progress of a copy and the notice after a delete sit in the same place, above the box. While they show, Esc is the way to stop.
8. **`docs/contracts/META-ROLES.md`, point 7,** still names `RECALL_ON_OPEN`.

## The lead's questions

| Question | Answer |
| --- | --- |
| 1. Opened files | See note 2. Replaced file: another size or time, so it is asked for. Same path in another window: one memory for the process, which is right. Another spelling or a moved file: asked for again. Memory: at most 4,096 entries, then it starts empty; a few megabytes at most. Each access is under a lock and touches no file. Forgotten: when the details are read and the mark has gone, when the list is full, at the end |
| 2. The tests' sync folder | Only folders in the marked home, only with a free `in-use`, only a root with the test's own identity. Another identity or an unknown owner is left alone; a root that is in no sync root any more is an own leftover. Two runs side by side: each holds its own file from its making on, and the handle isn't inherited by the provider. A crash before the marker, before `Photos`, before or after the registration, or after unregistering is cleared by the next run. Exceptions: notes 3 and 4 |
| 3. The reason that survives | Until the photo shows, F5, a click or Enter on it, or any open that isn't the watcher's own. A file that has arrived is decoded and shown, so a true state isn't hidden. If it is damaged, that message shows |
| 4. Stop button | Only during a download, so local photos don't flicker. In the Both view it is over the preview's own cover. 44 pixels high, its name is "Stop the download", and it leaves the focus alone. Photo view and full screen: blocking point 2. Detached preview: note 1 |
| 5. Delete when Windows can't tell | Needs a folder whose entries can't be read. Local drives, FAT cards and shares answer the same call as for listing. A file that is open elsewhere answers too. One that has gone is reported as missing |
| 6. "Recall on open" no longer asked for | Files that exist only in a listing, as in folders of ProjFS. As documented, files of the Cloud Files API have "recall on data access". For ordinary files, asking for that bit would have been wrong more often |
| 7. Tests | See below |

## Compile errors

None found for GCC or MSVC. I checked with care: the attribute names in the SDK's `winnt.h`, the calls and structures of `cfapi.h`, `NtSetEaFile` and its structure, the hook's assignment from a lambda, the overloads of `SyncedFolder` and `clean()` with a braced list, and the includes and libraries for `SHGetKnownFolderPath`. No use of `--fetched` or `Request::fetched` is left.

## Tests

- No fixed waits and no deadline under 10 seconds.
- `aLateChangeKeepsTheReason` fails without the change, because the general offer doesn't have the words. `aFileThatCannotBeCheckedStays`, `aBrokenOffRunIsClearedByTheNext` and `aMarkThatStaysDoesNotKeepAPhotoAway` can fail for what they name.
- `extendedAttributesDoNotMeanOnline` shows something only if Windows reports the bit in a listing. `onlyRecallMarksMeanOnline` has the rule itself.
- `aFolderIsCheckedInSightOfThePerson`: the first review's blocking point is fixed. So is its second one, the fixed place for the sync folder.

## Unverified

- Everything that needs a compiler, a run or a screen. The overlap in point 2 is worked out from positions, sizes and order in the file.
- Whether the mark of a real OneDrive file is gone right after the last read, and what other programs do with size, time and allocated size when they free a file.
- What `CfGetSyncRootInfoByPath` answers for a folder outside any sync root, and whether the test machine lets a test register one.

## Confirmation of the fixes

**APPROVED by reading.** Nothing blocks. The approval depends on the runs below, which weren't in when this was written.

- **Reviewed:** `git diff aa72d91c2544f0d76921006f0b69d60e3fddc8be 730c8170e720ed457c02935945a423bb82aa8cc9`, code tip `ede359bf54c975b96c02bee36289f384e427c351`. Same reviewer as above. The fixes are more than mechanical, and the lead asked me to confirm them.
- **Method:** reading only. According to the lead, `ede359bf` compiles on Linux with all targets (`cloud-ede359bf-compile.log`); I haven't seen that log. The Windows-only lines are not compiled.

| Point | Result |
| --- | --- |
| Blocking 1, `whatWasOpenedCountsAsHere` | **Fixed.** `contentHookForTesting` makes `p1` online for the app itself, so the details read no longer forgets it. The test can pass now. It fails if the request lacks `--opened`, if the file isn't remembered, or if a file without its mark isn't forgotten (its new last lines) |
| Blocking 2, the status over the box | **Fixed.** `statusToast` is hidden while `downloadRect` is set, in both branches of its condition. An error of the renderer still shows, above the box |
| Order at the bottom | From below: progress of a copy, download, notice. I went through a copy with and without an overlap in width, and a copy that is taller or shorter than the box: the notice is above both each time. The positions depend on each other in one direction only, so I see no binding loop. All of them use the window's coordinates. With a detached preview `downloadRect` is null, and nothing moves in the main window |
| Animation controls and navigator | **Right to hide.** The controls are closed anyway when another photo opens. The navigator showed the photo before it. Both come back by their own conditions |
| Narrow, large text, right to left | The sentence wraps, and the button goes below it. The wide margin is on the side of the spinner in both directions |
| Stop with a detached preview beside the grid | **Fixed** for the button and Esc, which use the same function |
| Allocated size | **Right place:** in `contentVersion()` only; the watcher's comparison is untouched. It opens the file for attributes and fetches nothing. If it can't be told, the version is empty, and the file counts as online. Ordinary local files don't pay for it |
| `--clean` | **Fixed.** It asks for the link bit, so the test's own sync root isn't taken for a link. The home, `Photos`, `Album` and each entry are checked, and a mark that can't be read counts as a link. An empty `run-...` goes, and the loop that makes `in-use` copes with another run that clears it meanwhile. `clearingFollowsNoLink` would lose its file without the check, and that file is in a `QTemporaryDir` |
| `META-ROLES.md`, runbook | Right. Step 4 of the runbook tests exactly the look-ahead at a freed photo |

**The new tests.** `coverOf()` follows Qt's drawing order, so it would have shown the old fault, and `nothingLiesOverTheDownload` can fail for each thing that it names. No fixed waits and no short deadlines.

**Not blocking**

1. `aFreedFileIsAnotherVersion` skips if the sync program can't open the file alone. A decoder or a read of details that is just ending can cause that, and then the question stays open. Trying "free" again until it works, with the usual deadline, would avoid a chance result on the one machine that can answer.
2. In a window that is too low for the progress of a copy and the box together, they still overlap, and the copy's progress is in front. Esc works.
3. The handoff says under "State" that nothing has been compiled.

**What the approval depends on**

- **Linux:** `cloud-ede359bf.log`, above all `cloud_files` with `whatWasOpenedCountsAsHere` and `aLateChangeKeepsTheReason`; `cloud_files_ui` with `aButtonStopsTheDownload` (three rows) and `nothingLiesOverTheDownload`; and the other programs that load `Main.qml` or show notices, among them `failed_open_ui`, `command_routing`, and those for delete, copy and detached windows. Then `cloud-ede359bf-faults.log`: every fault red for its own check, both controls green.
- **Only Windows can show:**
  - that the Windows-only code compiles: `contentVersion()`, the test's sync program, and the Windows part of both tests;
  - `aFreedFileIsAnotherVersion`, with its line `ALLOCATED`. If "downloaded" and "freed up" are equal, the lead's rule in the handoff applies. **A SKIP is no answer;**
  - `clearingFollowsNoLink`, `aBrokenOffRunIsClearedByTheNext`, `aMarkThatStaysDoesNotKeepAPhotoAway`, `aFileThatCannotBeCheckedStays`;
  - whether a sync root can be registered at all. Look for SKIP lines.
- **Only the real OneDrive can show:** whether its mark goes with the last read, and whether the room on the drive is settled by then (runbook, steps 3 and 4).
