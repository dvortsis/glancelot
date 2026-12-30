# Review of the merge in integration batch 17

**Verdict: APPROVED.** Nothing to change.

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
