# Handoff: a selected sidecar after a mark (point B1 of the merge review of batch 22)

- **Branch:** `claude/batch22-sidecar-mark`, PR [dvortsis/glancelot#177](https://github.com/dvortsis/glancelot/pull/177) (draft), against `lead/integrate-22`
- **Exact base:** `8370a04f12148e0d602ddd618f8633dc2834e44f`, the head of `lead/integrate-22`
- **Code tip:** `d306158d0e6f6058de4d0b20fc790338b661ec9b`. After it comes only this document
- **Review that asked for it:** `docs/verification/BATCH-22-MERGE-REVIEW.md` on `claude/review-batch-22` (`aac00fdf`)

## What a person sees

Someone marks photos whose `.xmp` files are listed in the grid, selects everything, and deletes, moves, copies or exports it. Every sidecar goes along with its new marks, and none is named as changed. It doesn't matter whether the selection was made before or after the mark, or whether the folder was listed again in between. Renaming such a sidecar works too.

Everything else is as before: a photo that changed after it was shown is left alone and named.

## How it works

`requestedByName()` stands beside `goesByName()` in `src/app/asset_group_internal.hpp`. It says yes for a file that was asked for itself if:

- its name gives it the sidecar role (`namedAsSidecar()`, the same classification as everywhere else),
- there was no folder under that name when it was seen, and elsewhere than on Windows no link,
- and it is a plain file now: no folder, no link, and on Linux no pipe or device.

Otherwise `matchSeen()` decides as before, with the same reasons and texts.

| Place | Change |
|---|---|
| `copy_move_service.cpp`, `mutation_service.cpp`, `selection_export_service.cpp` | They have read the file already and ask the helper before `matchSeen()` |
| `file_operation_service.cpp`, `buildPlan()` | `planDeletion()` compares by itself. So a sidecar that goes by its name is looked at, and the file that is there now is what `planDeletion()` expects (`expectedOf()`). This holds for both scopes |

The three traps of the review:

1. `goesByName()` is unchanged. It also decides which sidecars stay with a photo that stays, and one that was selected itself goes.
2. Such a file doesn't get into the set `sidecars` in `buildPlan()`, for the same reason.
3. The earlier record of a selected row (`keepTick`) doesn't matter, because the record isn't compared. One of the three orders in the tests covers it.

## Files

`git diff --name-only 8370a04f..d306158d`: `src/app/asset_group.cpp`, `src/app/asset_group_internal.hpp`, `src/app/copy_move_service.cpp`, `src/app/file_operation_service.cpp`, `src/app/mutation_service.cpp`, `src/app/selection_export_service.cpp`, `tests/shown_file_identity_tests.cpp`. The four places are named in the request, and `asset_group*` holds the helper beside `goesByName()`. No shared header, CMake file, QML or text of the interface changed.

## Tests

All in `shown_file_identity_tests`:

- `aMarkBesideTheSelection` (24 rows): the real viewer, grid, journal and sidecar service. `mark("rate-5")` writes a listed `.xmp`. Then delete, move and copy with both scopes, the export, and a rename of the sidecar, each in three orders: marked then selected; selected then marked; selected, marked, listed again. Nothing may be refused, and the file that arrives has the bytes that the mark wrote. Each row first checks that the grid's record of the sidecar really is the older one, so that it can't pass for another reason.
- `onlyASidecarGoesByItsName` (55 rows on Linux, 40 on Windows): for each of the five commands, a sidecar that was edited or replaced goes. Refused are a folder or a link that has its name now, a file where a folder or a link was, a pipe, an edited photo, and edited files called `b.xmp.jpg` and `b.xmp.bak`.
- `aSidecarThatWasSelectedItself`: the photo is refused, and its sidecar, which was selected too, goes.
- `aMarkOnWindows`, two more rows: a sidecar that was written since and has the mark of a sync program goes. With the mark of a link it is refused.

Failure cases are the refusals above. The way a plan is cancelled didn't change.

### Fail before

63 faults in one build, each switched on for one row that has to fail: 24 that take the change out of one of the four places (P1 delete, P2 move and copy, P3 rename, P4 export; every scope and order), and 39 in the rule and the three traps (N1 to N10). 14 are for Linux only and two for Windows only. A control runs the same tests without a fault.

### Runs

| Run | State |
|---|---|
| Linux, `d306158d`: the touched programs, and the app itself | queued with priority, no result yet |
| Linux, `d306158d`: faults | queued, no result yet |
| Windows | planned with the lead: the same programs, and the faults |

## Decisions taken

- **A plain file now, not "what the app wrote last".** That would need a memory of the app's writes that reaches all five commands, and a sidecar that another program has written would still be refused, although the grid isn't listed again for that either.
- **For a deletion the sidecar that is there when the plan is made is expected,** not nothing at all. If it is exchanged between that look and the one of `planDeletion()`, it is refused, and trying again helps.
- **Windows: the mark of a sync program doesn't count as a link,** before or now. In such a folder the mark goes when the sidecar is written and comes back later. What can't be read counts as a link.
- **One more look at the file for each selected sidecar when a deletion is planned,** on the worker. Other files aren't looked at more often than before.

## Open questions for the lead

None.

## Not verified

- On Windows nothing is compiled or run yet. The Windows branch of `requestedByName()` and the two new rows of `aMarkOnWindows` are compiled only there, and `asset_group.cpp` now includes `windows.h` through `link_policy.hpp`.
- A real folder of a sync program.
- The commands through the windows and dialogs. They hand the same record of the grid to the same services as before (`shown_file_identity_ui`).
