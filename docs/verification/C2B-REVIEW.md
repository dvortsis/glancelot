# C2B review: filter by marks, "Delete rejected photos"

**No build yet.** At the time of this review nothing of this head has been compiled or tested. The first run is the joined one of `lead/integrate-25`, and its log was still empty. The verdict below comes from reading alone.

- **Verdict: CHANGES REQUIRED** (three blocking findings, all about which photos a deletion takes)
- Pull request: 186, branch `claude/c2b`
- Reviewed: `git diff c013e72ec146af53119605a0a5874cfdd886927f 618ccfce786d5c4615694f37a0b900736eca090a`
- Also looked at: `09424bdf` (`lead/integrate-25`). `culling_controller.cpp`, `metadata_keys.cpp` and `sidecar_service.cpp` are the same there, so all three findings hold there too.
- Reviewer: fresh context, no part in the packet. Line numbers are those of `618ccfce`.

## Blocking

### 1. A photo that no file rejects any more is still deleted

The marks are read again for the plan and at the confirmation, but the second half of that reading comes from a cache that still holds the old sidecar's answer.

- With the overlay installed, as in the app, `MetaKeys::rating` holds the sidecar's rating, so -1 for a rejected photo (`culling_controller.cpp:1576`, `metadata_keys.cpp:829`). The cache is keyed by the photo's path, size and time. A change of the sidecar alters none of them, and `loadMetaKeys` returns the entry as it is (`metadata_keys.cpp:800`).
- `settleRead` gets that value through `readInside` as the rating "inside the photo" (`culling_controller.cpp:249-267`, `1205`).
- If the sidecar now has neither stars nor a flag, `settledWith` takes it over: `photo.inside = in->rating` (`:1233`). `savedMarks` makes a rejection of -1 (`:504`), the verdict is Yes, and `ownStars` is None. The photo is in the plan. The confirmation reads the same way and agrees.
- This reading doesn't clear the entry. `takeRow` only does so for a change that was reported as one on disk (`:602`), and `readAgain` for a file command isn't (`:1190`).

**Scenario, without any race:** reject a photo. Delete its `.xmp` in another program or in the grid. Then "Delete rejected photos", and confirm. The photo goes to the Recycle Bin although no file rejects it.

- When the `.xmp` is *removed*, the file watcher doesn't help: `onlySidecars` has no value then (`viewer_controller.cpp:1419`), the folder is read again, and that path passes `changedOnDisk = false` (`culling_controller.cpp:814`). The tile and the Rejected filter go on showing the photo as rejected until F5.
- A sidecar that is *edited* so that it has no rating is normally handled: the watcher reports it, and `sidecarsChanged` clears the entry (`:1748`). The old value stays when the watcher doesn't report, as on some network drives, when the file command's reading comes before the report and uses up the news, or when so many sidecars change at once that the whole folder is read (`:1747`).
- The same happens when the sidecar goes while the question is open, and for star filters with an old 1 to 5.
- The old tile and filter come from C2A's code. This packet makes a deletion of it.
- `onlyCertainRejectionsAreTaken` doesn't find it, because it replaces the sidecar by one that has a rating. Then the value inside isn't used.

**Needed:** the settle read uses what is inside the photo itself, kept apart from the overlay's answer as `ownStars` already is, or it drops these entries before it reads. `takeRow` drops the entry on any news about the rating. Tests, with the overlay installed and after a first `settled()`: the sidecar removed; the sidecar replaced by one with only a label; and the removal through the file watcher, with the tile and the filter.

### 2. A photo whose rejection was taken back, but not saved, is deleted without a word

The person presses P, U or a star on a rejected photo, and the write fails: a write-protected `.xmp`, a full drive, a journal that can't record. `finished()` drops the waiting mark and calls `fail()` (`culling_controller.cpp:995`, `1129`), and `written()` lets the waiting file command go on (`:989`). The file still says "rejected", so the photo is in the plan.

The question doesn't mention it. The notice about the failed mark comes a moment later, behind the question. The same is true later on, while the kept notice "wasn't saved" is still open. The person's last word about this photo was to keep it, and the app knows that (`failure`, and `told` with `About::Lost`).

**Needed:** photos with a lost mark for stars or flag stay out, with a reason of their own in the question, until the notice is closed or a later mark makes up for it. A test with a write that fails.

### 3. Stars behind a second rejection aren't seen

The rule is that a rejected photo which also has stars stays unless the switch is on. Two cases pass it without a mention:

- **Two sidecars that both reject.** `add()` takes no stars from the second when the first rejects (`sidecar_service.cpp:488-498`), and `starsDiffer` leaves out two rejections (`:470`). Example: `IMG.CR2.xmp` rejects without stars, `IMG.xmp` rejects and has 4 stars. `settledWith` then sees no stars and no doubt.
- **A rejection in the photo's XMP and stars in its EXIF.** `keys.rating` is the XMP value, -1, and `ownStars` is made from it, so None (`metadata_keys.cpp:304-306`).

It's rare, and the person did reject the photo. It is blocking because the question claims to have looked, and the fix is small: carry the hidden stars along in both places. One test row for each.

## Not blocking

1. **The sidecar stays.** With the default scope only the photo goes, and its `.xmp` remains. A later photo with the same name, as cameras number them, then shows as rejected. This is a question for the lead: take the sidecars by default for this command, or say a word about it.
2. **The question's title** is "Move N items to the Recycle Bin?". It doesn't say that they are the rejected photos, or of which folder.
3. **`withoutOtherHalves`** (`culling_controller.cpp:1542`) protects the other half of a RAW+JPEG pair only if it's in the current listing. If the folder was left, or the half isn't listed, an unrejected half can come along in the scope with companions. It's still named in the list of companions.
4. **Large folders, unmeasured.** While marks load, the model projects all rows on the UI thread up to every 200 ms. More than 32 scattered runs (`directory_entry_model.cpp:30`) end in a model reset, which puts the position back by another path than single inserts do. `settle()` computes two keys per photo on the UI thread for each plan, switch and confirmation. The test has 20,000 photos and changes few rows. Please measure 100,000 with scattered matches.
5. **The switch for photos with stars** is disabled and may disappear while the list is made again. Whether the keyboard focus survives that is unverified.
6. **The rating bar in a detached preview** has no check for an open question (`Main.qml:1429`), so it seems to take clicks then. "Delete rejected photos" is safe, because it waits for marks and reads again at the confirmation. A plain deletion doesn't read again, and at worst a sidecar is left for a deleted photo.

## Questions of the brief

**Which photos are taken.** Apart from the findings above, I found no way for an unrejected photo to go:

| Case | What happens |
| --- | --- |
| Sidecar can't be read, is empty or is being saved | Stays, counted as unread |
| Sidecars contradict each other | Stays, with its own reason |
| Marks still waiting | The command waits for them, then reads the files again |
| Two RAW files share one `IMG.xmp` | The mark is given to neither |
| File replaced under the same name | Rejected by the identity check, in the plan and when it runs |
| Listing still loading or broken off, marks not all read | The command isn't available |
| Photo hidden or not in the filter | Not in the list |
| Selection or filter changed behind the question | No effect, the list is fixed |
| Marks changed while the question is open | A new list, and the question says so |

**Lead's decisions.** The code does what was decided. Stars that can't be read keep a photo out with their own reason, and the switch includes such photos. CR3, RAF, ORF and RW2 are taken, with the line that Glancelot doesn't know about stars given in the camera. A PNG without a hint counts as having none. The sentences are understandable.

**Question, deletion and result** use the same list of targets, and each has the identity facts of its row in the grid. The result counts what really went. A photo that is only online can't be read, so it stays unless the switch is on. On a drive without a Recycle Bin nothing is deleted, and the result says so (existing code).

**Filter.** A photo that its own mark takes out stays until the next step. "Next unreviewed", right to left, 200 % text and 540x360: nothing wrong found by reading.

**Marking many photos while they are moved or deleted.** The marks go first: delete, move, copy and rename wait until all marks of these photos, of files that share their name, and inside the folders are written. While the files are on their way, a new mark is refused with a notice. I found no mark on a wrong file. One that fails is reported.

**Tests.** No fixed sleeps, and the deadlines are 15 s or more.

## Unverified

- Compiling, on either system, and every test. I looked for compile errors and found none, which doesn't replace a build.
- The real Recycle Bin, network drives and online-only files.
- Time and memory with 100,000 photos.
- Focus, screen reader and the detached windows in a running app.
