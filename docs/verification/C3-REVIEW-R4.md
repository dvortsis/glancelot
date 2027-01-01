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
