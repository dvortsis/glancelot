# C2A review, fourth round: the controller as a whole

**Verdict: CHANGES REQUIRED** (one blocking point with four ways to reach it)

| | |
|---|---|
| Pull request | 134, `claude/c2a` |
| Reviewed head | `8fe25ffaedf4fbede0353036fcaf85987ee03c70` |
| Base | `a975192021264ee4a99c8c4a6308ca20db447ac2` (`claude/c1b`) |
| Scope | `src/app/culling_controller.{hpp,cpp}` and `tests/culling_controller_tests.cpp` in full, with what they use of `SidecarService`, the helper's `resolve`, `groupListing()` and `loadMetaKeys()`; `ui/CullingBar.qml`, `ui/SavingMarks.qml`, `joinNotice()` and `restateNotice()`. The diff `4c7e80f3..8fe25ffa` had no reader before |
| Method | Reading only, by a new reader. Nothing was built or run |

The order of the marks is sound. What a person presses reaches the file in the order of the keys, for single photos, selections and pairs. What is not sound is the one number that nobody presses: the stars that the controller adds to a pick or U. It can be wrong, it then replaces stars that were there, and nothing says so.

## Blocking

### The stars that go along with P or U are worked out before the controller knows enough

`mark()` (`src/app/culling_controller.cpp:1318-1322`) adds stars to a pick or U when `rejectedInside()` says that the photo or its other half is rejected only inside. The number comes from what the controller has heard by the moment of the key. The service then writes it over whatever the sidecar says. Four things can still be missing at that moment.

**1. The photo's own sidecar hasn't been read yet. A single photo is enough.**

`rejectedInside()` (line 457) doesn't ask whether the sidecar was read (`looked`), and `inside` isn't always what is inside the photo. `readInside()` goes through `loadMetaKeys()`, and there the overlay replaces the rating with the sidecar's, where a rejection is -1. That answer is kept in `MetadataKeyCache` with the overlay's generation, so the next look gets it at once.

- A photo had 4 stars and was rejected with X. Its `IMG.xmp` says rejected and keeps the 4.
- The person opens that folder again. The grid reads the rows in view, so the cache has -1 for the photo.
- The person opens the photo. `follow()` asks for the sidecar and for the rating inside (lines 1383-1384). The rating comes from the cache at once. The sidecar waits in the service's reading lane, behind the batch of up to 2,048 photos that the folder's worker has just asked for, and then for a listing of the folder.
- Until then `hasStars` is false, `marks.flag` is None and `inside` is -1. The bar shows the photo as rejected, which is right.
- U or P now carries "0 stars". The engine writes Rating 0 and removes `RatingBeforeReject`. **The 4 stars are gone from the sidecar.** Without the added 0 they would have come back.

The time for it is the rest of the running batch: short on a fast drive, seconds in a large folder that was culled before or on a network drive. `take()` knows of the overlay (line 538) and clears `inside`, but only once the sidecar has been read. This is older than the last diff.

The same number also lands on a sidecar that was unreadable while another program saved it, and on stars that another program has written since the last read.

**2. The folder's listing hasn't arrived.**

`half` is set only from the listing (lines 417 and 735), so before that `otherHalf()` is null. It takes the 300 ms of the timer, the wait until the viewer has settled, and the worker's keys and groups for the whole folder.

- `IMG.jpg` is rejected inside and there is no sidecar. The person opens the folder, presses 3 on `IMG.CR2`, goes to the JPEG, which is read before the 3 is on the drive, and presses P, all before the listing is there. The pick brings a 0, and it is written over the 3. Without a listing, `finished()` (line 976) doesn't read the JPEG again either, so this holds after the 3 has been saved too. This is the blocking point of the last round again.
- It is easier after a change of folder and back. The 3 still waits behind a large selection, perhaps for minutes. The other folder's `listed()` has emptied `half` for it, and back in the first folder nothing connects the two until the new listing is there.

`holdTogether()` falls back to `stemKeyOf()` when there is no listing. `half` has no fallback.

**3. The rating inside the other half hasn't been read.**

It is read only when that photo was shown, or for the whole folder once culling has begun and all sidecars are read. No quick keys are needed.

- `IMG.CR2` has 4 stars inside, `IMG.jpg` is rejected inside, no sidecar. The person opens the folder at the JPEG and presses P as the first mark.
- `starsToKeep()` takes the unknown rating for none. The sidecar gets the pick and 0 stars, and the RAW file shows 0 from then on.

The handoff says that this no longer happens ("So it no longer hides stars inside the RAW file with a 0 either").

**4. X and then U, without hurry, on a pair where nothing is rejected inside.**

- `IMG.CR2` or `IMG.dng` has 4 stars inside, `IMG.jpg` has none, no sidecar. The person presses X on the JPEG and, after it is saved, U on either of them.
- For a rejection the service keeps the stars inside the photos of *that write* (`starsShown()`, `src/app/sidecar_service.cpp:760-780`). That is the JPEG alone, so it keeps 0, and U writes Rating 0.
- While the X is being written the RAW file shows its 4 behind the rejection. Afterwards it shows 0.

The number inside the RAW file itself is never touched. But the sidecar says 0 now, and that is what Glancelot and other programs show. Here the cause is in C1B's file; the promise for pairs is C2A's. C1B's handoff doesn't name this case among its limits.

**Why the tests don't see it.** `theLastKeyWinsForAPair` waits for the listing and until all ratings inside have been read, and presses all keys while the writes are held. So each row starts with full knowledge and with quick keys.

**Needed.** The result must not depend on what had been read when the key was pressed. The simplest way is under "Advice". If it has to stay in the controller, such a pick or U has to be held until the sidecars of both halves, the ratings inside them and the listing are known, and the number worked out then. Sending it without the number isn't enough, because the rejection inside would come back in the grid.

An added number must also not count as asked for. P and then U, quickly, on a photo that is rejected inside: U finds the 0 that P brought in `pendingEdit()` and takes it for the person's (line 1321). If 3 stars had failed before, the saved U takes them off the notice although the file says 0. That is the second half of the first blocking point of round three, by another way.

Tests, each with the stars in the file at the end:

- a rejected sidecar that keeps 4 stars, `inside` known from the cache, the read of the sidecar held back, then U, and the same with P;
- a lost 3, then P and U without an event in between: the 3 stays in the notice;
- 3 on the RAW file and P on the JPEG before the listing, and with the writes held after a change of folder and back;
- P on the JPEG as the first mark in a folder, with 4 stars inside the RAW file;
- X on the JPEG, wait until saved, U, with 4 stars inside the RAW file.

## Not blocking

1. **A pair where the RAW file has its own sidecar too.** `IMG.CR2.xmp` says 5, `IMG.xmp` has no stars, the JPEG is rejected inside. 3 on the JPEG, then P on the RAW file while the 3 waits: `pendingEdit()` leaves the 3 out for the RAW file, `starsToKeep()` gives 5, and the 5 goes into `IMG.xmp` over the 3 that was pressed. It goes with the blocking point if the rule moves to the service.
2. **A RAW file whose own sidecar hasn't been read counts as sharing. Please fix it in the same round.** `own` and `shared` are false until then, so `otherHalf()` connects the two. darktable names its sidecars `IMG.CR2.xmp`, so this is its usual folder. In the grid, red on the RAW file and then red on the JPEG, before the first is saved: the JPEG shows the RAW file's red for that moment, the second key takes red away, and the JPEG ends without a label. It isn't blocking because it needs unread sidecars and two keys within the time of one write. A label key should take a label away only if the photo itself has it, or if the other half has it and the sidecars of both were read. Otherwise it should set it. Don't make `otherHalf()` itself depend on `looked`: that would open way 2 wider as long as the added stars come from there. The rule under "Advice" doesn't solve this point.
3. **Another program's later save can stay hidden.** A portion can take 10 s. If another program saves the sidecar of a photo that this portion has already written, the watcher's read shows that version at first, and `finished()` then puts the older marks of our write over it (line 941). An answer that comes just after `finished()` is thrown away at line 522. Nobody reads the sidecar again until its next change or a new listing. The file is right and the app shows the old mark. Reading a photo once more after its write, if the watcher named its sidecar meanwhile, would do.
4. **`findHalves()` doesn't look at the stop token.** The folder's pool has one thread, so leaving a large folder at that moment delays the next one's listing, and with it way 2 above.
5. **`Sent::photos` isn't read any more** since `unsaved()` counts `waits`.

## What was looked for

The states of one mark: pressed, held here, handed over, saved and still counting for the other half, read again, failed, made up for. These pairs of events were followed through the code and hold:

- **Two halves.** `order` is the order of the keys, and the service gets the edits in the same order. Pairs in one selection stay in one portion. When a half's write ends, its marks have all that the other half had saved before, so dropping that is right, and a write that has both leaves nothing behind.
- **The same photo in two selections, and the same selection again.** What is still held changes, what has gone follows once more, and `back()` is always the edit of the last command.
- **A saved edit let go too early.** It goes when the other half was read after the save, when that half's own write ends, when there is no other half, when no read could be asked for, or with the folder. Two cases let go without that read: a read that is refused (100,000 photos waiting), and a write that ends before the listing is there. The other half then shows its old mark until the folder's worker or the next change reads it. For the added stars that is way 2.
- **Or never.** An answer that says nothing keeps it. After eight tries the next change, listing or folder ends it. There is at most a handful for each photo.
- **A write that fails after a later one was accepted.** Only its own edit goes. The later one still shows and lands, and the notice ends if it makes up for the loss.
- **A read under way when a write ends**, for the service's answers and for the folder's worker, whose answers can be older.
- **A change of folder with marks waiting.** They are written, counted, and told of if they fail. Apart from way 2, nothing mixes.
- **20,000 photos.** Each step is a few lookups for each photo, with no walk over a list of photos inside another.
- **Who is a half.** The same grouping as the service: two RAW files, a JPEG with a HEIC, a JPEG with a PNG, and names that differ only in case share nothing.
- **A photo that nobody meant.** The canvas marks the photo whose picture shows, the grid its selection or cursor. Apart from the added stars and point 2, a mark reaches only the photos of the command and the other half through the shared sidecar.
- **The bar, the closing and the notices.** The bar's buttons send absolute commands from what shows. The window closes only after failures were told, and stays open for those that still count. Joined notices keep their callback when they are restated. Nothing new was found.
- **Tests.** Each new row can fail for the reason that it names. No fixed sleeps, and the waits are 30 s.

No compile error was found in the code or the tests, and `git merge-tree` shows no conflict with `main`.

## Advice: one simpler rule

Not a condition. It changes C1B's interface, so it is the lead's decision.

1. The service decides about stars that nobody pressed, at the time of writing, from the sidecar that it has just read. It does that for rejections already (`hadStars`, `photoStars`).
2. If an edit has a flag and no stars, and the sidecar has no stars: X keeps the stars inside the photos, and P or U on a photo that is rejected inside writes them, or 0 if there are none.
3. "The photos" are all that the sidecar belongs to, also the half that isn't in the write. The helper's `resolve` knows them and can name them.
4. The controller sends what was pressed and nothing else. `rejectedInside()`, `starsToKeep()`, the groups in `mark()`, and "asked or not" go. All four ways above go with them, the number that counts as asked for, and point 1.
5. If the result also has the marks of the other half, the saved state of `Wait`, the dropping in `take()`, `settle()` and `finished()`, and the files in `Read` go too. What is left of pairs in the controller is display, where a late listing costs a moment and no data.

The cost is one look at the photo's header for a pick or U where the sidecar has no stars, on the service's thread. A rejection pays that today. If the header can't be read, P and U should still be saved, without stars. One thing changes: in `aPickKeepsTheStarsThatWait`, a 3 that fails on its own is then told as lost, and the pick no longer carries it. That is easier to understand, and the person is told.

So yes: the handling of pairs has become more than the task needs. Three rounds have repaired the added number in three places, and it is still worked out in the wrong one.

## Unverified

- Compiling with GCC and MSVC, and every test of this head.
- How long the time in way 1 is on a real drive. That it is there follows from the order of the calls.
- Everything on Windows, as before.
