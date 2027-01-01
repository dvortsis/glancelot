# C3 review, fourth round: the rules for a changed folder (PR 156 and PR 157)

| Part | Reviewed | Verdict |
|---|---|---|
| 1, `claude/c3` (PR 156) | `git diff 08e2a886 3627056fd2e5b9108ab83803cb0757d083605847`, `compare_follow.{hpp,cpp}` as a whole, `folderChanged` and its callers | **CHANGES REQUIRED**: two points block, each a condition of one line |
| 2, `claude/c3-view` (PR 157) | the merge `904a4680` and everything else since `b024563f`, head `b5f0698c6d7c112252f274d1a1be7a6d9b155622` | **APPROVED** for the merge only. The head contains part 1, so it can't land before part 1's fix is merged in |

- **Reviewer:** a fresh-context Opus subagent that implemented none of this packet and wrote none of its reviews.
- **Against:** [C3-REVIEW-R3.md](https://github.com/dvortsis/glancelot/blob/claude/review-c3-r3/docs/verification/C3-REVIEW-R3.md) and the handoff on `claude/c3-view`.
- **How:** by reading, and with a copy of `follow()` in Python. All 75 rows of the packet's table pass in that copy. Then it got random folders: renames, replaced and saved files, hard links, cut and failed listings, renames by the app, and reads at any moment between two listings. Nothing of the app was built or run. Both blocking points were traced in the C++ afterwards.

Line numbers are those of `3627056f`.

**The promise:** after each report, each pane's name (`activePath`) and its picture belong to the same file, or the pane reads again, or it says that the photo is gone.

**Result:** where the worker can prove what it read (NTFS, Linux with creation times), the promise was checked after every report in 40,000 random runs for each system without cut listings. No pane had a wrong photo. One run on each system left a pane ready under a name that no file had (point 1 below). The three points of the third round are solved. The two points below are about photos for which the worker has no proof: on FAT cards, on some network drives, and hard-linked files on any drive.

## Blocking, part 1

### R4-1. A pane keeps the file that it was to read, also when it read another one

`src/app/compare_controller.cpp:388`. `folderChanged` tells the new request which file the listing had under the name. When the picture arrives, `give` forgets that file only if the worker has proven that it read another one. Without a proof the expected file stays, although nobody knows whether it is the one in the picture. `follow()` then trusts it (`compare_follow.cpp:27`).

On a FAT card, with `b` compared:

| Step | What happens |
|---|---|
| 1 | Another program saves `b`. The report says so, and the pane is to read `b` again. Its file is now the one with the number 2 |
| 2 | Before the worker opens it, the program renames `b` to `d` and `a` to `b` |
| 3 | The worker reads `b`. That is the photo that was `a` |
| 4 | The next report finds number 2 under `d`, with the same size and time. The pane follows |

The pane is called `d` and shows the photo that is called `b` now. All later reports agree with that, so it lasts as long as the comparison. Delete, Rename, Cut and Export take a photo that nobody sees. No cut listing is needed. The same happens on NTFS if the file that takes the name has a second hard link.

Fix: with the first picture of a request, forget the file also when there is no proof:

```cpp
if ((isProven(contents) || !job->shown) && !wasReadFrom(contents, job->file)) job->file = {};
```

The next two equal listings say again which file it is, as after the start. Only with the first picture, because a later one with more detail is known to be of the same contents. `tests/compare_follow_tests.cpp:174` copies this line and has to change with it.

Test: the table can't show this yet, because its worker always reads the file that the listing has. Let a row name another file that is read after a `*`, or hold the worker back in a test of the controller.

### R4-2. Without a proof, a photo that is replaced behind a cut or failed listing stays

`src/app/compare_follow.cpp:85`. If the last listing didn't have the name, a photo under it now counts as new only if that listing was complete. A pane with a proof, or with a file that two listings have agreed on, gets its answer earlier. The others keep their picture:

| System | Pane | Listings | Answers | Should be |
|---|---|---|---|---|
| fat, share | `a:1 b:2` | `a:1 b:2`, `a:1 ...`, `a:1 b:5`, `a:1 b:5` | `a b`, `a b`, `a b` | `a b`, `a b*`, `a b` |
| ntfs, `b` with a second hard link | `a:1 b:2&` | `a:1 b:2&`, `a:1 ...`, `a:1 b:5` | `a b`, `a b` | `a b`, `a b*` |

The pane shows the old photo under the name of the new one. The report after that takes the new file as the pane's own, so it stays wrong. It needs a listing that fails or is cut before two good ones in a row have shown the photo. That is the time right after each step, up to 2 s, or up to 30 s on a drive that can't be watched. R4-1's fix makes this state a little more frequent, so both belong together.

The packet's row "replaced behind a cut: fat" gives the pane two good listings first and so misses it. The handoff's limits name only a photo that is replaced before the first listing. They also say that a replaced photo is read again after a cut listing.

Fix: leave the condition out.

```cpp
const bool changed = look.was ? look.was->revision != look.now->revision : before != nullptr;
```

A pane gets here only if nobody knows its file, so reading once more when the name appears is right. All 75 rows still pass in the copy, "a listing that is cut before its name" included. Rows to add: the two above.

It also closes a very rare case with a proof: a picture that was read again because it fitted no listing, then a failed listing, then another photo in its place (3 of 10,000 runs without a first listing).

With both fixes and that of point 1, random runs that began with a listing, 5,000 for each system and kind, ended with a wrong photo only where two files have the same size and time and can't be told apart, and once on FAT, when the app renamed photos while another program changed the same names and older listings came late.

## Not blocking, part 1

1. **A photo that is gone isn't always called gone** (`compare_follow.cpp:82`). Pane `b:2`, listings `none`, `a:1 ...`, `a:1`: the pane stays ready under a name that no file has, because "gone" is only asked for if there was no listing before. Without a proof it also happens for `none`, `a:1`. No command reaches a wrong file, and a new photo under that name is read. Fix for the first case: `(look.now || after.complete)`. All rows still pass.
2. **Drives that give other numbers at each look.** See the question below. The handoff's limit should say that the panes go blank each time and that a slow photo may never appear.
3. **A pane that failed stays so if its photo was away only between two listings.** Its file is known and unchanged, so the answer is "keep". "Try again" works.
4. **Windows with a server that uses file numbers again.** There the same number, size and time are enough, whatever the creation time. A new file with all three the same would be taken for the old one. Very rare; a line in the limits is enough.
5. `aPhotoReplacedBeforeTheFirstListingIsReadAgain` also passes if its gate doesn't hold the listing back, for example because Windows spells the temporary folder differently (`tests/compare_panes_tests.cpp:1268`). `QVERIFY(!desk.listed)` before the gate opens makes sure.

## The third review's points

| Point | Result |
|---|---|
| R3-1, the creation time that travels on Windows | **Solved.** Chains, swaps and cycles of three are followed. The fix is stricter than asked: size and time count only where the file system keeps a time of change. That is right, because it keeps out FAT, whose numbers are only places in the folder. A new file with the creation time of the name's earlier owner has another number on NTFS and is read again |
| R3-2, the row that couldn't pass | **Solved.** `b>d`, `a>b` is possible on both systems and has the open photo in it |
| R3-3, a picture that fits no listing | **Solved** where there is a proof. Read again once for each picture, then quiet |
| Two panes with the same photo after the app's rename | Solved, if the other pane shows its photo already |
| A failed pane after a cut listing | Solved |

## My cases and the test's table

Written down before reading the test. Covered there: nothing changes, saved again, chains, swap and back, one takes the place of another one that is compared too, replaced in place also with the same size and time, renamed and saved, gone and back, a number that is used again, a second hard link that is renamed, a pane on its way, a failed pane, cut listings, the first listing, the app's own rename with up to three older listings, FAT, shares, other numbers each time, a new file with the old creation time.

Missing:

| Case | Result in the copy |
|---|---|
| The worker reads another file than the listing had | wrong, R4-1 |
| No proof, and a cut or failed listing before the file is known | wrong, R4-2 |
| A hard-linked photo that is replaced behind a cut | wrong, R4-2 |
| Gone after a first listing that was cut | not said, point 1 |
| A cycle of three, both systems | right |
| The app has renamed a photo, and another one has its old name in the same listing | right |
| Linux without creation times | nothing is followed, and what changed is read again. A new file with the same number, size and time isn't noticed |
| An empty listing that failed | like a cut one |
| A pane whose photo is gone, and the new file with its name is replaced again | right by reading: it reads again |
| A new name that differs only in upper and lower case, on Windows | right by reading: the spelling changes, the picture stays |

Two reports during one step are right: the new request has no file yet and takes it from the listing. Files with the same size and time that change places on a drive without numbers can't be told apart, and on FAT only if their creation times differ. That is known.

## Does reading again flicker, or go on without end?

On a drive that gives other numbers at each look: yes, both.

- The watcher reports at every look, also when nothing has changed: every 2 s, up to 30 s apart if the drive can't be watched. Each time the revisions differ, so each pane is read again. `readAgain` doesn't limit that, because it covers only the pictures that fit no listing while the listings agree.
- Each time the pane goes blank, and the zoom starts again from the whole photo (`CompareSession::setCandidate` empties it first).
- A pane that is still loading is asked again too, and its worker is stopped. A photo that takes longer to open than the time between two looks never appears.

Each report starts one read for each pane at most, and no wrong photo stays. So this doesn't block, and the limit is named. If such drives matter: under the same name, the same creation time, size, time and time of change (not 0) could count as the same file, whatever its number.

On all other drives it ends. A picture that fits no listing is read again once.

The accepted limit, a photo that takes another one's name and is saved again before the report, behaves as described: the pane says that it is gone, or reads what has the name now.

## Part 2

- The merge `904a4680` had one conflict, the include lines of `src/app/compare_controller.cpp`. `QUrl` stays, because `place()` needs it. `QSet` goes, because nothing in that file uses it any more. That is right.
- The merges `1afb0789` and `647e4151` had no conflict.
- From `b024563f` to `b5f0698c`, the code changes are line for line those of part 1. The only other change is `docs/handoff/C3-HANDOFF.md`.

## Compile errors

None found by reading, for GCC and MSVC: the structs with a base that are filled with braces, the new file in `cmake/ViewerSources.cmake` and in the test's own list, the includes that moved, and the Windows lines in `namesAndPicturesStayTogether`. No fixed sleeps without a reason and no deadline under 10 s for a condition.

## Unverified

Everything that needs a build or a run, on both systems. That FAT and exFAT report no time of change on Windows, and that they keep a file's number when it is renamed, is taken from the packet and wasn't tried.

---

# Confirmation

| Part | Reviewed | Verdict |
|---|---|---|
| 1, `claude/c3` (PR 156) | `git diff 3627056f ed502fea3905bccf3d1bc8a0f1368eb10ad55dfa` | **CHANGES REQUIRED**: R4-2 is solved, R4-1 is solved as it was described, but one way to the same wrong name is left. One condition closes it |
| 2, `claude/c3-view` (PR 157) | `b5f0698c..620aadf3c97d45bdcdcb406442f7cd6d93e212a9` | **APPROVED** for the merge only. `46694c98` had no conflict, its code is line for line that of part 1, and after it only the handoff changed. It waits for part 1 |

Same reviewer, by reading, and with the new `follow()`, `fileRead()`, the table and the stories in the Python copy. All 120 rows pass there, and so do the 200 stories for each of the seven drives, with the same random numbers as in the test. With 1,500 stories for each drive nothing was wrong either. Nothing of the app was built or run. Line numbers are those of `ed502fea`.

## Blocking: R4-1, what is left

A listing takes time, and the worker can open a photo while one is being made. Then the first listing that a pane hears after its picture is older than the picture. Without a proof the pane learns its file from just that listing (`compare_follow.cpp:50`, `stayed`). On a FAT card:

| Step | What happens | Pane |
|---|---|---|
| 1 | The last listing has `a:1 b:2`. The next one is being made and has looked at `b` already | `b` is on its way |
| 2 | Another program renames `b` to `d` and `a` to `b`. Then the worker opens `b`: the photo that was `a` | `b` shows photo 1 |
| 3 | The listing arrives: `a:1 b:2`. Both listings agree, so the pane takes file 2 as its own | `b` shows photo 1 |
| 4 | The next one has `b:1 d:2` | follows: **`d` shows photo 1** |

All later listings agree with that, so it lasts, and a command on `d` takes a photo that nobody sees. The window is as long as a listing of the card takes. My fix for R4-1 in the review above had the same gap.

Fix, `compare_follow.cpp:104`: a picture goes along to a new name only with a proof. Without one, the pane reads the photo under its new name.

```cpp
answer.what = unchanged && pane.shown && isProven(pane.contents) ? Answer::Follow : Answer::Read;
```

That ends this kind of error and not only this case: whatever a pane without a proof has learned wrongly, it then only reads once more. The price is a short blank when a photo on a FAT card gets a new name. In the copy, 1,500 stories for each drive with listings that are heard later than they are made end with a wrong photo twice on FAT without the line, and never with it.

What changes in the test: "fat: renamed" becomes `a b>c*`, "fat: the worker finds the photo of another pane" becomes `a>b* b!`, and `followed > 0` holds only for NTFS and Linux (`compare_follow_tests.cpp:497`). To add: the four steps above, with a picture that is read between two listings, or stories in which a listing is made first and heard later. Two sentences of the handoff change too: what two equal listings mean, and the limit for FAT.

## The five questions

**1. Drives with changing numbers.** The rule is right, and the flicker without end is gone.

| Case | Result |
|---|---|
| One file in the folder | Right where there is a time of change: two files never share name, size and all times |
| Everything replaced at once | The same. On FAT, which has no time of change, files with the same size, time and creation time would count as the old ones, and the old pictures would stay. Not blocking, because it has to be the whole folder. Simple to avoid: `return a.changed && a == b;` in `sameButNumber`. All 120 rows still pass |
| A cut listing | Right. What is in both listings decides |
| A listing that fails | One read for each pane at the next good listing, then quiet |
| From one state to the other | Quiet when the numbers begin to change. One read for each pane when a number comes back that another file had just before. The handoff names it |

**2. "Once".** It holds for good listings: a pane on its way without a proof, a pane shown before the first listing and a picture that fits no listing each get one more read, then it is quiet. After a listing that failed or was cut before the name, a pane that hasn't learned its file reads once more. So on a drive where every second listing fails, it goes blank at every second one. That is rare, and no wrong photo stays.

**3. Gone, and nobody knew the file.** It stays gone until a file has its name again. Then the pane reads it, whether it is the same photo or another one. If the photo comes back under another name, the pane can't know it and stays gone. That is right. The entry without a number, size or time can't match a real file, also not on drives without numbers.

On FAT, a pane can say "gone" for a moment after the app has renamed its photo, if that happens before two listings have shown it: older listings don't have the new name. The next one brings it back.

**4. `anyStory`.** It checks the promise itself. The stories keep their own account of which file has which name, and compare it with the picture after each listing. They ask `follow()` for nothing but its answers. With the old `follow()` they fail on every drive, in 30 to 186 of 200 stories. With the old `fileRead` only one story fails (FAT, seed 45), but the table has rows for that. `carryOut` is a copy of what the controller does, so the controller itself isn't checked here.

What it leaves out isn't all unnoticeable, as the comment says (`compare_follow_tests.cpp:89`):

- A listing that is heard later than it was made exists only after a rename by the app and only with a proof (`:219`). That is the point above.
- A file that leaves its name and comes back between two listings can be noticed with a proof, and the code does notice it. In my runs no wrong photo lasted. For a moment, up to two listings after a rename by the app, a pane can have a name that another file has taken. The third review accepted that.
- Without a proof, the same case can't be noticed in practice.
- Two photos with the same size and time: the table has the cases that can be told apart.

The comment should say so. The stories don't have to cover it, apart from the first line.

**5. Two renames by the app within about two seconds.** Confirmed. The pane has the name in between until the next listing, and no file has that name, because the app has just given it up. Delete and Rename find no file, and a copied path leads nowhere. The only exception: somebody gives that name to another photo in the same two seconds. Then a command takes that one. Add that to the limit's sentence.

## Compile errors

None found by reading, for GCC and MSVC. The new includes, the class with the stories, the conditional expressions and the loop over `m_jobs` in `lose` are right.

## Unverified

Everything that needs a build or a run, as above.

# Second confirmation

| Part | Reviewed | Verdict |
|---|---|---|
| 1, `claude/c3` (PR 156) | `git diff ed502fea c5994feb3bd3467f54389042f6d835ff58affcd1` | **CHANGES REQUIRED**: R4-1 is solved. One of the removals goes too far: `numbersChange` has to come back |
| 2, `claude/c3-view` (PR 157) | `620aadf3..15b1981738a651db232dce889afb67d75c579b85` | **APPROVED** for the merge only. `09c0d9c8` had no conflict, its code is line for line that of part 1, and after it only the handoff changed. It waits for part 1 |

Same reviewer, by reading, and with the new code, table and stories in the Python copy. Nothing of the app was built or run. Line numbers are those of `c5994feb`.

## Blocking: R4-3, a photo under the name of another one on a FAT card in Linux

`isUnchanged` (`compare_follow.cpp:26`) ignores the file number wherever there is a time of change. It takes for granted that this time tells two files apart. On FAT under Linux it doesn't. The kernel's `vfat` fills it from the time of the contents, in steps of two seconds, and a rename leaves the file's own time alone (Linux 6.8, `fs/fat/inode.c` and `fs/fat/namei_vfat.c`). There only the number tells two photos of a burst apart, if they have the same size, time and creation time. Uncompressed raw files can have that.

`a` and `b` are such photos, both are compared, and the worker has proven both:

| Another program | Right | `c5994feb` |
|---|---|---|
| Lets them change places | `a>b b>a` | `a b`: **both show the other one's photo** |
| Moves the numbers up: `b` to `c`, `a` to `b` | `a>b b>c` | `a>b b`: **the second pane says `b` and shows `c`** |
| Moves `a` over `b` | `a>b`, and the other pane says that its photo is gone | `a>b b`: **the second pane shows a photo that is gone** |

It lasts, because the pane takes the other file's number and writes a new proof with it (`:118`). A command on that name takes a photo that nobody sees. At `ed502fea` all three were right: a number that another file had before made the numbers count.

My first confirmation said that two files never share name, size and all times where there is a time of change. That was wrong for this drive.

Fix: take `numbersChange` and `same` back as they were at `ed502fea`, and keep what is new, the condition on the time of change:

```cpp
bool sameButNumber(Revision a, const Revision& b) {
    if (!a.changed) return false;
    a.object = b.object;
    return a == b;
}
```

In the copy, all 124 rows pass with it, the three cases above are right, and 3,000 stories for each of the seven drives end as they do now.

To add: rows for the three cases, with a system whose time of change is the time of the contents and whose creation times are equal. The handoff says that FAT keeps no time of change. That holds for Windows only.

Left after that, and not blocking: if the listing before was cut and didn't have the other photo, its number still looks new. That was so at `ed502fea` too, and it needs photos that are alike in everything. One sentence in the limits is enough.

## The questions

**1. `fileRead` keeps the expected file without a proof.** Right. If the worker found another photo, the next listing that is newer than the picture doesn't fit the expected file, and the pane reads again. No wrong photo lasted in the stories. In rare cases on FAT, when another program and the app both rename within the same seconds, the pane can go on with another photo than the one that was chosen. Name and picture agree then.

**2. `unplaced` is gone.** Right. A picture with a proof that fits no listing is read once more, and then the pane is quiet.

**3. Changing numbers and no time of change.** Yes: the panes go blank and read again at every listing, and a photo that takes longer than the time between two listings may never appear. No wrong photo comes of it, and the handoff names it. I know of no such drive. To ignore the number there as well would be worse: on FAT in Windows it is often all that tells two photos of a burst apart. Not blocking. Whether an exFAT card in Windows keeps its numbers is unverified. Comparing two photos on one for ten seconds would show it: they must not blink.

**4. "fat: the worker finds the photo of another pane".** `a>b* b>d*`, then `b d`, is right, and better than my `b!`. The second pane was to show file 2. That is called `d` now, and the pane reads it there.

**5. The test.** All 78 `row` lines, 124 rows, pass in the copy. So do the 200 stories for each of the seven drives, `followed` and `readOther` included. The tests can fail:

| Taken back | Rows that fail | Stories that fail |
|---|---|---|
| The proof for a new name | 4, all on FAT | 3 of 200 on FAT |
| `fileRead` as at `ed502fea` | 2, both on FAT | None |
| Ignoring the number | 4, all with changing numbers | 183 of 200 with changing numbers |

With 20,000 stories for each drive, only FAT had any that fail: 10, the first with seed 843. In the two that I read, another file with the same number and creation time takes the old name just after the app has renamed a photo. The pane waits for up to two more listings then, as after every rename by the app. Without the checks in between, 10,000 stories for each drive end right. That is not blocking, but with more than 842 seeds the test would fail on FAT.

## Not blocking: one sentence of the handoff

"Where the worker can prove nothing, the panes read again after a listing that failed" no longer holds. Now that the expected file is kept, such a pane reads at most once more, and a drive where every second listing fails doesn't make it blink. The sentence fits drives with changing numbers instead: there a proof never fits, and a pane reads again after each listing that failed.

## Compile errors

None found by reading, for GCC and MSVC.

## Unverified

Everything that needs a build or a run, and a real FAT card in Linux. What its time of change does is from the kernel's source.

# Third confirmation

| Part | Reviewed | Verdict |
|---|---|---|
| 1, `claude/c3` (PR 156) | `git diff c5994feb ec40a057f83723f2400a2107f1a717d67f30de68` | **APPROVED**. R4-3 is solved, and nothing blocking is left |
| 2, `claude/c3-view` (PR 157) | `15b19817..dbc59da7c6f751f6658937186906fc96bdb05aaa` | **APPROVED**: the merge `dcb84d0e` had no conflict, its code is line for line that of part 1, and after it only the handoff changed |

Same reviewer, by reading, and with the new code, table and stories in the Python copy. Nothing of the app was built or run.

- **`numbersChange` and `same`** are word for word those of `ed502fea`, and they are used in the same two places.
- **The new line is right.** `sameButNumber` says no where there is no time of change, so on FAT in Windows the number always counts. What `c5994feb` brought besides is still there: a picture goes along only with a proof, and `fileRead` keeps the expected file.
- **The rows.** All 82 `row` lines, 128 rows, pass in the copy. The three for "vfat" fail with the rule of `c5994feb`. "fat: all numbers are other ones" fails without the new line. The "vfat" drive is made as it should be: its time of change is that of the contents, and all creation times are equal.
- **The stories.** The 200 of the test pass for each of the seven drives, `followed` and `readOther` included. With 3,000 for each drive, only the two on FAT from the second confirmation (seeds 843 and 1444) fail. No wrong photo lasted in 5,000 for each drive that were checked only at their end. The stories don't have the "vfat" drive.
- **The handoff** now has both points from the second confirmation: what a failed listing does, and the limit after a listing that was cut off.

No compile errors found by reading, for GCC and MSVC. Unverified: everything that needs a build or a run, a real FAT card in Linux, and whether an exFAT card in Windows keeps its file numbers.
