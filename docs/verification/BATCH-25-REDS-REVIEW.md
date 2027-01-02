# Review: the red tests of batch 25

- Reviewed: `claude/b25-reds`, `git diff b872b1673b189890bdb9622d48b5c4414a9a50ae 13414c38705793b28bace6e09a6f1947c4075691` (12 commits, 11 files: 9 test files, `ui/DeleteFlow.qml`, `ui/SettingsDialog.qml`). They go into `lead/integrate-25`, pull request 189.
- Reviewer: a fresh session that worked on none of it. Read only; nothing was built or run for this review.
- Compared with: the output of the run that was red (Linux, the files of `b872b167`), and the Windows run of batch 24 (`1d93593c`).

## Verdict

**APPROVED, on condition of the runs below.** No blocking finding. No log of `13414c38` existed when this was written, so that it compiles and passes is unverified.

The lead checks before the verdict counts:

| Where | Program | Rows |
| --- | --- | --- |
| both | `capability_ui` | `theKeyboardReachesEveryLine`. If it is red, its message now names the line, its height and the place of the page |
| both | `mark_filter_ui` | `rejectedPhotosGoThroughTheConfirmation`, `aPhotoThatStaysKeepsItsSidecar`, `theSwitchKeepsTheKeyboard`, `aSidecarThatGoesTakesItsRejectionAlong`, `theBarOfADetachedPhotoWaitsForTheQuestion` |
| both | `culling_controller` | `whatIsInsideShowsAgain`, both rows |
| both | `mark_filter` | `aRefreshKeepsWhatShows` |
| both | `command_handlers_ui` | `deleteSelectionShowsTheBlockedReason` |
| both | `path_writes` | `everyPlaceAsksOrHasAReason` |
| both | `folder_grid` | `gridKeysBeatRemappedShortcutsAndCommandsAreScoped` |
| both | `thumbnails` | `largePhotosAreDecodedAlone` |
| Windows only | `operation_journal_service` | `aCopyThatIsToBeCheckedStays(move, open in another program)`. Linux doesn't have this row, so a green Linux run says nothing about it |

## The two fixes in the app

**`ui/DeleteFlow.qml`, the number beside the switch.** Right, and nothing is deleted by it.

- The number is only in the label while the switch is off. While it is on, the label has no number.
- `starsLeft` is taken from each answer that was asked for with the switch off, and is emptied for each new request. So with the switch off and the list complete, it is the same answer as the list.
- It can be old only between switching off and the new list. Then `replanning` is true: the switch is dimmed, and `confirmPlan()` and `setWithStars()` return at once.
- What goes is `plannedPaths`, read once more in `onMarksSettled` before it starts. The number is not used there.
- With nothing left to switch, `photos` becomes 0 with the new answer, and the keyboard goes to Cancel as before. `switching` is read before both values change.

**`ui/SettingsDialog.qml`, Up after the last line.** Right. The log names neither the group nor the line, but the code leaves no other cause than a tall last line.

- For a line that fits the page, `scrollThrough()` returns false and `move()` gives the focus to the line before in the same call. So the red step needs a last line that is higher than the page, and an Up that only scrolls. The old code scrolled at most 0.7 of a page for each press, and the test allows 20 presses. The new branch brings the line back with one press from any distance, so it doesn't matter how far the page was scrolled.
- Bounds: both new branches run only when `item.height > flick.height`, so `bottom - flick.height` is at least `top`, and `top + flick.height` is at most the end of the content. Neither can leave the page.
- No endless loop: after either branch the line touches the page, so the next press takes the old way, scrolls through it and then leaves it.
- Large text and a small window are the case that it is for. Right to left changes nothing, because only heights are used.
- Page Up, Page Down and Home are not part of it: a line handles only Up and Down, before and after (see 3 below).

## The tests

None was loosened.

- **The name of the ratings file.** `p2.png.xmp` is what the app must write. `sidecarsOf()` gives `IMG.xmp` only to a RAW file and to JPEG, HEIF, AVIF and JPEG XL; a PNG is neither, since nobody could tell whose `IMG.xmp` is. No ratings are hidden: an `IMG.xmp` beside a PNG that is alone is read, and is written to if it is there (`choice.existing`), and the delete rule looks for both names (`sidecarKeysOf`). `culling_ui` expects the same names. `aSidecarThatGoesTakesItsRejectionAlong` keeps `p2.xmp` and so tests the other name.
- **Stars at once after a rejection.** Better for a person: there is no moment without stars. What was read inside counts as unknown again when the folder changes (`startFolder`), so an old value isn't shown as known. The row checks more than before (the stars are there, not that they are missing), and the old expectation has a row of its own, for a photo that was rejected from the start.
- **The folder tree.** The reason about drives shows while the list has the keys, or its menu is open. With the keys in the favourites or the address, the cursor of the list isn't what the person means. Then the command says to select items in the grid, and deletes nothing: the tree stays the pane that is meant (`actionPane`), so the grid's selection is never taken instead. The test now gives the list the keys, as a person does, and checks that the row is still the drive.
- **Two owners of Right.** The settings find every command that has the key (`KeyInput::owners`, `src/app/key_input.cpp:83`, goes through all of them), name them, and take it from each (`takeBinding`), so a person can still do what the test does. What the test is about, that the grid's own keys win, is unchanged.
- **`path_writes`.** Both are true. `executeDeletion` asks about the name of each target before it calls the backend, and `FilesThenSidecars` passes on that same target, unchanged, at all three places. In `instance_router_line.cpp` one `mkpath` became two lines with `mkdir`, for the same folders. The entry has a count, so a further place is still noticed.
- **`aRefreshKeepsWhatShows`.** `listed()` always emits `progressChanged` while the folder is being counted, so `began` can't miss it, and it can't be set by the reading before.
- **`largePhotosAreDecodedAlone`.** The wait doesn't hide two at once: a second one that is decoded keeps `active()` at 2 until the wait ends red, and the check that nothing else starts is still there.
- **The sidecar as a fourth row, and `detached`.** The grid lists every file, not only photos (`kindWanted` in `directory_entry_model.cpp`), so a sidecar that is there at the start is a row. `detached` belongs to the bar, and `cullingBar` is the name of the surface in it.

## "move, open in another program"

The change is right. `nameless` refused the name in `TemporaryCopy::place()` before the file was closed, so the other program never opened it, `reached` stayed false, and the source was never replaced. The Windows run shows this: its message is `CopyStays`, the one for a source that is still there.

What the app does in the case itself, by reading, for a move that is recorded, as in the test:

1. The copy is complete and has been saved to the drive before it is to get its name.
2. It can't be renamed while it is open, so it is closed. The other program opens it and lets nobody rename or remove it.
3. The name is refused after the wait. `takeBack()` looks at the source first. It has been replaced, so nothing is removed, and `keepCopy()` runs.
4. Both names are refused. `keepUnnamed()` makes the copy read-only, which the other program can't prevent, and gives up the right to remove it. The record says "unknown" and keeps the name. The message names the file.
5. The sweep leaves it alone for two separate reasons: it is read-only, and the record names it. Without a journal there is no sweep.
6. The next start finds the recorded copy and a source that isn't the one that was copied. It marks the copy again and leaves it.

If the source goes only while the app waits to remove the copy, `discard()` asks about the source again before each try, also in the destructor, and the copy is kept. If the app ends before it has marked the copy, the record is there from before, and the next start does the same.

So **the last complete copy is safe** in the case that the row is about, by reading. The row can fail for its reason: without the mark, `isMarked` and the sweep a day later would both notice. That Windows lets the app set the attribute while the file is open elsewhere is what the run has to show.

## Not blocking

1. `scrollThrough()` has a new branch for Down too (the page was scrolled up, away from a tall line). No test takes it.
2. `culling_controller_tests.cpp`, the comment "Nobody looks into a photo whose sidecar rejects it" is true for the folder's reading, but the open photo and compared ones are looked at (`follow()`, `show()`). The test is right, because it checks the photo that isn't open.
3. On the capability page no line handles Page Up, Page Down or Home. It was so before. For large text it would be a help; a row for later, not for this batch.

## Unverified

- Compiling and every run of `13414c38`, on both systems.
- The cause in `capability_ui` is shown by excluding the others, not from a log.
- Nothing was looked at on a screen.
