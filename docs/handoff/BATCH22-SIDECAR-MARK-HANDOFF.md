# Handoff: a selected sidecar after a mark (points B1 and B2 of the merge review of batch 22)

- **Branch:** `claude/batch22-sidecar-mark`, PR [dvortsis/glancelot#177](https://github.com/dvortsis/glancelot/pull/177) (draft), against `lead/integrate-22`
- **Exact base:** `8370a04f12148e0d602ddd618f8633dc2834e44f`, the head of `lead/integrate-22`
- **Code tip:** `fee39d9662083e9dc40f7dbd9266060ce2db03ca`. After it comes only this document. B1 is `d306158d`, B2 is `fee39d96`
- **Review that asked for it:** `docs/verification/BATCH-22-MERGE-REVIEW.md` on `claude/review-batch-22` (`aac00fdf`, second round `764d7976`)

## What a person sees

Someone marks photos whose `.xmp` files are listed in the grid, selects everything, and deletes, moves, copies or exports it. Every sidecar goes along with its new marks, and none is named as changed. It doesn't matter whether the selection was made before or after the mark, or whether the folder was listed again in between. Renaming such a sidecar works too.

A photo that changed after it was shown is left alone and named, as before. On a delete or a move its sidecar now stays with it also if the sidecar was selected itself, and is named below it: "Its edits stay with it: b.xmp." A sidecar that is selected alone goes, and so does one whose photo is gone. A copy takes them all.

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

The earlier record of a selected row (`keepTick`) doesn't matter, because the record isn't compared. One of the three orders in the tests covers it.

**Which sidecars stay** (B2). `buildPlan()` and `leaveSidecars` in `buildTransferPlan()` ask `LeftInPlace` about every file with the sidecar role, no longer only about companions. A folder with such a name isn't asked about. `LeftInPlace` holds only photos that the same command refuses, and none that is gone. `goesByName()` and the texts are unchanged.

## Files

`git diff --name-only 8370a04f..fee39d96`: `src/app/asset_group.cpp`, `src/app/asset_group_internal.hpp`, `src/app/copy_move_service.cpp`, `src/app/file_operation_service.cpp`, `src/app/mutation_service.cpp`, `src/app/selection_export_service.cpp`, `tests/shown_file_identity_tests.cpp`, `docs/handoff/SHOWN-FILE-IDENTITY-HANDOFF.md` (the decision that B2 replaces) and this document. The four places are named in the request, and `asset_group*` holds the helper beside `goesByName()`. No shared header, CMake file, QML or text of the interface changed.

## Tests

All in `shown_file_identity_tests`:

- `aMarkBesideTheSelection` (24 rows): the real viewer, grid, journal and sidecar service. `mark("rate-5")` writes a listed `.xmp`. Then delete, move and copy with both scopes, the export, and a rename of the sidecar, each in three orders: marked then selected; selected then marked; selected, marked, listed again. Nothing may be refused, and the file that arrives has the bytes that the mark wrote. Each row first checks that the grid's record of the sidecar really is the older one, so that it can't pass for another reason.
- `onlyASidecarGoesByItsName` (55 rows on Linux, 40 on Windows): for each of the five commands, a sidecar that was edited or replaced goes. Refused are a folder or a link that has its name now, a file where a folder or a link was, a pipe, an edited photo, and edited files called `b.xmp.jpg` and `b.xmp.bak`.
- `aSelectedSidecarOfAPhotoThatStays` (30 rows): delete, move and copy, each with both scopes. The photo is refused and the sidecar was selected too: on a delete or a move it stays and is named with the photo, also if the paths are spelled another way; a copy takes it. Selected alone it goes. So does one whose photo is gone, and a folder that is called `b.xmp`.
- `aMarkOnWindows`, two more rows: a sidecar that was written since and has the mark of a sync program goes. With the mark of a link it is refused.

Failure cases are the refusals above. The way a plan is cancelled didn't change.

### Fail before

78 faults in one build, each switched on for one row that has to fail: 24 that take the change out of one of the four places (P1 delete, P2 move and copy, P3 rename, P4 export; every scope and order), 39 in the rule for what goes by its name (N1, N3 to N10), and 15 in what stays (S1 and S3 delete, S2 and S4 move, S5 and S6 a photo that is gone, S7 another spelling, S8 copy). 14 are for Linux only and two for Windows only. A control runs the same tests without a fault.

### Runs

| Run | State |
|---|---|
| Linux, `fee39d96`: the touched programs, and the app itself | queued with priority, no result yet |
| Linux, `fee39d96`: faults | queued, no result yet |
| Windows | planned with the lead: the same programs, and the faults |

The two runs at `d306158d` were taken out of the line before they began.

## Decisions taken

- **A selected sidecar stays with a photo that is refused** (the lead's decision, second round of the review). It replaces the one in the handoff of SHOWN-FILE-IDENTITY.
- **With the scope for the whole group, a sidecar that is selected alone brings its photo along.** If the command then refuses that photo, the sidecar stays as well, because the same command refuses it. With the scope for the file alone it goes.
- **`buildPlan()` asks about each planned file directly, without the set `sidecars`.** The set held the paths as they were asked for, and with the scope for the file alone these can be spelled otherwise than the planned ones. The result is the same in every other case.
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
