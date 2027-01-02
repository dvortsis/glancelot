# SIDECARS: .xmp files out of sight, and with each file that needs them

- Branch `claude/sidecars`, PR 195. Base: `lead/integrate-25` at `070c72c807096fe3ffb755d35f324178ce032317`, then merged with `2bdb234c704e4905715cd68b8cc782abfac5a185`. The one conflict was in `tests/asset_group_tests.cpp`: the new tests now write `assets::detail::` in full as well.
- Nothing was built or run when this was written. The results of the two Linux runs belong in the review.

## What a person notices

| | Before | Now |
| --- | --- | --- |
| A folder that is opened again after 500 photos were rated | 500 `.xmp` files as tiles between the photos, counted as items | Only the photos. "Show hidden files" shows the `.xmp` files. A folder that hides nothing else says nothing of hidden items |
| A delete with something in the list twice | "It's inside a folder in this list." | "It's already in this list.", or "It's another name of a file in this list, so it stays in place." |
| A photo with an `.aae`, `.thm`, `.pp3` or `.dop` file beside it | Its `.xmp` stayed for that file | It goes with the photo |
| A delete of many photos that leaves `.xmp` files | Only the first rows named them | The question says how many stay. A screen reader says it after the delete too |
| A move with "the files that belong with them", where another file of that name stays | The `.xmp` file went | A copy of it goes, and it also stays. Both files have their ratings. The question says so |

## What changed

1. **Grid** (`21bced48`). `isSidecarName` in `src/core/hidden_items.hpp`, asked in one place, where a listing comes into the grid's model. All counts, filters, Select all and the steps between photos follow from that. Decision: `docs/decisions/2027-01-01-sidecars-in-the-grid.md`.
2. **Words and counts of a delete** (`d1321427`), from the review of C2B, round 3. `assetInOrder` was the same as `asset` and is gone. The summary of a plan is made on the worker, so its size doesn't matter to the window. Two sentences of the C2B handoff are corrected.
3. **Move** (`072390ac` moves the rule as it is, `cf478c30` uses it). `SidecarRule` is in `src/app/sidecar_rule.hpp`. Contract: ASSET-GROUP, "Which sidecars a delete takes".
4. **Journal** (`69502f88`). A record that has only a path never says that a file is unchanged.

## Decisions taken

- **Hidden, with no word about it.** `.xmp` files follow "Show hidden files" and don't make a folder say that it hides something. A switch of their own would be one more thing to find. Shown always would put as many tiles as photos into each rated folder.
- **Only five endings never have an `.xmp` of their own**: `.xmp`, `.aae` (Apple), `.thm` (cameras), `.pp3` (RawTherapee, RawPedia "Sidecar Files - Processing Profiles") and `.dop` (DxO PhotoLab's user guide). I name these two from memory and didn't open the pages. For `.acr` (Camera Raw) I found only forum posts and no page of Adobe, and for `.on1` nothing. So both still hold an `.xmp` back, which loses nothing.
- **Move: a copy, not "it stays and is told".** Nothing is lost either way, but only a copy gives both files their marks. Afterwards the two are independent: a new rating of one doesn't reach the other.
- **Move: asked again right before each `.xmp` file**, not once at the end as a delete does. So each goes right after the last of its files, and stopping halfway doesn't part 400 moved photos from their marks. What couldn't go is known from the command itself. The folder is read for the first one, then at most once a second and for a twentieth of the time. A file that another program saves in between, under the same name, is missed for that long.
- **When the folder can't be read again**, a moved photo gets a copy and the `.xmp` file stays.
- **A file that the plan itself refuses keeps its `.xmp` file**, as before, and the question names it. The photo that goes has no copy then. That is an earlier decision with its own tests (`companionsOfARefusedFile`, `aPairWithARefusedHalf`).
- **Files picked one by one** (the default) mean these files. An `.xmp` file that was picked stays only for a photo that was picked too and couldn't go.

## Checks

Programs changed or new: `sidecar_tiles_ui`, `sidecar_move` (both new), `asset_group`, `asset_group_ui`, `operation_journal`, `culling_large_ui`, `mark_filter_ui`, `shown_file_identity`.

Two tests of others were adjusted to the new behaviour: `culling_large_ui` no longer expects the `.xmp` files in the count, and `aMarkBesideTheSelection` in `shown_file_identity` turns hidden items on, because it looks at an `.xmp` tile.

Fail-before, as one run with the fixes taken back. These must be red, and the rest of the same programs green:

| Taken back | Red |
| --- | --- |
| `.xmp` isn't a hidden item | `sidecar_tiles_ui`: all four; `culling_large_ui` |
| One sentence for each duplicate | `asset_group`: `whyAnItemIsLeftOut` |
| The list of endings | `asset_group`: `whatNeverHasASidecar`; `sidecar_move`: "a file that never has one" |
| `neededGone` | `asset_group`: `aSidecarStaysInDoubt`, "before the plan" |
| The count | `asset_group`: `manyThatStay`, `eachFolderHasItsOwnSidecars` (one of two rows); `asset_group_ui`: `theQuestionCountsTheSidecarsThatStay` |
| The notice as a warning | `asset_group_ui`: `aSidecarThatStaysIsSaidInTheNotice` |
| A folder that breaks off partway isn't a whole one | `asset_group`: `sidecarsStayWhenTheirFolderCantBeRead`, "it breaks off" |
| The check before each `.xmp` file goes | `sidecar_move`: `whoKeepsIt` (four rows), `filesThatWerePickedThemselves` |
| The order | `sidecar_move`: "a photo of another set, which couldn't go" |
| The record says "copy" | `sidecar_move`: `theJournalTellsACopyFromAMove` |
| Only what is gone counts as moved | `sidecar_move`: "a file of another program" |
| The folder is read now and then | `sidecar_move`: `manyPhotos` |
| The sentences | `asset_group_ui`: `aMoveLeavesTheSidecarWhereItIsNeeded`, and the four `.xmp` rows of `whatCouldNotBeCheckedIsSaid` |
| A record with only a path | `operation_journal`: `aRecordWithOnlyAPathKeepsTheCopy`, the empty file (Linux) |

`sidecar_move` keeps "nobody" and "nobody, and another set goes too" green in that run.

Failure and cancel: a folder that can't be read, or only partly, for the plan and for the run; photos that can't be moved; a file that comes after the question; the journal of each.

## Files and grant

Inside the brief, except: `include/glancelot/file_operation_service.hpp` (a comment only, which listed `assetInOrder`), the two adjusted tests above, and `docs/handoff/C2B-HANDOFF.md` (the brief asks for the correction).

## Unverified

- Windows, as a whole. The plan for that machine is with the lead.
- The wait of the window while 20,000 `.xmp` files stay: `manyThatStay` logs it and sets no limit.
- No test covers the timing flag in the performance log (an `.xmp` file that stays is no cancelled delete).
- A real drive that can't confirm that files are saved, with an `.xmp` copied in a move on one drive.

## Open questions for the lead

- Select all, then Delete or Cut, no longer picks the `.xmp` files. With the default "Only the selected files" the ratings stay behind, out of sight. The question names them and offers to take them along. I left the default alone because it is a settled decision. I would make "and the files that belong with them" the default when the only files that belong are `.xmp` files.
- `.acr` and `.on1`: add them to the list once a page of the maker says what they are.
