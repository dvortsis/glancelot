# C2A review, fifth round: the stars that nobody pressed

**Verdict: CHANGES REQUIRED** (one blocking point)

| | |
|---|---|
| Pull request | 134, `claude/c2a` |
| Reviewed head | `1531198fbb060aaaa7c6707be7244f5062e5c2d9` |
| Base | `8fe25ffaedf4fbede0353036fcaf85987ee03c70`, the head of the fourth round |
| Scope | `git diff 8fe25ffa 1531198f`: 19 files. `sidecar_service`, `xmp_engine`, `culling_controller` and the helper's protocol were read in full, with what they use of `metadata_keys.cpp` |
| Method | Reading only, by a new reader. Nothing was built or run |

The move to the service is right. The four ways of the fourth round are closed, and the controller sends only what was pressed. What is left is one question that the service doesn't ask: a header that was read without an error, but in which our reader couldn't look for a rating, still counts as "this photo has no stars".

## Blocking

### "We can't tell" counts as "there are none", for whole file formats

`ratingIn()` (`src/app/sidecar_service.cpp:298-309`) returns `keys.rating.value_or(0)` for every state but `Failed`. `readMetaKeys()` has more ways not to know the rating, and none of them is `Failed`:

| Case | Where | Result |
|---|---|---|
| A format that `parseHeader()` doesn't know: CR3, RAF, HEIC, AVIF, and ORF or RW2, whose first bytes aren't TIFF's | `metadata_keys.cpp`, `found.recognised = false` | `Unavailable`, no rating |
| A TIFF-based RAW file or a TIFF whose directory or XMP packet starts behind the first 64 KiB | `readTiff()`, `outOfReach()` with `whole == false`: "what is out of reach is unknown, not damaged" | `Ready` or `Unavailable`, no rating |
| A JPEG, PNG or WebP whose XMP comes behind 64 KiB of other metadata | the loops end at the read limit | the same |

The service takes each of these for certain. Two examples with a CR3 that has 4 stars inside, set in the camera or by another program:

1. **X, then U, with no sidecar.** `photoKnown` is true and `photoUnknown` false, so the rejection keeps `RatingBeforeReject="0"`. U writes `xmp:Rating="0"`.
2. **Another program's bare `xmp:Rating="-1"`, then U or P.** `hadUnknown` is true, nothing is found, `certain` is true, and the engine ends the rejection with 0.

The same goes for X and U on `IMG.jpg` with `IMG.CR3` beside it. That half is looked at only since this diff.

Every program that lets the sidecar count before the file now shows no stars instead of 4, and nobody is told: `starsUnread` stays false. The photo itself is unchanged, and Glancelot never showed the 4, so the person can't notice it here.

Why it blocks:

- It is promise 2 of this round, "stars that nobody asked for are never written over real ones, also not a 0", and the new sentence of the contract: "What can't be read is never written as 0."
- It isn't rare. X and then U is an everyday step, and CR3 and RAF are supported RAW formats.
- It isn't accepted anywhere. Neither META-ROLES nor the handoffs of C1A, C1B and C2A name it for writing.

The cause is older than this diff: `ratingIn()` came with C1B. But this diff makes the promise, and it also brings the value that solves it, `RatingBeforeReject="-1"`.

**What would solve it**

- The header reader says whether it could look for a rating: a flag in `MetaKeys` beside `rating`, false for an unknown format and wherever it stopped at the read limit before the end of the metadata. The state alone isn't enough. An out-of-reach packet is `Ready` today if the size was found, and with `claude/raw-dates` (PR 149) a CR3, RAF, ORF or RW2 with a date becomes `Ready` too, still without its rating.
- The service treats that as "not known": the rejection keeps -1, and its end takes the rating out.
- **X must not be refused for it.** `photoUnknown && !photoKnown` refuses a photo that can't be read now, with "check that its drive is connected". For a format that can't be looked into, that would refuse every rejection of a single CR3. So the two kinds have to be told apart.
- The tests use the bytes "not really a photo" in a `.CR2` for "read, and has none", and several rows expect a 0 from it. They need a small TIFF block without a rating instead. New rows: a file in an unknown format, and a TIFF with its XMP behind 64 KiB, each with X and U, and with another program's rejection and P.

## Not blocking

1. **The other half's own sidecar can't be read.** In the `target.half` part of `starsThere()`, a failed `saidBy()` counts like "says no stars" and the look goes on inside the file. If nothing is inside, the 0 counts as certain. The same case for a photo that was passed sets `sidecarUnknown`. `halfUnknown` would fit here. The stars stay in that sidecar, so they aren't lost, but the shared one contradicts them.
2. **Stars in the RAW's own sidecar, X and U on the JPEG.** The shared sidecar gets a 0, as the contract says. The RAW file then has 5 in one sidecar and 0 in the other, so `starsInDoubt` is set, and `savedMarks()` shows no stars and the sign for a contradiction in the bar. The grid still shows 5. The row "the RAW has 5 in its own sidecar, and keeps them there" checks `rating()` only, and so doesn't show this. Say it in the handoff, or keep "not known" there.
3. **X where the sidecar rejects already, without a rating.** With only `xmpDM:pick="-1"`, `hadUnknown` is false. If the photo can't be read, X is refused. The contract says "unless the sidecar rejects the photo already".
4. **`nearLimit()` doesn't know that `xmp:Rating` can go now.** `joinText()` counts only `good` and `RatingBeforeReject` as removable. If `xmp:Rating` is an element between long texts, ending a rejection with "not known" can pass the limit for a text and be refused, for a photo that shows as rejected. It needs about 32,000 characters of text around that element, so it is a matter of the comment's promise, not of real files.
5. **A late look inside.** A header read that started before U can answer with the old -1 of another program's bare rejection after U has taken the rating out. The photo then shows as rejected until the next read. The file is right.
6. **Progress.** After `know()` drops what was known inside a photo that isn't shown, progress and "next unreviewed" count it as unreviewed until it is read again, also if it has stars inside. Rare, and display only.
7. **The notice for one pair** says "and 1 other photo" if both halves were selected. They are two files, so it is correct, but it reads like two pictures.
8. **Limits of `culling_large_ui`.** 2,000 pairs get up to 240 s for each step, 900 s for the function and 1,000 s in CTest. AGENTS.md asks for less than about 200 s for a new UI test program. The first run on Windows has to show whether that holds.
9. Point 3 of the fourth round's list stays: what another program saves later can stay hidden in the display until the next read.

## Played through

What the sidecar says in the end:

| Steps | Result |
|---|---|
| 4 stars, X, close, open, U | Keeps 4 behind the rejection, then `Rating="4"`, whatever has been read by then |
| The same with a pair, stars only inside the RAW (a format that can be read), X on the JPEG | Keeps 4. U on either half gives 4, and the other half gets the result |
| X with the RAW unreadable, readable again, U | Keeps -1, then 4. If the RAW has none: 0 |
| The same, still unreadable at U or P | `xmp:Rating` is removed, `pick` is 0 or 1. What is inside shows again |
| Another program's -1, the photo unreadable, P | `xmp:Rating` removed, `pick="1"`, its other fields stay |
| The JPEG rejected inside, the RAW unreadable, P | 0 and the notice, as the contract says |
| P and U straight after each other | Joined or in order, the last one counts. No stars come along with either unless a rejection ends |
| X on both halves, U on one | The shared sidecar ends the rejection for both. A RAW with a sidecar of its own stays rejected, as the handoff says |
| **CR3 with 4 inside, X, U** | **`Rating="0"`, see above** |

## The six points that the lead named

1. **The service.** The snapshot is taken before the content, and the item is sealed with it, so a sidecar that changes, appears or is replaced in between isn't overwritten. A wait for an unfinished save (`dependent_`) asks again afterwards. Edits that wait are joined before anything is looked up. Both halves in one selection share one target, and in two selections the second finds the first one's result. The journal records whole files, so entries of an older build mean what they meant. If the service is stopped while it reads a header, `ratingIn()` gives 0, but the write checks the stop before it touches a file.
2. **The protocol.** A helper of another version is ended before its answers are used. The largest answer stays below 8 MiB with the names of the other halves. Names from the helper have to be a plain file name with the same stem, and they are read, never written. `photoStars` and `starsUnknown` are checked.
3. **`RatingBeforeReject="-1"`.** The engine is its only reader, in this branch and in the other open ones. After the end of a rejection, `xmp:Rating` is gone, and a program in Lightroom's style takes what is in the photo. A field of the same name from another program has another namespace and isn't touched. A development build from before this diff would read -1 as 0; no release has the field.
4. **The controller.** Late results are dropped by their number, a newer key stays in front of an older result, a change of folder doesn't mix halves, and flags change with the key. Nothing grows with the folder beyond what was there before. Points 5 and 6 of the list above are all that was found.
5. **Cost.** P and U now read up to 64 KiB of both halves on the service's thread whenever the sidecar has no stars, also where nothing is rejected. It doesn't hold up the window. Closing waits five seconds as before, and a drive that has gone is noticed at the sidecar first. No time was measured.
6. **The grid and the notice.** `knownRating` in `ui/PhotoGrid.qml` is right for a rejection that ends. The notice is read aloud, is joined for several photos and keeps the window open.

No compile error was found for GCC or MSVC. The new tests can fail for the reasons they name, have no fixed sleeps, and wait at least 30 seconds. The branch merges with today's `main` without a conflict. The files are the ones that the handoff lists. The commits say `Task: C2` instead of `C2A`.

## Unverified

Everything that needs a run: compiling on both systems, every test result, the fail-before evidence of the new rows, all times (2,000 pairs, a slow drive, closing), a real drive that vanishes, a screen reader, and how Lightroom or darktable show a sidecar whose rating was taken out. Which real cameras put their XMP behind the first 64 KiB wasn't checked with real files.

# Confirmation

**Verdict: APPROVED.** The blocking point is solved, and nothing blocking came in.

| | |
|---|---|
| Confirmed head | `26a1ed9c7ed5200bd06c3599f35562960d4ab162` |
| Scope | `git diff 1531198f 26a1ed9c`, 18 files, by the reader of the fifth round |
| Method | Reading only. Nothing was built or run |

## The blocking point

The service asks `MetaKeys::ratingKnown` now and no longer the state. Where that is false, a rejection keeps "not known", U and P take the rating out, and X isn't refused. That holds for a CR3 alone, for a JPEG beside one, and after another program's rejection. `whatNobodyLooksIntoIsNoZero` covers each of them and would fail without the change.

`ratingKnown` is false by default. Each way to true:

| Format | True if | Checked |
|---|---|---|
| All | the XMP packet has an `xmp:Rating` from -1 to 5 | A value cut off by the read limit, 3.5, 99 or `xmp:RatingPercent` isn't taken for one |
| JPEG | the frame was reached, and nothing before it was `hidden` | Any other APP1, such as the second part of a long XMP packet, counts as hidden. A segment that is cut off ends the search before the frame |
| TIFF, DNG, NEF, CR2, ARW | the main directory and its packet were within reach | More than 1,024 entries, a second packet and a packet out of reach count as hidden. BigTIFF isn't recognised, so it stays false |
| PNG | `IEND` was reached | Compressed XMP and ImageMagick's text count as hidden |
| WebP | the whole file was read, and each part is whole | A part that is cut off makes it false |

Another prefix and UTF-16 in both byte orders count as hidden. So does EXIF 0x4746 with another type or an impossible value, and 0x4749 without 0x4746. Damaged and stopped reads return before the flag is set. The maker note is the exception that the lead accepted, and the handoff names it.

Two places could still be missed. Neither blocks, because I know of no camera or common program that writes them:

- **A JPEG with its XMP between the frame and the pixels.** The standard allows APP1 there. The search ends at the frame and says "known". Going on to the start of the pixels would close it.
- **A TIFF whose packet has a type of more than one byte.** `value(entry, 1)` takes the count as bytes, so a packet stored as LONG is read to a quarter.

## The other questions

- **Who else reads `MetaKeys`.** The grid, the badges, progress and sorting use `rating`, the date and the size as before. Only the service uses `ratingKnown`, straight from the file, so a sidecar's rating can't get into it through the overlay.
- **The second look.** It can't loop: only the step from "the sidecar decides" to "it doesn't" asks for it, and its answer starts nothing. A newer key stays in front, and a sidecar that decides by then wins over the answer. An old rejection can still show after U if it was another program's and had no `xmpDM:pick`. The handoff says so.
- **Note 1** is solved: a sidecar of the other half that can't be read counts as "not known".
- **Note 2** is solved: the shared sidecar gets no 0 if the other half has stars of its own, and the bar shows them without the sign. One case stays and is in the handoff: a JPEG that is rejected inside needs a number.
- **Note 3** is solved: a sidecar that rejects with `pick="-1"` alone is enough.
- **Note 4** is solved, with a row in the tests and the new edit in the random ones.
- **Note 7** is solved: the two halves share a sidecar in the result and count once. The new text is right for formats that are never searched, too. The translations fit.
- **The split of `culling_large_ui`.** The three functions are spread over the two entries, none is left out, and each entry has its own results file. Both entries are limited to 300 s. Each step with the pairs has 80 s for its 2,000 sidecars, which is 40 ms for each.
- **Compile errors.** None found for GCC or MSVC, in the code or the tests.
- There are no fixed sleeps. The branch merges with `main` without a conflict. With `claude/raw-dates` only `CMakeLists.txt` conflicts, and `ratingKnown` stays false for what that branch reads.

## Not blocking

1. **The second look can't be stopped.** `lookInside()` passes no stop token, and each portion can bring some hundred photos. After a large U on CR3 files, the reading goes on after a change of folder, and closing waits a second for it and then leaves it behind. It gives way to the rows on screen and to a photo that is being opened. The folder's own token would end it.
2. **A pair counts as "many".** U on one half brings both halves, so the open photo is read with the folder's rank instead of first. Its stars can show a little later.
3. **A rejection that is only in EXIF, with an XMP packet that can't be searched.** The photo shows as rejected, but the service takes its rating as not known, so U writes no number that ends it. I know of no program that writes -1 there.
4. **The lists of formats** in the contract and under "Known limits" leave out GIF and BMP. They aren't searched either, so after U such a photo counts as not reviewed.

## Unverified

Everything that needs a run: compiling on both systems, every test, the fail-before evidence, whether 80 s for each step and 200 s for each entry hold on Windows, and the time that the second look takes after a large U on CR3 files. No real camera files were looked at.

# Second confirmation

**Verdict: APPROVED by reading.** It counts once `2934955148ce160099ead802d211c36b092e5a14` is built and its tests pass. That hadn't happened when this was written.

| | |
|---|---|
| Confirmed head | `2934955148ce160099ead802d211c36b092e5a14` |
| Scope | `git diff 26a1ed9c 29349551`, 8 files, by the same reader |
| Method | Reading only, and the log of the Linux run at `3b84c58d` (5 of 5 programs pass) |

## The tests up to 3b84c58d

- **`stepsGoOnWhileANewOrderIsRead` still proves the same.** Three photos are stepped to by name while the order's first read is held. The unfinished order then arrives by itself, the next step follows it (p4 to p3) while p6 is still held, and the whole order arrives without being asked for. If a step waited for the order, or didn't take the unfinished one, the test would fail. The number of reads is now exact, 2 instead of 6. So it also shows that the culling bar reads nothing twice.
- It no longer shows that several unread photos stand in the order of their names, or that the first two are read first. `aPartialOrderChangesOnceMore` and `photosAreReadInNameOrder` still do.
- The two corrections in `culling_controller` are right. A sidecar without any right counted as write-protected, and the check for "has 4 stars inside" still looked for the old stand-in bytes.

## Saving before the wait

- **Order at quitting.** The connection is a member before `sidecarService`, and slots run in the order in which they were connected. So it goes: position, tabs and clean end, then the service's wait, then the culling controller, then `app/main.cpp`. That last one and `~Private` find `recoveryFinalized` set and do nothing. The members that the save uses are declared before the connection, and the connection ends with the controller.
- **A locked settings file.** `close(1000)` waits up to a second. The marks don't lose it, because the service writes on its own thread meanwhile, and its five seconds start afterwards. If the second isn't enough, the save goes on trying on its own thread during the service's wait, which it couldn't before.
- **A sign-out during the wait** finds the state "clean", so the next start sees no crash. If the question at sign-out is answered with no, `aboutToQuit` doesn't come, and the state stays "dirty".
- **A real crash** still shows. Nothing writes "clean" before `aboutToQuit`. A crash during the wait for the marks itself counts as a clean end now. That is right for the window, and the journal has the unfinished writes for the next start.
- **The test** fails for its reason: without the connection, the state stays "dirty" until the drive's 15 s are over.

## The smaller points

- **The stop token.** The second look ends with its folder, and a stopped answer is dropped instead of counting as known. The new pass over the folder reads those photos, because a mark has always engaged it. The open photo is read without the token, so it isn't lost.
- **The open photo and its other half** go first, also when they come with many others.
- **GIF and BMP** are in both lists.
- **The comparison in `xmp_engine`** is strict now. It takes out one declaration, one pick and one `good` in that order, which is how `planOf()` and `addProperties()` write them, and then allows no difference but the rating.
- No compile error was found for GCC or MSVC.

## Not blocking, but before the gate

1. **`culling_pairs_ui` is close to its limit.** At `3b84c58d` on Linux, U and P for the 2,000 pairs took 70.5 s, and the limit for the step is 80 s. A slower drive or a busy machine turns it red without a fault in the code, and Windows hasn't been measured. Fewer pairs would do: 1,000 show the same and halve the time.
2. The branch has a conflict with today's `main` in `src/worker/main.cpp`. Its resolution is code and needs a reader.

## Unverified

Compiling this head, every test on it, all times on Windows, and a real sign-out on Windows while marks are being written.
