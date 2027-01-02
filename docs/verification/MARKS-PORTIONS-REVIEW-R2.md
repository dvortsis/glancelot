# Review, round 2: one listing for the ratings of a folder (C2B)

**Verdict: APPROVED,** once the runs below are as listed. By reading; nothing was built or run for this review.

| | |
|---|---|
| Reviewed | `git diff 8f54b3b63b7db00496abc429449822efb21795a0 48e627e73f485815dc089282bc39fb83f7f47c32` of `claude/marks-portions` (PR 204). The code is in `18c1169cc42a3847ec61cfd697c8d8493cecedd2` |
| Before | `MARKS-PORTIONS-REVIEW.md` on `claude/review-two-jan2`, at `1df1017170291a0709da857bdd554a9a39a674cf`, with one blocking point |
| Compiled | Not yet at this head, on either system. This verdict doesn't count before that |
| Trial merges | No conflict with `lead/integrate-27` (`df2f4d59`), `main` (`52685144`) or `claude/marks-waiting` (`83e16388`, PR 206). The last one needs a line at the join, see point 1 |

## The blocking point is fixed

`CullingController::settle()` is the only way from marks to files: `DeleteFlow.qml` asks it for the question and again at the confirmation, `ShownPhotos.qml` for cut, copy and copying paths, and `TransferFlow.qml` for its plan. Its one read now passes `strict`. With that, `readMarks()` takes neither shortcut: not "few photos, and none has a sidecar", and not an earlier listing. It asks with `Reuse::Never`, so the helper gets `again: false` and lists the folder. That also holds for the rounds after a write of this app. More than 128 photos share the listing that their own read has made.

- What is read inside the photos after that is `ownRating`, which no sidecar has a part in. So the old listing doesn't come back that way.
- **It can't loop.** A new round of `settledWith()` needs a mark that is being written. A confirmation that finds other marks leads to a new question, and not to another read by itself.
- **It holds up the pass by one listing.** The reading thread takes it between two portions. Its listing then serves the pass, too. If it fails or takes longer than `listMs`, the photos count as unread and stay, as it was for more than 16 photos.
- New for 16 photos or fewer: if the helper doesn't run, or the folder can't be listed, they stay as well, also those without a sidecar. That is the safe side.

## The watcher's first look

- It always comes. It is a look of the watcher's own thread and needs no event of the drive; on a slow drive it comes later. `newFolder` stays with the observation when two are joined, and it is read before the check of the scope, so a step to another photo doesn't lose it.
- It costs at most one listing for each folder that is opened. If it is about the folder before, the pass of the new one lists once more, and nothing else happens.
- The order is right. What came before the look is found by the listing after it, and of what comes later the watcher tells.

## Two lines without a test

That is acceptable for both.

- **The check of kept marks passes `strict`.** What it then writes gets a listing of its own, but a mark that it takes for saved or overruled goes from the file of kept marks without another look. There only `strict` keeps an old listing out. By reading, the line is right, and the case is rare. A test needs a controller with a store for kept marks, a pass over the same folder and a second RAW file, so about as much as `aSecondRawFileKeepsThePhotoWhereItIs` and a store. Worth adding where the store is set up already, in the tests of PR 206.
- **The viewer calls `watchBegan()`.** Without it some photos show as unmarked until the folder is read again, and no file is at risk. A test through the viewer would have to hold both the first look and a second portion of more than 256 photos, which isn't cheap.

## Not blocking

1. **For the join with PR 206:** its `lookAtWaiting()` has a second `kept_marks::check()` with `service.reader()`. Git joins the two branches without a word, and that line then goes by the pass's listing. Its answer takes marks out of the file of kept marks, so it should be `service.reader({}, true)` there, too.
2. `reader(…, true)` still answers 16 photos or fewer without a listing when none seems to have a sidecar. The handoff's reason is that the check runs at the start, but at this head it runs only when the person presses Save. The exception isn't quite harmless: on Linux, `isThere()` knows only `.xmp` and `.XMP`. With an `IMG.Xmp` that has a newer mark, the check hears of no sidecar and can say "write", and the write then finds that file and changes it. The journal keeps the earlier content. That is rare, and it was so before this fix. Without the exception for `strict` it is gone, for one listing at a press of Save.
3. After the first look, the next listing can be made by a strict read or by a row of the grid. Such a listing doesn't say what kind each file is, so the rest of the pass asks the drive about every photo again (decision 5 in the handoff). In a large folder the first look mostly ends during the pass, so this is no longer rare. `resolveAll()` could always note the kinds: on ordinary drives they come with the names.
4. The handoff's table says "none of their own" for the grid's rows. If the first look ends after the pass, the next row with a sidecar lists the folder once.

## Tests

- Each new row can fail for the reason that it names. The fault patch applies to this head, and faults 12 and 13 are aimed at `strict()` and `watchBegan()`.
- `aSecondRawFileKeepsThePhotoWhereItIs` has the names of the sidecars as they were, so only a new listing can find the second RAW file.
- No fixed sleep and no deadline under 10 seconds are added. I found nothing that wouldn't compile. The files are those of the handoff's list; the lead has agreed to the line in `viewer_controller.cpp`.

## Runs that have to be so

At `48e627e73f485815dc089282bc39fb83f7f47c32`:

- **Green, Linux:** all 29 programs of the handoff, with no exception. `sidecar_move`, `sidecar_default_ui` and `mark_filter_ui` were red before, and this head has their repair (`3d44b86c`).
- **Green, Windows:** `marks_portions`, `culling_controller`, `culling_ui`, `culling_large_ui`, `culling_pairs_ui`, `culling_question_ui`, `mark_filter`, `mark_filter_ui`, `sidecar_write`, `sidecar_tiles_ui`, `kept_marks`, `rating_badge_ui`, `diagnostics`, `fs_watch`, `path_writes`.
- **Red, in `marks_portions_fault_<n>`,** and nothing else in that program:

| n | Red |
|---|---|
| 1 | `aFolderIsListedOnce` (all three rows), `whatChangesBetweenTwoPortionsIsSeen(nothing)` |
| 2 | `whatChangesBetweenTwoPortionsIsSeen(this app writes a new sidecar)` |
| 3 | Linux: `theWatcherIsHeardDuringThePass(a new file, spelled in another way)`. Windows: nothing |
| 4 | `whatChangesBetweenTwoPortionsIsSeen(a sidecar goes, and nobody says so)` |
| 5 | `aPortionThatNobodyWaitsForEnds` |
| 6 | `aFolderIsListedOnce` (all three rows), `aPassIsAboutItsOwnFolder`, `aStrictReaderListsTheFolderItself` |
| 7, 8 | `onlyAPassGoesByTheListing` |
| 9 | `whatChangesBetweenTwoPortionsIsSeen(somebody else does, and the pass hears of it)`, `whatCameBeforeTheWatcherIsFound`; on Linux also `theWatcherIsHeardDuringThePass(a new file, spelled in another way)` |
| 10 | `whatChangesBetweenTwoPortionsIsSeen(another folder is listed, with photos of the same names)` |
| 11 | `aPassIsAboutItsOwnFolder` |
| 12 | `aFolderIsListedOnce(700 photos, 10 of them rejected)` and not its other rows, `aSecondRawFileKeepsThePhotoWhereItIs`, `aStrictReaderListsTheFolderItself` |
| 13 | `whatCameBeforeTheWatcherIsFound` |

  For this fix, 12 and 13 decide. `culling_question_ui` is green in the same run. `culling_question_ui_before` only measures.

## Unverified

Everything that a run would show, a real network drive, and how much time the packet saves.
