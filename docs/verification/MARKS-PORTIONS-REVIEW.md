# Review: one listing for the ratings of a folder (C2B)

**Verdict: CHANGES REQUIRED,** for one point. By reading; nothing was built or run for this review.

| | |
|---|---|
| Reviewed | `claude/marks-portions` at `1df1017170291a0709da857bdd554a9a39a674cf` (PR 204), and its handoff at the tip `f41e3bf832a2e5c7e913007b71a942494e23f01e` |
| Base | `5952c9a48b0dd92d66261bf9a43be44cd49d80ae`. A trial merge with `lead/integrate-27` (`4cfcb2cd`) has no conflict, and neither has one with `claude/small-jan2` |
| Compiled | On Linux at `1df10171`. Not yet on Windows |

## Blocking

**1. "Delete rejected photos" goes by the old listing when it is about 16 photos or fewer.**

The command reads the marks once more before its question and once more when it is confirmed (`CullingController::settle()`, `goOnSettling()`, `readAgain(one.paths)`). That read has no pass of its own. Up to `kFewPhotos` (16) photos, `readMarks()` asks with `Reuse::ForFew`, and `Worker::knows(folder, replaced)` now says yes for as long as the folder's `SidecarPass` and the helper process live, and nothing has ended the listing. The helper ends after 30 seconds without work, and the reads of the grid's rows keep it going (before this packet the limit was 2 seconds; `src/app/sidecar_service.cpp`, lines 177 to 180 and 557 to 567). So neither of the two reads lists the folder. Only from 17 photos on is there a new listing. The handoff says that the command "reads the marks with a new listing", and that is so only there. "Move picked photos" and the other commands by marks use the same read.

`stillTrue()` doesn't make up for it. It looks for the two sidecar names and not at who else has the photo's stem, and that decides whose `IMG.xmp` is:

1. A folder has `IMG.CR2` and `IMG.xmp` with a rejection. The pass lists it.
2. `IMG.NEF` arrives, and `IMG.xmp` may be about that one now. No watcher tells of it yet. On a drive without events the next look comes after 2 to 30 seconds (`fs_monitor.hpp`, `retryDelay`).
3. The person deletes the rejected photos. By the old listing `IMG.xmp` is still clearly the sidecar of `IMG.CR2`, both names agree, and `IMG.CR2` goes. A new listing says that the sidecar is ambiguous, and the photo stays.

It takes a rare moment, but this is the strict read before files go, and it must not rest on a listing that is as old as the pass.

To do: give this read a listing of its own whatever the number of photos, for example with a parameter of `SidecarService::read()` that leads to `Reuse::Never`. The rows of the grid keep the pass's listing. It costs one listing for each strict read, so two for a deletion: before the question and at its confirmation. Tests: a row of `aFolderIsListedOnce` with 16 rejected photos or fewer, where the second count is 2; and a row in which a second RAW file comes after the pass without a word, and the command leaves the photo out. Each with its fault. Correct the handoff's table and the sentence under "What can change during a pass".

## Not blocking

1. The check of kept marks (`kept_marks::check`, with `service.reader()`) has the same kind of read. What it then writes is checked again with a new listing, so nothing wrong is written to another photo's sidecar. The strict read would suit it, too.
2. A file that comes after the pass's listing and before the watcher's first look is never told of, because both of the watcher's lists have it. A later portion used to find it; now that photo shows as unmarked until the folder is read again. Single reads find it. The handoff's table could name this case beside the network drives.

## What was checked

- **A write.** It has its own thread, helper and `Reuse::Never`, and it asks with `halves`, which switches `pass` off in the helper as well. The comparison right before the replace is unchanged. `SidecarRule` still reads the folder itself, for the plan and before the sidecars go.
- **Changes of this app.** `Replaced::count()` is taken before the listing and compared for each portion, so a write during a listing makes it out of date.
- **The watcher.** `changed()` comes first in both functions, and a listing counts only if it began after it. One that was under way is made again.
- **Another folder.** A listing counts only for its own folder, on both sides of the pipe. A new reading has a new pass, so it never starts with an old listing. The pass is held weakly by the worker.
- **Cancelling.** Nothing more is sent, the helper stays, and the reader returns nothing, so half an answer is never taken for a whole one. A write has no such token.
- **What is gone.** A sidecar or a photo that the listing has wrong leads to one new listing for that portion, not one for each photo.
- **Memory.** The helper kept its listing before, too. It is one more flag for each name, at most a million names, and it ends with the helper.
- **Protocol 5.** An older helper answers "protocol" and ends. The marks are then unknown, never wrong. `sidecar_write` has a row for another version, and no test has a number of its own.
- **Files that are only online.** The listing looks at attributes only, and the viewer asks before it reads, as before.
- **The eleven faults** are aimed at the lines that they name, and the rows in the handoff's table are the ones that should turn red.
- No fixed sleep but the one in the helper process, which is marked, and no deadline under 10 seconds. The files are those that the handoff lists.

## Runs

Linux at `1df10171`, 26 of 29 green. The three red ones (`sidecar_move` `theJournalTellsACopyFromAMove`, `sidecar_default_ui` `whatGoesAlong(move, 300 photos, another file needs the last one)`, `mark_filter_ui` `aSidecarThatGoesTakesItsRejectionAlong`) are in tests that `3d44b86c` on the base repairs.

These have to be as follows, at the head that has the fix:

- **Green,** on Linux and Windows: all of `marks_portions` with the new rows, `culling_controller`, `culling_ui`, `culling_large_ui`, `culling_pairs_ui`, `culling_question_ui`, `mark_filter`, `sidecar_write`, `sidecar_tiles_ui`, `kept_marks`, `rating_badge_ui`, `diagnostics`, `fs_watch`, `path_writes`. Once `3d44b86c` is in, also `mark_filter_ui` on both, and `sidecar_move` and `sidecar_default_ui` on Linux.
- **Red,** in `marks_portions_fault_<n>`, and nothing else in that program:

| n | Red |
|---|---|
| 1 | `aFolderIsListedOnce` (both rows), `whatChangesBetweenTwoPortionsIsSeen(nothing)` |
| 2 | `whatChangesBetweenTwoPortionsIsSeen(this app writes a new sidecar)` |
| 3 | Linux: `theWatcherIsHeardDuringThePass(a new file, spelled in another way)`. Windows: nothing |
| 4 | `whatChangesBetweenTwoPortionsIsSeen(a sidecar goes, and nobody says so)` |
| 5 | `aPortionThatNobodyWaitsForEnds` |
| 6 | `aFolderIsListedOnce` (both rows), `aPassIsAboutItsOwnFolder` |
| 7, 8 | `onlyAPassGoesByTheListing` |
| 9 | `whatChangesBetweenTwoPortionsIsSeen(somebody else does, and the pass hears of it)`; on Linux also `theWatcherIsHeardDuringThePass(a new file, spelled in another way)` |
| 10 | `whatChangesBetweenTwoPortionsIsSeen(another folder is listed, with photos of the same names)` |
| 11 | `aPassIsAboutItsOwnFolder` |

  The fix needs a fault of its own, with its new rows red. `culling_question_ui_before` only measures.

## Unverified

Everything on Windows, a real network drive, and how much time the packet saves.
