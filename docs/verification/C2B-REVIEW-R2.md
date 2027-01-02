# C2B review, round 2: what the fixes changed

**No build yet.** When this was written, no log showed that this head compiles. The runs of `c708df68` were queued and their logs were empty. The verdict comes from reading alone.

- **Verdict: CHANGES REQUIRED.** One blocking finding, about which sidecars go. The choice of the photos themselves is right, and the three findings of the first round are fixed.
- Pull request: 186, branch `claude/c2b`
- Reviewed: `git diff 618ccfce786d5c4615694f37a0b900736eca090a b73e6b36736198667cdbe1444ce43b015bfc986c`. Only the handoff changed after `c708df68`, so runs of `c708df68` count for this head.
- Reviewer: fresh context, no part in the packet or in the first review. Line numbers are those of `b73e6b36`.

## Blocking

### 1. A sidecar can go although the file that it belongs to stays

The contract says that a sidecar stays when something else may need it, and the question says "Each .xmp file goes with its photo, unless another photo needs it too." The code doesn't keep that in every case, because it works out what stays from file types and reasons, not from the final list.

**The case to reproduce:** `live.heic`, `live.mov` and `live.mov.xmp` in one folder. Some programs name a video's sidecar like that. Only `live.heic` is asked for, and it is rejected.

- The grouping puts all three into one set, the video's own sidecar included (`asset_group.cpp`, `analyse`: `sidecarsOf` runs for every member, also for the video).
- `leaveOthers` (`file_operation_service.cpp`) takes the video out of the plan, but keeps `live.mov.xmp`, because every sidecar passes `goesByName`.
- `keepForOthers` looks only at files for which `isPhoto` is true, so the video doesn't hold its sidecar back.
- `AfterItsPhotos` knows no photo for that sidecar and lets it go.

Result: the video stays, and its sidecar goes to the trash. `onlySidecarsGoWithThePhotos` has a Live Photo, but only with `live.xmp`.

Further cases of the same rule went to the lead directly.

**Needed:** decide it from the final list. Every file in the folder that isn't a sidecar and isn't among the final targets keeps the sidecars that it may need, whatever its format and whatever the reason that it stays. For a video that is only its own `live.mov.xmp`: `live.xmp` goes with the photo, as now. Add a test row for each case.

## Not blocking

1. **Unreadable stars behind the photo's own rejection** (`metadata_keys.cpp`, `ownStars`). If the photo's XMP rejects it and its EXIF rating is there but can't be read, `found.hidden && !found.xmpRating` gives None. The photo then goes without a word, while the same photo with a rejection in a sidecar stays. This is the rest of finding 3 of the first round. An XMP rating should settle it only if it isn't a rejection.
2. **100,000 photos: the question isn't measured.**
   - `aHundredThousandScatteredPhotos` calls `settle(paths, "tagged")`, which ends at the first line of the loop. So its log line shows the cost of the filter and of starting a command, not of "Delete rejected photos".
   - For "rejected", `settledWith` makes a second key for each matching photo on the UI thread (`lost.contains(stemKeyOf(path))`), also when nothing was lost. Ask `lost.isEmpty()` first.
   - `ui/DeleteFlow.qml` goes through all targets three times for `photosGoing`, `sidecarsGoing` and `namedTargets`. With sidecars that can be 200,000 entries. The service could count them on its worker.
   - Nothing of this reads a file on the UI thread, and a tile does no work that grows with the folder.
3. **A mark taken back while a long deletion runs.** The marks are read right before it starts, not before each photo. If another program takes a rejection back after that, the photo still goes, and its changed sidecar stays. It is narrow, and the trash has the photo.
4. **The reason in the results.** If a photo has vanished by the time it is its turn, its sidecar is held back with "It stays in place, because its photo does." That isn't true then.
5. **More than 256 sidecars.** `notListed > 0` shows the choice between "The photos and their .xmp files" and "all files that belong with them", also where both mean the same.

## The first round's findings

| Finding | Now |
| --- | --- |
| 1. A sidecar that is gone still rejects | Fixed. `ownRating` is set only where the file's header is parsed, and no overlay touches it. The reading before a file command, the filter and the tile use it |
| 2. A lost mark | Fixed. It counts from the moment the write fails, before the notice shows. Both halves of a pair stay, also after a rename |
| 3. Hidden stars | Fixed for both cases, except point 1 above |
| Sidecars, title, other half, focus, detached bar | Done as the handoff says, except the blocking finding |

## Questions of the brief

**Which photos go.** I found no way for an unrejected photo to go. One whose marks can't be read, contradict each other, are being written or weren't saved stays, and the question counts it with a reason. A file that took the name of another is refused by its identity, in the plan and again when its turn comes. Only photos that the grid shows are asked for. A RAW file whose JPEG alone is rejected isn't taken, in either scope.

**The number.** The title counts the photos in the list that is then carried out. If marks changed, nothing moves, and a new list is shown with a sentence about it. What is left out at the confirmation is never replaced by something else.

**Trash.** Each item goes through the existing path, which refuses instead of deleting. Without a trash, each photo stays with that reason, its sidecar stays too, and the list says that nothing was deleted.

**Order and journal.** A sidecar comes right after the last of its photos, and only if all of these went. The count of photos lasts over the journal's batches. Each batch is on disk before its first file is touched. So after an interruption the record is true, and after Stop at most the sidecars of one photo are left. A held-back sidecar is recorded as not done, and the operation still counts as completed. Restoring works as for other deletions: from the system's trash.

**Other photos' sidecars.** `p1.jpg` and `p1.png` with one `p1.xmp`, a RAW and JPEG pair, and a folder of which only some photos show are all handled, because the folder is read and not the list. A folder that can't be read keeps all its sidecars, and the question says so.

**Words, keys, focus.** The title names the number, the folder and the trash, and the dialog's spoken message has the numbers and the reasons. Cancel has the focus at first. The switch keeps it while the list is made again, and the button that moves the photos is off until then.

**Tests.** Apart from the cases named above, the new tests can fail for the reason that they name. There are no fixed sleeps or short deadlines. I compared the handoff's fault tables with the tests, but haven't seen the fault patches themselves.

**Shared headers.** One role added at the end in `directory_entry_model.hpp`, and only a comment in `file_operation_service.hpp`. Both are small. The handoff names them for the lead to confirm.

**Fit with `lead/integrate-24`.** It merges without a conflict. Its new rule is in `copy_move_service.cpp`, which this round doesn't touch, and the one shared function that changed (`LeftInPlace::photo`) keeps its old meaning there through a default argument.

## What the lead checks

On the code tip with the fix. The rows below exist at `c708df68`:

- Tags `run` and `wide`: all green. Above all `mark_filter`, `mark_filter_ui`, `asset_group`, `operation_journal_service`, `meta_roles`, `culling_controller`, `rating_badge_ui`, `diagnostics` and `translation_coverage_ui`.
- Tags `faults`, `faults2`, `faults3` and `faults4`: each compiled, and exactly the rows red that the handoff lists. Above all:
  - `mark_filter`: `anOldSidecarIsNoRejectionInsideThePhoto` (five rows), `aPhotoWithALostMarkStays`, `starsBehindARejectionAreFound` (two rows)
  - `asset_group`: `sidecarsGoAfterTheirPhotos` (two rows), `onlySidecarsGoWithThePhotos`, `sidecarsStayWhenTheirFolderCantBeRead`
  - `operation_journal_service`: `aSidecarThatStaysWithItsPhotoIsNoStop`
- The line "100,000 photos, every 7th matches" in the log of `run`, with point 2 in mind.
- The new rows for the blocking finding: red without the fix, green with it.

## Unverified

- Compiling, on either system, and every test. I looked for compile errors and found none, which doesn't replace a build.
- Windows, the real Recycle Bin, network drives and online-only files.
- Time and memory of the question with 100,000 photos.
- Focus and screen reader in a running app.
