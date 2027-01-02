# Review of the merge in integration batch 17

**Verdict: APPROVED,** with the fixes in `c1ac7a03` and `4b14e5ba`. The first version of this review said that nothing had to change. That was wrong: it missed a line that only Windows compiles, and the Windows build stopped there. See "Code that only Windows compiles".

| | |
| --- | --- |
| Merge | `e89b3220`, parents `52a48aa3` (with PR 114, LONG-PATHS part 2) and `afdcad60` (PR 123, STEP-WITHOUT-LISTING), merge base `e252d4f1` |
| Build lines | `e2a2b5fc` |
| Scope | The conflict resolution, what both packets change together, and the build lines. The packets themselves have their own reviews |
| Method | Reading only: `git show --remerge-diff e89b3220`, the diffs of both parents, and the merged files. Nothing was built or run for this review |

## The two edits by hand

The remerge diff shows these two places and no others. Both are the resolution that `STEP-WITHOUT-LISTING-REVIEW-R2.md` describes.

| Place | Result | Why it is right |
| --- | --- | --- |
| `entries()`, `src/core/navigation.cpp` | `needsOtherForm(directory)` from PR 114, and the iterator options that depend on `failed` from PR 123 | A long folder gets its entries back in the ordinary form, and a folder that can't be read is still told from an empty one |
| `nextImage()`, `src/app/fs_monitor.hpp` | `canBeWatched=watchable(latest.image)` | A photo with a very long path counts as one that can't be watched, as in the full look. With the old condition alone, each step to such a photo would have reported missing coverage |

## What merged without a conflict

Both packets change four files: `fs_monitor.hpp`, `metadata_keys.cpp`, `viewer_controller.cpp` and `navigation.cpp`. No problem found.

- **`lookAt()` and `folderStamp()`** give Windows the path through `systemPath()`, so they take PR 114's longer reach without a change. A photo at a long path is found, and isn't taken for a deleted one.
- **`open()` with `Unknown`:** the file is opened through `systemPath()` and `takeWith()` looks at it the same way, so the two agree on a long path. `refresh()` still refuses `Unknown`.
- **Paths in the order:** `entries()` rebuilds each path from the folder and the name, so no `\\?\` form gets into an order, where paths are compared.
- **`relistPause()`** and the code for pauses and settling handle no paths.
- **Watcher:** the full look removes paths that can't be watched before it works out `folderCoverage`, so `nextImage()` gets the right value. A folder that can't be watched isn't `covered`, so its regular look isn't put off.
- **`metadata_keys.cpp` and `viewer_controller.cpp`:** the changes of the two packets don't depend on each other.
- **Removed helper:** nothing in `src`, `app`, `include` or `tests` uses `ambiguousEnd()`, which PR 114 removed.
- **`path_writes`** lists every place in the sources that writes by path. A search with its own pattern finds no such line among those that PRs 121, 122 and 123 add to or remove from `src` and `app`, so its counts should still hold.

## Build lines in `e2a2b5fc`

| Handoff | Asked for | Result |
| --- | --- | --- |
| STEP-WITHOUT-LISTING | `cmake/StepWithoutListingTests.cmake` after `MetaRolesTests.cmake` | As asked |
| RATING-BADGE | `ui/RatingBadge.qml` in the QML module; `cmake/RatingBadgeTests.cmake` after `GifClearPixelsTests.cmake` | As asked |
| ABOUT-PAGE | `cmake/AboutPageTests.cmake` after `DialogFrameTests.cmake` and before `glancelot_attach_recovery_consumers()`; the two licence files in the Dockerfile's build stage after `COPY tools tools` | As asked |

`.dockerignore` doesn't leave out the licence files. The include for LONG-PATHS was there already.

## Not verified

- The batch's Linux run was still queued when this review was requested, and its result isn't part of this review.
- Long paths behave differently only on Windows, so the Windows gate has to show it. `long_paths` opens photos at long paths, which now runs through PR 123's order, and it watches one such photo. No test steps from one photo to the next in such a folder, so `lookAt()` on a step and `nextImage()` with a long path were checked by reading only. A test for that would be a good follow-up; it isn't a reason to hold the batch.
- ABOUT-PAGE's handoff says that its fixes after the review were neither built nor tested. This batch's runs may be the first to do so.

## Code that only Windows compiles

Added after the Windows gate stopped at `96c8ea1f`. `tests/long_paths_tests.cpp` (PR 114) called `files.at(0)`, and `SharedFiles` (PR 123) has no `at()`. Again by reading only, at `c1ac7a03`.

**The fix is right.** `git diff 96c8ea1f c1ac7a03` changes that one line to `files[0]`. `[0]` isn't range-checked, but the list can't be empty there: the line before it ends the test unless `open()` succeeded, and `open()` succeeds only with the photo in the order. It is the only photo in that folder, so it is at 0.

**What the stopped build shows.** Its log has 1,529 of 1,680 steps and this one error.

- MSVC compiled every source file in `src` and `app` in at least one target, with the headers they use. That includes all their Windows branches.
- It read `long_paths_tests.cpp` to the end and reported nothing else in it.
- `long_paths_ui_tests.cpp`, which only Windows builds, compiled.
- Two of the packet tests, `rating_badge_ui` and `about_page_ui`, compiled as well.

**What it didn't reach,** and what reading shows:

| File | Result |
| --- | --- |
| `long_paths_journal_tests.cpp` | The main risk: almost all of it is for Windows only, and no compiler had seen it. Each call into the journal, `mutation_journal`, `copy_safety`, `readTarget`, the services and the test header matches its declaration after batch 16. No problem found |
| `step_without_listing_tests.cpp` | Built on Windows earlier in PR 123, at `f52c15a9`. Read in full, with the parts added since. No problem found |
| `path_writes_tests.cpp` | No Windows branch. It compiled and passed in the batch's Linux gate |
| 10 other test files, and the two fuzz programs, which this build leaves out | Not changed since batch 16, which MSVC built. The changed headers that three of them include (`decode_tier`, `format_fixture`, `xmp_engine`) compiled in other targets |

**The changed interfaces.** The Windows branches in `src`, `app`, `include` and `tests` were searched for `SharedFiles`, `NavigationSnapshot`, `Navigator`, `FolderOrder`, `FileMeta`, the `fs_watch` types and removed names. Only four test files use the photo list there: `long_paths`, `distinct_names`, `step_without_listing` and `window_slot`. They use `size()`, `[]`, a range `for`, a function that takes `SharedFiles`, and `current`, which all exist. Nothing uses `ambiguousEnd()`.

**Linking** is mostly open, because the build linked the viewer and the decoder but no test program. The source lists were compared instead:

- `long_paths_journal_tests` has the same list as `operation_journal_service_tests`, which linked on Windows in batch 16.
- `long_paths_ui_tests` has the same list as `command_handlers_ui_tests`, apart from the export service that the latter tests itself.
- `long_paths_tests` linked on Windows before batch 16. Since then its sources use `mutation_journal.hpp`, which is made to work without the journal's sources.

Nothing found that MSVC would refuse. Whether these tests pass on Windows is for the gate to show.

## The other merges in PR 135

PR 135 also carries batch 16. The remerge diff of every merge in `origin/main..c1ac7a03` was read, also of those inside the packet branches.

- **`71ce8ac8`, PR 103 into batch 16: right.** The conflict was in the root `CMakeLists.txt`. Both includes are kept, `GifClearPixelsTests` and then `DialogFrameTests`, and nothing else was changed by hand. Neither depends on the other.
- **No other hand resolution is without a review.** On the batch branch only `e89b3220` has one, reviewed above. Inside the packet branches there are three: `34b7b811` (LONG-PATHS-2-REVIEW-R2) and `13ef081c` (DIALOG-FRAME-REVIEW-R2, only the queue) are named in their reviews, and `a980ad32` lies within the diff that B2-SLIM-B2-REVIEW covers.

## 4b14e5ba

**Verdict: APPROVED.** Nothing has to change. Scope: `git diff c1ac7a03 4b14e5ba`, 4 lines in `src/app/copy_move_service.cpp`. By reading only; the Windows run of this commit wasn't finished when this was written.

**What it fixes.** In the first Windows run of the batch, at `c1ac7a03`, `copyingOutAChangedFile(after the first look, with the same size and time)` in `long_paths` failed: the copy succeeded, and should have been refused.

**The cause is right.**

- The test edits the photo when the service reads the folder's state, and puts the old modified time back. `isPlanned()` can notice that only by the file's change time, which it compares with the first look.
- `record()` reads the file and then the folder, so the edit came after the first look. `c99a449b` (B2-SLIM part 2) keeps the folder's state between files, and read it before the file. The edit then came before the first look, and both states were of the edited photo.
- The log fits: the edit was made (the test checks that first), and the copy succeeded.
- Neither packet was wrong alone. LONG-PATHS part 2 was written and tested with `record()`. The two met in the merge `34b7b811`, without a conflict in these lines.

**The new order is right.** It is the order of `record()` again, with as many reads as before this commit.

| Case | Copy and move |
| --- | --- |
| First file of a folder | Same as `record()` |
| Later files of the same folder | The folder isn't read, so the order makes no difference. The kept state is only used to tell which folder it is (`sameItem`), so its old times don't matter |
| The folder can't be read at the first file | Its state is unknown, as with `record()`, and is read again for the next file |
| The folder can't be read later | The kept state stays. If the file can't be read then either, `presenceIn()` can't open the folder and answers `Unknown`, so the original counts as neither gone nor removable |
| The folder is replaced between two files | The kept state is of the old folder. A file that stays unchanged is moved as usual. One that changes or disappears during its move gets `Unknown` instead of `Changed` or `Gone`, and nothing is removed. That is more careful than `record()`, comes from `c99a449b`, and is the same in both orders |
| The file disappears between the two looks | It can't be opened, and the item ends as "Unreadable". Nothing has been made by then. The other order gave the same message |
| Another folder takes the place of the first between the two looks | The file that is opened isn't the one that was looked at. A move leaves the original and takes its own copy back; a copy out of a folder with a dot at the end is refused. If there is no such file in the new folder, nothing is made |
| The end of a move | `removeIfUnchanged()` compares with the first look at the file, which is still before the file is opened. `conditionOf()` and `presenceIn()` get the same two states as before |

**Nothing relies on the folder being looked at first.** All `ReadState` hooks in `tests` were read:

- In `asset_group_tests` and `asset_group_ui_tests` they act on the file, the copy or the target, or on the folder only after a later step: a sync, a failed read, a listing, or once the folder is empty. The one that makes a folder unreadable from the start concerns the folder as an item of its own, which still uses `record()`.
- `operation_journal_service_tests` and the `copy_*` tests have no such hook.
- The other three rows of `copyingOutAChangedFile` change the photo at or before the first read of the photo itself, so the order doesn't touch them.
- In the product, nothing between the two looks uses either state.

**A photo changed before the first look, with the same size and time.** A person could meet this, but hardly: a program has to edit the photo in place between the confirmation and the start of its copy, keep the size, and put the modified time back. Some tag editors can do that. The copy then has the photo as it is now, not as it was at the confirmation, and nothing says so. The original isn't touched and nothing is lost. The plan doesn't hold the change time, so it can't tell. This was so before `c99a449b` too, and isn't a reason to hold the batch.

**Not covered.** The same run had two other failures, `directory_listing` and `aMoveWithFailures` in `operation_journal_service`. This commit isn't meant for them. The second expects `Denied` for a photo that can't be read and got `Failed`; the order of the two looks plays no part in that.
