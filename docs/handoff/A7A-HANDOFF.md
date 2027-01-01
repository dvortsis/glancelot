# A7A handoff: one switch for hidden files and folders

- **Branch:** `claude/a7a`, PR 144 (draft).
- **Base:** `d3abeefe`. `main` at `f4e12ffd` was merged in `19841751`; only `CMakeLists.txt` conflicted, and both `include` lines stay. Not stacked on another packet.
- **Reviewed:** `11e54f95`, APPROVED by reading (`docs/verification/A7A-REVIEW.md` on `claude/review-a7a`).
- **For the re-review:** `git diff 19841751 <tip>`. It holds none of `main`'s changes.
- **State:** nothing has been compiled or run yet. The test runs are queued, and their output goes into "Test runs" below before the PR is marked ready.

## What it does

Settings, Browsing has the switch "Show hidden files and folders", off at first. It decides what the grid, the folder tree, the filmstrip, the count, Next and Previous, and the address bar's completion include. The rules are in `docs/decisions/2026-12-31-hidden-files.md`.

## Changed after the review

| Note | Change | More than mechanical |
| --- | --- | --- |
| Decision | Own files that can be the only copy (`.~gb`, `.~gl`, `.tmp_rename_`) are listed with the switch on. Only `.glancelot_export_<number>_<number>.tmp` never shows. The comparison with the journal's rule is gone. | yes |
| N1 | The contract's sentence says that the switch makes such files visible. | no |
| N2 | `stepKnown()` passes a photo that is hidden by now. It asks the switch, not the listing, so it also holds between a switch and the new listing. The current photo is never passed. | yes |
| N3 | `amend()` keeps the mark of the hidden photo that is open when the same photo is added again. | small |
| N4 | The grid notes which kind of listing its rows came from, and replaces rows of the other kind also when the new listing was cut off. This takes the place of emptying the grid first, so the rows stay until the new ones are there. | yes |
| N5 | `hiddenPhotos()` is above `private slots:`. | no |
| N6 | `DirectoryEntryModel::hiddenOnly` and the text of the grid's empty state; `SubtreeImage::hidden`, `FolderOrder::leftOut` and the viewer's two messages for a folder without visible photos (Open folder, and a folder chosen in the tree or the address bar). | yes |
| N7 | Left as it is. | |

## Decisions taken

- **`.~gl` can be the only copy.** When a move can't find the original again and the finished copy can't get its name, `keepUnnamed()` in `copy_move_service.cpp` leaves it there and the message asks the person to rename it. Its read-only mark is best effort, so the listing doesn't rely on it.
- **How the grid knows that there are only hidden items.** Only a folder whose listing came back empty is looked at once more, on the same worker, as far as its first hidden item. Alternative: count hidden items in every listing, which needs a change in `directory_scan.hpp` that isn't granted.
- **Never a flash of it.** `hiddenOnly` goes off when a listing begins or is abandoned, and on only after the listing has ended.
- **The heading changes too.** "This folder is empty" would be wrong above "It has only hidden files and folders", so it says "Nothing to show" there. Both lines are in the same block of `ui/PhotoGrid.qml`.
- **A hidden photo that is on screen or opened from outside** shows, keeps its place and is counted until it is left. With the switch off, the grid doesn't show it.
- **A hidden folder that is open** lists its content, and the tree shows the way to it. That row can stay until its parent is listed again (N7).
- **A listing that began before the last switch** isn't taken; another follows at once.
- **Only a visible tree lists again.** One that is shown later lists then.
- **Other running windows** take the switch up at their next start, like the other settings.
- **The folder watcher still sees hidden files,** so a hidden photo that is open isn't taken for deleted.
- **Recovery:** the revision of the settings policy is now `known-fields-v6-hidden-items`.
- **UI skill:** `application-interface-design`. The row uses the existing switch component and theme tokens. How it looks on a screen is unverified.

## Known limits, accepted for 1.0

- When only the hidden attribute of a file changes while its folder is open, the lists may not notice until they are listed again. F5 lists the grid, the filmstrip, the count and Next/Previous again. It doesn't list the folder tree again, as on `main`: close and reopen the parent folder, or use the switch. By reading; no test covers F5.
- With the switch on, a copy that is being written into the open folder can be seen for a moment.

## Cases covered by `tests/hidden_items_ui_tests.cpp`

- **Lists:** the shipped window with the real switch, its search line and the grid's texts; a restart, a reset and a recovery; stepping through photos only.
- **Hidden photos:** on screen, opened from outside, opened in a folder that is already open, saved by another program, removed from disk, hidden after the folder was listed.
- **Cancellation:** a switch during a listing, in the grid and in the photo list; switched on and off again before the first listing is there.
- **Selection:** a whole folder, one that is cut off, and one that is cut off only with its hidden items.
- **Tree:** the way to a hidden folder, what is open stays open, no listing while it is hidden.
- **Own files:** the names come from the code that gives them, also from an export that runs.
- **Only on Windows:** the hidden attribute in all of these.

## Files and grants

`git diff --name-only origin/main...<tip>`:

| File | Grant |
| --- | --- |
| `tests/hidden_items_ui_tests.cpp`, `cmake/HiddenItemsTests.cmake`, `CMakeLists.txt` (one line), `src/app/directory_entry_model.cpp`, `src/app/folder_tree_model.cpp`, `ui/SettingsDialog.qml` (one row, one search line), own row of `docs/WORK-QUEUE.yaml`, `translations/glancelot_en_XA.ts` | the row and the brief |
| `include/glancelot/navigation.hpp`, `include/glancelot/folder_tree_model.hpp`, `include/glancelot/viewer_controller.hpp`, `src/core/navigation.cpp`, `src/app/viewer_controller.cpp`, `src/app/file_grid_wiring.hpp`, `src/app/file_operation_wiring.hpp`, `src/app/settings_file.cpp`, `src/app/settings_policy.cpp`, `docs/contracts/OPERATION-JOURNAL.md` (one sentence) | the lead, during the work |
| `src/core/hidden_items.hpp`, `src/core/link_policy.hpp`, `docs/decisions/2026-12-31-hidden-files.md` | the lead, with the review |
| `include/glancelot/directory_entry_model.hpp` (`hiddenOnly` and its signal), `ui/PhotoGrid.qml` (the empty state's text) | the lead, for N6 |
| `docs/handoff/A7A-HANDOFF.md` | this document |

`src/app/viewer_controller.cpp` was granted for the switch. It also has the two messages of N6.

## Joining other pull requests (`git merge-tree`)

- **PR 134:** `ui/PhotoGrid.qml` joins without a conflict. `src/app/settings_file.cpp` and `src/app/settings_policy.cpp` conflict: keep both keys and this packet's revision text. The queue also conflicts, as it does with `main` alone.
- **PR 12:** conflicts in four files, the same four as with `main` alone.

## Test runs

Pending. One plain Linux run and one with faults, then these on Windows:

| Run | What it has to show |
| --- | --- |
| plain | everything passes, with the rows for the hidden attribute |
| `main-like` | the packet's tests fail without the filters and the wiring, as on `main` |
| `attribute` | the rows for the hidden attribute fail when only the attribute is ignored |
| `second` | a saved hidden photo that stays in the order, and the wrong heading, are noticed. In the Linux run with faults, other faults hide these two. |

## Follow-up: a hidden photo that a broken listing missed

Branch `claude/a7a-guest-followup`, from `432590a8` (`lead/integrate-21`), after note 1 in `BATCH-21-REVIEW.md`.

- **The fault:** `Navigator::takeWith()` adds the open photo to a listing that broke off before it. It didn't mark a hidden photo as one that is there only while it is the current one. So after a step it stayed in the filmstrip and in the count until the next whole listing.
- **The fix:** it sets that mark (`guest`) when the photo is hidden and the folder was listed without hidden items.
- **The test:** `aHiddenPhotoThatABrokenListingMissedStillLeaves` in `tests/hidden_items_ui_tests.cpp`, for a photo that is opened and for another order. It breaks the reading off on Linux only; Windows skips it.
- **Runs:** pending.

In the joined run of batch 21 (`432590a8`) every test of this packet passed except `theSwitchDecidesWhatIsListed`:

```text
FAIL!  : HiddenItemsUiTests::theSwitchDecidesWhatIsListed() Compared values are not the same
   Actual   (h.viewer.hiddenItemsShown()): 0
   Expected (on)                         : 1
```

- **Cause, by reading:** it is the known `dialog-gives-its-own-focus-late` in `docs/RED-RUNS.yaml`. Settings gives the focus to its list of sections one turn of the event loop after it opens. The test ran no event loop until its first Space. So the focus moved between the press and the release, and the switch never saw a whole key press. Batch 20 and E5-REQ didn't change this; Settings has done it since October 17, and this was the first run of the test.
- **Not for a person:** that turn is over before anyone can reach the switch, so the product stays as it is.
- **Fix:** the test waits until the list of sections has the focus.

## Unverified

- Everything above, until the runs are in.
- Network drives and the speed in a folder of 100,000 files: judged by reading. The listing asks the drive nothing more per file.
- The switch and the texts on a real screen and with a screen reader.

## Open questions for the lead

None. For 1.1: when Overwrite comes, look at the rule for own files again.
