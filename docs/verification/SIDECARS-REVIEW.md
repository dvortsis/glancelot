# SIDECARS review: .xmp files out of the grid, and where they go

**No compile or run evidence exists for this head: the logs of `1d966991` were still empty when this was written. Every verdict below holds only once the head is built and the rows named under "For the lead to check" are right.**

- Pull request 195, branch `claude/sidecars`
- Base `b872b1673b189890bdb9622d48b5c4414a9a50ae`, reviewed head `1d966991ff3d0db8d25ba86006225c43b128f05d` (about 2,900 changed lines)
- By reading only. The rules that the lead had decided (what goes along by default, what stays, no extra question) were taken as given.

## Verdict: CHANGES REQUIRED

| Point | Verdict |
| --- | --- |
| 1. The grid treats .xmp files as hidden items | APPROVED, conditional on the runs |
| 2. Words and counts of a delete (review of C2B, round 3) | APPROVED, conditional on the runs |
| 3. Move and copy: the shared rule, and a copy when another file needs it | CHANGES REQUIRED: one point, B1, which the lead has |
| 4. The default for Delete, Cut and Copy | APPROVED, conditional on the runs and on B1 |
| 5. Journal: when a file counts as unchanged | APPROVED, conditional on the runs |
| 6. Files in no group | APPROVED, conditional on the runs and on B1 |
| 7. Rename | CHANGES REQUIRED: B2, and B1 applies here too |

## Blocking

**B1 (points 3 and 7).** One case of where an `.xmp` file may land isn't checked by the plan of a move or copy, nor by that of a rename. The lead has the scenario, the lines and a proposed fix. It doesn't reopen a decided rule.

**B2 (point 7). After a crash in the middle of a rename, the next start doesn't say that a photo and its ratings are apart.**

- *Scenario.* `a.jpg` with `a.xmp` becomes `b.jpg`, and the program or the computer stops between the two steps. The folder then holds `b.jpg` and `a.xmp`. The check at the next start settles the photo as done and the `.xmp` file as not started. Nothing is unclear or kept, so `tell()` in `ui/RestartReport.qml` takes the `settledText()` path: "A change to your files was cut short. Done: 1. Not done: 1." There is no name, no folder, no word about ratings, and no "Show" button. The notice counts as seen afterwards.
- *Why it blocks.* The photo shows without its stars, and point 1 of this bundle hides `a.xmp` in the grid, so the person has nothing that leads to it. Nothing is lost, but only somebody who knows about `.xmp` files finds it again. The same holds if an `.xmp` copy wasn't made, because another file needs the original.
- *The documents say more than happens.* The handoff says "The next start says what was done". `aRenameWithItsRatingsKilledInTheMiddle` checks the files and the journal, and never the report or the text. `theReportNamesARenameThatWasKilled` covers a file without an `.xmp`, renamed in upper and lower case only.
- *Smallest fix.* The journal has what is needed: the kind `Rename`, and `requestedBy` on the item that wasn't started. Where the operations are listed in `src/app/restart_report.cpp` (about lines 432-448), pass the two names for such a rename, and let the notice say for example: "“b.jpg” has its new name, but its ratings are still in “a.xmp”." Finishing the rename isn't needed for this. Add the assertion on the report to the rows "another name" and "another file needs it".

## Not blocking

1. **An `.xmp` file that first appears while the rename dialog is open isn't taken along.** `whoNeedsThem` looks again right before the rename, but only at the files that the plan had (`src/app/mutation_service.cpp`, lines 99-125 and 624). If another window or program rates the photo in between, the photo gets its new name and the new `.xmp` keeps the old one, without a word. The folder is read at that moment anyway when the plan had an `.xmp` file. A look for the photo's two sidecar names would be enough to stop and plan again.
2. **Two choices that do the same.** `otherCompanions` is set by everything that was left out (`file_operation_service.cpp` 405, `copy_move_service.cpp` 1909, `mutation_service.cpp` 162), also by what the whole set leaves out too, such as an export. For `IMG.jpg`, `IMG.xmp` and `IMG.tif` both choices take the same files. Setting it only for what the other choice would really add avoids that.
3. **The two halves of a pair moved one after the other.** The JPEG goes with a copy of `IMG.xmp`. When the RAW follows, its `IMG.xmp` finds that name taken by a file that the grid doesn't show. Keep both numbers the RAW, Skip leaves it. Where both files have the same content there is nothing to decide.
4. **Stop between a photo and its `.xmp` file.** This is told well, but the two stay apart. Finishing the small files of photos that have already gone would leave nothing to tell.
5. **A copy that can't be taken back.** When a rename fails after an `.xmp` copy got its name, and the drive then refuses to remove the copy, `whole` ignores copies (`mutation_service.cpp` 695). The text says that the file keeps its name and is silent about the copy that is left under the new name.
6. **Words.** The same file is "the .xmp file", "its ratings" and "its edits" ("Its edits stay with it: …") in neighbouring texts. ".xmp file with the ratings" once, and ".xmp file" from then on, would do. ASSET-GROUP says "three more keys" and lists four or more.

## What was looked at, and holds

- **Rename never replaces anything, in either direction.** Going back uses the same no-replace step as going forward. The photo goes back first. If it can't, its `.xmp` files stay with its new name. The text then says what has which name, and the program follows the photo.
- **Copies for a rename are made before the first name changes**, so a full drive changes nothing.
- **Move removes an original only after its copy is complete and checked.** An `.xmp` file that another file needs runs and is recorded as a copy. A folder that can't be read again means: copied, and the original stays.
- **Delete asks again before the `.xmp` files of a folder go.** Selected `.xmp` files go as selected.
- **Names in other letters.** The rule always compares without upper and lower case, so on a drive that tells them apart it keeps a file too many, never one too few. Case-only renames go through a middle name, for the `.xmp` file as well, and that one is put back and named at the next start.
- **Own window.** Marks that wait to be written are settled before the plan, and the photo is reserved during the run.
- **Interface thread.** No new disk work. Building the summary moved to the worker. What is left are passes over the rows of the plan.
- **Grid.** One rule in the model; the limit of 100,000 counts after hiding.
- **Changed tests** use a JPEG, a video or a taken name in place of the `.xmp` file to make their question appear, and still test what they were for. No fixed sleeps, and no deadline under 10 s.
- **Compile errors:** none found by reading. That is no substitute for a build.
- **Interface texts** (source inspection with application-interface-design and design-review): short, and they count what was selected. Nothing was rendered, so layout, wrapping and focus are unverified.

## For the lead to check in the logs

- *Plain run*, all green: `sidecar_tiles_ui`, `sidecar_move`, `sidecar_default_ui`, `asset_group`, `asset_group_ui`, `operation_journal`, `operation_journal_service`, `operation_journal_ui`, `culling_question_ui`, `culling_large_ui`, `mark_filter_ui`, `shown_file_identity`, `shown_file_identity_ui`, `folder_grid`, `command_routing`. No new QML warnings.
- In it above all `sidecar_move` (`aRenameTakesThem`, `aRenameThatFailsPutsAllBack`, `aRenameThatStopsHalfwaySaysWhatIsWhere`, `whoKeepsIt`, `manyPhotos`), `operation_journal_service` (`aRenameWithItsRatingsKilledInTheMiddle`) and the time that `manyThatStay` in `asset_group` logs for 20,000 files.
- *Fault runs*: exactly the red rows of the two tables in `docs/handoff/SIDECARS-HANDOFF.md`, and the rows that it names as staying green.

## Unverified

Everything that needs a build or a run, and Windows as a whole. `tests/sidecar_tiles_ui_tests.cpp` was read in parts.
