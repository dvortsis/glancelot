# STEP-WITHOUT-LISTING review, round 4: PR 123

**Verdict: APPROVED.** Nothing blocks. The merge still needs the Windows runs named below.

- **Reviewer:** a fresh-context Opus subagent. I implemented none of this packet and wrote none of the earlier reviews.
- **Reviewed:** `git diff 9ed043c1cf9a1b81031bbb4fc31c124a812196b8 afdcad60dc879bbab202e3c0909f9c097e532bab` on `claude/step-without-listing`, 6 files. Round 3 is in `STEP-WITHOUT-LISTING-REVIEW-R3.md`; everything before it is approved.
- **How:** by reading, and by checking the two logs of the Linux test machine at `a548ce1a`, whose code is the same. I ran nothing myself.
- Line numbers are those of `afdcad60`.

## The findings of round 3

| Finding | Result |
| --- | --- |
| Blocking: by date taken or dimensions, the photo on screen moves to the end of a broken order | Fixed, in `takeWith()` (`navigation.cpp:717-731`). The test covers both keys, size and name, each in both directions |
| 1. A broken order can wait up to 60 s | Fixed, `viewer_controller.cpp:1234`. The answer is right that `hurryOrder()` alone wouldn't do, because no listing may be waiting there |
| 2. The look at the photo can fail | Fixed for `open()`. `refresh()` still refuses, and the photo keeps its last known place |
| 3. Line 1175 (now 1176) had no test | There is one now, and it fails without the line |
| 4. Reports skip the pause while a finished listing waits | Fixed, by reading only, see below |
| 5. Opening another photo can shorten the list | Not changed, and named as a limit. Acceptable for 1.0, see below |

## What I was asked to check

**`takeWith()` keeps the right keys.**
- `anchor_` always belongs to `state_.current`, and the keys are copied only if the added file is that one. Another photo gets no keys of the photo before it.
- **Replaced by another file of the same name:** time and size are new, date taken and dimensions are the old ones until a whole listing has read the header. That is the rule for edited photos too (decision 5).
- **Renamed or removed:** `lookAt()` says `Gone`, nothing is added, and the old key still gives the place.
- **Reversed or changed order:** `sort_` is set before the listing, so the photo is placed by the new order. A key that was never read puts it last, which the handoff names.

**Line 1234 can't list again and again.**
- Only a listing that succeeded gets into `freshOrder`. A folder that can never be read doesn't come here and keeps its pause of up to 10 s.
- The next listing has a higher serial number than the broken order, so it is taken. To be dropped as well, it needs a new step or a newly opened photo that changes the order meanwhile.
- The line would repeat without a pause if the order in `nav` had another sorting than `nav.sort()`, because the listing uses the one and the comparison the other. That can't happen now: only a cancelled `setSort()` leaves them different, and everything that cancels a navigation job also raises its sequence number in the same turn, so the result is dropped. I checked each place that does.
- No flag stays set. `orderNow` is cleared when the listing starts, and `!orderBusy` makes sure that it starts. `known` stays valid, because nothing called there replaces `nav`.

**`&&!freshOrder` in `checkOrder()` (line 1176) is right and needs no test.** The waiting listing is either newer and is taken, or it is older and line 1234 starts the next one at once. So the condition can't leave a broken order waiting. Without it, there would be one listing too many and never a wrong picture.

**`open()` when the look at the photo gets no answer.**
- The photo has just been found and opened for reading, so only a drive that is lost right then comes here. A photo or drive that is reported as not found is still refused, and the viewer keeps the earlier folder's position.
- **"Loop folder":** Next stays on the one known photo, after one try to list the folder.
- **"Continue to the next folder":** one more try, then the next folder, if it can be found.
- On Windows this newly includes a folder whose photos can be opened but which may not be listed. I expect "1 of 1" there and a short try about every 10 s while the photo is shown. Decision 13 names only Linux.

**Stale results and the interface thread:** nothing found. `takeWith()` still runs on the navigation worker only, and gives the order a new serial number.

**`orderRestMs`** exists only where `GLANCELOT_FS_WATCH_TESTING` is defined, as the hook beside it. Only test targets define that.

**The tests** wait for conditions with 20 s, not for fixed times, and the two pauses of ten minutes can't end by themselves. In the logs, 11 of 11 programs passed. All 11 mutations failed at the check meant for them, and the two controls passed.

## The limit of note 5: acceptable for 1.0

What a person sees, only in a folder whose listing has broken off, until the drive answers and then for at most about 10 s and one listing, plus the rest of one that already runs:

- The number and the filmstrip shrink, "150 of 300" to "1 of 1" for example. The photo itself is right.
- "Stop" says too early that the folder ends. "Loop" goes round among fewer photos.
- **The worst case is "Continue":** Next tries the folder once more and, if that breaks off too, goes on to the next folder. The person can pass over the rest of the photos without being told.

It repairs itself, steps to the next photo don't cause it, and no file is touched.

## Notes, not blocking

1. **The limit is wider than the handoff says** (`viewer_controller.cpp:1916`, `scan()`; `navigation.cpp:633`, `openKnown()`). Severity: low.
   - Opening the *same* photo again does it too. F5, or a change to the photo on disk, goes through `scan()`. `openKnown()` refuses a broken order, and `open()` then begins with an empty `Navigator`, which has no keys to keep.
   - **Scenario:** order by date taken, a broken folder, a photo from the middle on screen. Another program saves the photo, and the listing breaks off before it again. The photo is last until the background listing repairs it.
   - Round 3 accepted this for a photo that `open()` adds. The handoff should name the case.
   - **A later fix:** let `openKnown()` accept a broken order if the photo is in it. That also ends most of note 5.
2. **"Sorting by date taken…" can stay longer than needed** (`viewer_controller.cpp:1233-1234`). Severity: low, and only the message.
   - **Scenario:** the listing that completes an order by date taken waits for a step, and that step finds the folder broken. The listing is dropped and line 1234 starts the next. `checkOrder()` at the end of the same step then marks the folder as changed, because this branch hasn't noted that it asked already. The next listing brings the right photos, but the message goes only after one more pause and listing.
   - **A later fix:** `askedSerial=known.serial;` in the `completes` branch.
3. **A held key in a broken order.** Each step that finds a photo gone or moved makes the running listing too old, and the next one now begins without a rest. That is one listing at a time, and ends with the key. No change needed.
4. **Some checks were never seen to fail:** in `aBrokenListingLeavesThePhotoAtItsPlace`, the photo in the middle, the reversal and the rows by name. The handoff says so. By reading they can fail: without the kept keys, photo 5 would be in the last row; if `refresh()` didn't add the photo, there would be 10 files, not 11.

## Still to run

1. **Windows, targeted:** `step_without_listing`, `fs_watch`, `navigation` and `thumbnails`, then the `exact-name` step, in which `aNameThatChangesOnlyItsCaseKeepsItsPlace` has to fail.
2. **Windows, the full gate** on the commit that is merged.
3. The hosted `ci-ok` checks. None has run on this head; the pull request is a draft.

Linux needs nothing more for this packet. `main` merges without a conflict.

## Unverified

- That this code compiles with MSVC.
- Every path with a broken listing on Windows. Those tests are skipped there, so the gate won't show it.
- Real network drives, and FAT and exFAT cards.
- The notes above: they are read, not run.
