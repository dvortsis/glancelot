# STEP-WITHOUT-LISTING review, round 3: PR 123

**Verdict: CHANGES REQUIRED** (one finding, a fix of a few lines)

- **Reviewer:** a fresh-context Opus subagent. I implemented none of this packet and wrote neither earlier review.
- **Reviewed:** `git diff caf7a25fc72244671269c49bc9681c3cf1cbcc26 9ed043c1cf9a1b81031bbb4fc31c124a812196b8` on `claude/step-without-listing`, 5 files. The code before it is approved in `STEP-WITHOUT-LISTING-REVIEW-R2.md`.
- **How:** by reading only. Both test machines were off, and by the user's rule nothing is built or run on the Windows PC. The code of this round has never been compiled.
- Line numbers are those of `9ed043c1`.

## The claims of the round

| Claim | Result |
| --- | --- |
| 1. The test no longer depends on the file system's order | Right. With nine bytes `p0040.jpg` comes last by size, and the test now expects the very next photo |
| 2. The pause: as long as the listing, up to 60 s after a success and 10 s after a failure | `relistPause()` is right. One case still waits up to 60 s with a broken order, see note 1 |
| 3. The photo keeps its place when a listing breaks off before it | Right by name, date modified, size and shuffle. **Wrong by date taken and by dimensions,** see the blocking finding. It also needs a drive that still answers, see note 2 |
| 4. The handoff's sentence is corrected | Right |

## Blocking

### 1. By date taken or dimensions, the photo on screen moves to the end of a broken order

`src/core/navigation.cpp:717-725` (`takeWith()`), called from `refresh()` at line 754. Severity: medium. It is a regression of this round.

`takeWith()` adds the photo with what `lookAt()` knows: time and size. `lookAt()` never fills `captured`, `pixelWidth`, `pixelHeight` and their `Known` flags. A photo without them sorts last in both directions (`sort_keys.hpp`, `sortKeyBefore()`), so `amend()` puts the photo on screen behind all photos that have a date. Line 680 then overwrites `anchor_`, which still had the right key.

At `caf7a25f`, `refresh()` left `row` at -1 and `anchor_` as it was, and `place(state_.current, anchor_)` found the right place.

**Scenario A, a wrong photo.** Order by date taken, "Stop at the end", the first photo is on screen, and a photo has just been added to the folder.

1. The person presses Previous. At the start of a folder that has changed, `stepKnown()` lists it (line 623).
2. The listing breaks off before it reaches the photo on screen.
3. The photo is put last, and the loop goes on from there: `here = last`, `at = last - 1`.
4. The viewer opens the last of the photos that were read. It should say that the folder begins here, as it did at `caf7a25f`.

**Scenario B, after a change of order.** A photo from the middle is on screen, the order by date taken is reversed, and that listing breaks off before the photo. It shows as "n of n". Previous opens the last of the photos that were read, at once and without another try. Next lists the folder once more; if that breaks off too, it says that the folder ends, begins again ("Loop folder") or leaves the folder ("Continue to the next folder"). At `caf7a25f`, both opened the right neighbour among the photos that were read. The same wrong end comes in the middle of a folder when 32 or more photos are gone and the listing that follows breaks off.

**Fix.** `takeWith()` keeps the keys that are known of the photo on screen:

```cpp
auto look = lookAt(file);
if (look.seen != Seen::There) return false;
if (file.native() == state_.current.native()) { // its header isn't read here; the keys it had still place it
    look.meta.captured = anchor_.captured; look.meta.capturedKnown = anchor_.capturedKnown;
    look.meta.pixelWidth = anchor_.pixelWidth; look.meta.pixelHeight = anchor_.pixelHeight; look.meta.dimensionsKnown = anchor_.dimensionsKnown;
}
```

This matches decision 5 of the handoff: a photo keeps its place until its header has been read again. Two cases stay, and the handoff should name them as limits. A photo that `open()` adds, and one whose key was never read (a change from "name" to "date taken"), are last until the whole listing comes.

**Test.** Both new viewer tests let the folder return no entry at all, so the photo is 1 of 1 wherever it is put. They can't see this mistake, nor one in the order by size. What is missing is a broken listing that returns the other photos but not the one on screen. The `readdir` hook that filters by name in the prepared `mutations.patch` can do that. A test on `Navigator` is enough:

- A sort key reader that gives each photo its number as the date taken; order by date taken; open `p0000.jpg`, which is 1 of 40.
- Write `p0040.jpg`, and let the listing leave out `p0000.jpg` and then break off.
- `stepKnown(-1)` returns nothing, and `p0000.jpg` is still current, in row 0. At `9ed043c1` it returns `p0040.jpg`, the latest one.
- One row more for the order by size, with a photo in the middle and a step in each direction.

## Notes, not blocking

1. **A broken order can still wait up to 60 s** (`src/app/viewer_controller.cpp:1201` and `1223-1229`). Severity: low. The new line 1175 skips the long pause only if no listing runs at that moment.
   - **Scenario:** a slow network drive, and a background listing of 45 s is running. A step at the end lists the folder too, and that listing breaks off. `checkOrder()` only sets `orderAgain`. The background listing then succeeds, but it began earlier, so `takeFreshOrder()` drops it. The next one waits for a pause of 45 s. Until then the person has the broken order. Before this round, the wait was 10 s at most.
   - The handoff says "at most 10 s and the time of one listing" for this. That isn't right here.
   - **Fix:** in the branch at line 1225 that drops the listing, `if(known.failed)hurryOrder();`. It can't loop, because it takes a new failed listing by a step each time.
2. **Claim 3 needs a drive that still answers** (`navigation.cpp:718-719`). Severity: low; the base has the same gap. If the connection has dropped, `lookAt()` usually gets an error that isn't "not found", so it says `Unknown`, `takeWith()` refuses, and Next goes on in the earlier folder until F5. On Windows I expect the same for a folder that may be opened but not listed, because `FindFirstFileExW` needs the right to list. `open()` has just opened the photo for reading, so it could accept `Unknown` there and refuse only `Gone`. For `refresh()`, refusing is right. The tests break off only the reading of the folder; the look at the file always works in them. If it stays, the handoff should say so: "Next never opens a photo of the earlier folder" is too strong.
3. **Line 1175 needs a test,** though not as a condition for the merge. Without the line, nothing wrong is shown, only later. No test and no prepared mutation covers it. The test must stay in one folder and one order, because a change of either ends the pause:
   - Order by date taken with `SlowKeys`, the last photo on screen. `delayMs = 8000`, then `reconcileRemovedPaths({other})` has the folder listed. Wait until that listing has ended; a pause of 8 s begins.
   - `delayMs = 0`, write a new photo, let the folder break off, and press Next. The step's listing fails.
   - Let the folder be whole again. The full count has to be there well before the 8 s are over. Without the line it comes only after them.
4. **While a finished listing waits for a long navigation job,** `known->failed` is still true and `orderFailures` is 0. Each change that the watcher reports then skips the pause. `&&!freshOrder` in line 1175 closes that. Severity: low, one listing at a time in any case.
5. **Opening another photo of a broken folder can shorten the list** (`viewer_controller.cpp`, `scan()`). `open()` starts with an empty `Navigator`, so the rule that the longer of two broken listings stays doesn't apply: "150 of 300" can become "1 of 1". The background listing repairs it. The photo itself is right, which it wasn't before.

## What else I looked for

- **A stale result:** none found. `takeWith()` gives the order a new serial number, so a listing that began earlier can't replace it.
- **The interface thread:** `takeWith()` runs only in `open()` and `refresh()`, which are called on the navigation worker. Nothing new blocks the interface.
- **A photo that was removed or renamed:** `lookAt()` says `Gone`, `takeWith()` changes nothing, and the photo's old key still gives its place. A rename of upper and lower case only is added under the old spelling, and the whole listing brings the new one.
- **"Loop folder" and "Continue":** in a broken folder with one known photo, "Loop" stays on it. "Continue" lists the folder and then goes on to the next one, as decision 11 has it.
- **Tabs:** a change of tab opens the folder anew and ends the pause.
- **RAW and JPEG:** the navigator has no pairs; each file is a photo of its own.
- **How often a folder is listed:** at most half of the time after a success, as long as one listing takes up to a minute. After failures of 30 s each, about three quarters of the time, one at a time. That is mostly waiting for a drive that doesn't answer.
- **When a new photo is noticed:** only a folder that takes more than 10 s to list and keeps changing is slower than before. At 60 s for one listing, a photo that comes just after a listing began shows after up to 3 minutes, not 2 minutes 10. F5, this app's own changes and a step at the end don't wait. That is a fair price for the drive.
- **FAT and exFAT:** no difference in this round. The place by date modified uses the same clock as the listing.

## The merge with PR 114

PR 114 is at `023fe9a2` on `claude/long-paths-2` (`claude/long-paths` is an older branch). Checked with `git merge-tree`. This round adds nothing to the list of round 2: `takeWith()` reaches the disk only through `lookAt()`, which already uses `systemPath()`.

1. **`src/app/fs_monitor.hpp:246`, no conflict, by hand:** `const bool canBeWatched=true;` becomes `const bool canBeWatched=watchable(latest.image);`.
2. **`src/core/navigation.cpp:93-95`, the one conflict.** Take `needsOtherForm(directory)` from PR 114 and lines 94 and 95 from here:

   ```cpp
   const bool otherForm = detail::needsOtherForm(directory);
   // Whoever asks for `failed` wants to tell a folder that can't be read from an empty one.
   fs::directory_iterator it(detail::systemPath(directory), failed ? fs::directory_options::none : fs::directory_options::skip_permission_denied, ec), end;
   ```

`origin/main` (`feed893e`) merges without a conflict.

## The prepared runs

All three patches apply to `9ed043c1` (checked in a separate index). By reading, they prove what they should:

| Run | Expected |
| --- | --- |
| `stepr3_m1` | fails: `p0020.jpg 2/5`, not `p0020.jpg 1/1` |
| `stepr3_m2` | fails: `p0020.jpg 0/0`, not `p0020.jpg 1/1` |
| `stepr3_m3` | fails at the pause after 45 s |
| `stepr3_m4` | fails at the pause after a try of 3 s |
| `stepr3_m5` | fails: fewer than 41 photos |
| `stepr3_m6` (the old one byte) | fails at the last line, no next photo |
| `stepr3_m7` (nine bytes, same folder) | **passes** |
| `step_without_listing` in the same build | passes |

Nothing in the patch says which ones have to fail, so whoever reads the result needs this table. On Windows, the step `exact-name` has to fail in `aNameThatChangesOnlyItsCaseKeepsItsPlace`. One failed step is therefore the good result there.

**Missing:** a mutation that takes the keys away again (blocking finding), one that puts the added photo at the end of an order by size, and one without line 1175. The patches have to be made again for the new commit.

## Still to run

1. **Linux, at the new commit:** the nine programs of the targeted run, the mutations above, and the three that are missing.
2. **Windows:** `step_without_listing`, `fs_watch`, `navigation` and `thumbnails`, then `exact-name`.
3. **Windows, the full gate.**

## Unverified

- That this round compiles, with either compiler.
- Everything in this document that says what happens: it is read, not run. That includes the blocking finding.
- Claim 3 on Windows: both of its tests are skipped there, and the full gate won't change that.
- Real network drives, FAT and exFAT cards.
