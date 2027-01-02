# SIDECARS: .xmp files out of sight, and with each file that needs them

- Branch `claude/sidecars`, PR 195. Base: `lead/integrate-25` at `070c72c807096fe3ffb755d35f324178ce032317`, then merged with `2bdb234c704e4905715cd68b8cc782abfac5a185` and `b872b1673b189890bdb9622d48b5c4414a9a50ae`, and for the fixes of the review with `9274a7a4bbb328d2139c788395e054c0c07e5065` `1ea9efbf77ce40c12835baf662f9ed8a2be4c896` and `8a2e297375381c1e79b0e573539fbaae67fd9b3e` (no conflict). The one conflict of the first was in `tests/asset_group_tests.cpp`: the new tests now write `assets::detail::` in full as well.
- Nothing was built or run when this was written. The results of the Linux runs belong in the review.

## What a person notices

| | Before | Now |
| --- | --- | --- |
| A folder that is opened again after 500 photos were rated | 500 `.xmp` files as tiles between the photos, counted as items | Only the photos. "Show hidden files" shows the `.xmp` files. A folder that hides nothing else says nothing of hidden items |
| A delete with something in the list twice | "It's inside a folder in this list." | "It's already in this list.", or "It's another name of a file in this list, so it stays in place." |
| A photo with an `.aae`, `.thm`, `.pp3` or `.dop` file beside it | Its `.xmp` stayed for that file | It goes with the photo |
| Delete, Cut or Copy of a rated photo | The `.xmp` file stayed behind, unless the person chose otherwise | It goes along, with no step more than for a photo without one. In the question of a delete it can be left behind |
| The same with a RAW file that has its JPEG, or a photo that has a video | "Only the selected files" left the `.xmp` file behind | That choice takes it along and says so: "Only the selected files, with their ratings". The JPEG and the video stay, as before |
| Rename of a rated photo | The `.xmp` file kept the old name, so the photo showed no ratings | It gets the new name too, with no step more. If another file needs it, the photo gets a copy. If its new name is taken, the dialog says so before the rename |
| Any of these with a video alone, a `.psd` or another format that is in no set | Its `.xmp` file stayed behind without a word | It goes along by the same rule |
| A delete of many photos that leaves `.xmp` files | Only the first rows named them | The question says how many stay. A screen reader says it after the delete too |

A move gives an `.xmp` file to both sides when another file in the folder may need it: a copy goes along and the file stays. The question says so, or a notice afterwards when there was no question.

| A photo and its `.xmp` file come to a folder where another photo has the same name | | It asks: the same photo, different photos, or skip |
| A photo without an `.xmp` file comes to a folder that has one with its name | | The same question. It says whose ratings are there |
| Files from two folders with the same name are pasted together, and one of them has ratings | | The same question |
| A rename to a name that another photo or `.xmp` file has | | The dialog says so in one line, and the rename stays possible |
| A rename or a move that was interrupted between a photo and its `.xmp` file | | The notice names both files and where they are, and "Show" opens the folder |

The titles and the results count what was selected. The question of a delete says "1 file and 1 .xmp file".

## What changed

1. **Grid** (`21bced48`). `isSidecarName` in `src/core/hidden_items.hpp`, asked in one place, where a listing comes into the grid's model. All counts, filters, Select all and the steps between photos follow from that. Decision: `docs/decisions/2027-01-01-sidecars-in-the-grid.md`.
2. **Words and counts of a delete** (`d1321427`), from the review of C2B, round 3. `assetInOrder` was the same as `asset` and is gone. The summary of a plan is made on the worker, so its size doesn't matter to the window. Two sentences of the C2B handoff are corrected.
3. **Move** (`072390ac` moves the rule as it is, `cf478c30` uses it). `SidecarRule` is in `src/app/sidecar_rule.hpp`. Contract: ASSET-GROUP, "Which sidecars a delete takes".
4. **The default** (`41ca3d3e`, the lead's decision of January 1, 2027). Nobody can select the `.xmp` files any more, so leaving them behind would lose the ratings out of sight. Every delete, cut and copy starts with the plan scope `sidecars`, which "Delete rejected photos" had already. Contract: ASSET-GROUP, "The scope that every delete, copy, move and rename starts with".
5. **Journal** (`69502f88`). A record that has only a path never says that a file is unchanged.
6. **Files in no group** (`f849db96`, the lead's decision of January 2, 2027). `expand` finds the `.xmp` files of a requested file that no group has, in the listing that it has read anyway. `SidecarRule` still says which stay. Groups don't change. Contract: ASSET-GROUP, "Files in no group".
7. **Rename** (`daf578cb` and the two small commits after it, the lead's decision of January 2, 2027). `planRename` has the scope `sidecars`. One rename is now a list of steps that all happen or are all taken back. Contract: ASSET-GROUP, "A rename takes its `.xmp` files along".

8. **The review** (`docs/verification/SIDECARS-REVIEW.md`, the lead's decisions of January 2, 2027), from `0222c2ad` on. Copy, move and paste ask when a photo of the same name is already there, a rename says who shares the ratings, and the notice after an interruption names the photo and its ratings. With notes 1 (an `.xmp` file that comes while the rename dialog is open goes along), 5 (a copy that couldn't be removed again is named) and 6 (words). The lead's answer to the open points of that round added two cases: an `.xmp` file that is there already, and two folders in one command. `Namesakes` in `src/app/sidecar_rule.hpp` finds all three, in the plan and right before a file goes. Contract: ASSET-GROUP, "An `.xmp` file lands beside another photo", and OPERATION-JOURNAL, "What the start-up check shows".

## Decisions taken

- **Nothing is chosen at first in the new question**, and the button waits. The first choice can't be made by pressing Enter twice. Alternatives were to choose new names at first, which renames photos that belong together, or to share at first, which mixes two photos.
- **One question for both kinds of collision.** If one photo's name is taken and another would share its ratings, the same three answers hold. "Same photo" then gives a number only where a name is taken.
- **`KeepNames` is a new last value of `CollisionPolicy`**, so nothing that exists changes. `confirmTransfer` alone takes it.
- **New names avoid a number that another photo has**, or the photo would share that one's ratings.
- **The rename line can come too late to be read**, when somebody types a name and presses Enter at once. The rename goes on, because the line asks nothing.
- **An `.xmp` file that was picked by itself asks as well.**
- **An `.xmp` file that is there and that no photo uses asks too.** The photo that comes would show its ratings, and nobody can tell whose they were.
- **Of two files from different folders the later one gets the number, or is skipped.** The first has its name by then, and the order is that of the selection.
- **With "Same photo", a third file that nobody was asked about gets a number.** The answer is about the files that the question is about.
- **A move says "Cut it and paste again to choose."** for what stayed, because the cut is used up once something has moved.
- **When a photo of the same name and a left `.xmp` file are both there, the question names the photo.** The left file isn't named as well. The answer is for both.
- **The question names one pair.** With more than one, the text says "such as". If both kinds are in one command, it speaks of the kind that comes first.
- **A destination that can't be listed raises no question** (accepted by the lead). The names are still checked one by one right before each file goes.
- **`enqueueTransfer`, `pasteTo` and `MutationService::renamePath` are called only by tests** (`enqueueTransfer` also by `pasteTo`). Nothing that a person can reach uses them, in QML or in C++, so they stay as they are and ask nothing.
- **Interrupted: the numbers are left out when every operation is such a rename**, because the names say it better. For a move of many photos both are said. Only the first photo is named in the notice, and the others are counted.
- **Words.** "Ratings" is what the person reads, and ".xmp" stands only where the file itself is meant: its name, the count in the question of a delete, and a name that is taken.

- **Hidden, with no word about it.** `.xmp` files follow "Show hidden files" and don't make a folder say that it hides something. A switch of their own would be one more thing to find. Shown always would put as many tiles as photos into each rated folder.
- **Only five endings never have an `.xmp` of their own**: `.xmp`, `.aae` (Apple), `.thm` (cameras), `.pp3` (RawTherapee, RawPedia "Sidecar Files - Processing Profiles") and `.dop` (DxO PhotoLab's user guide). I name these two from memory and didn't open the pages. For `.acr` (Camera Raw) I found only forum posts and no page of Adobe, and for `.on1` nothing. So both still hold an `.xmp` back, which loses nothing.
- **Move: a copy, not "it stays and is told".** Nothing is lost either way, but only a copy gives both files their marks. Afterwards the two are independent: a new rating of one doesn't reach the other.
- **Move: asked again right before each `.xmp` file**, not once at the end as a delete does. So each goes right after the last of its files, and stopping halfway doesn't part 400 moved photos from their marks. What couldn't go is known from the command itself. The folder is read for the first one, then at most once a second and for a twentieth of the time. A file that another program saves in between, under the same name, is missed for that long.
- **When the folder can't be read again**, a moved photo gets a copy and the `.xmp` file stays.
- **A file that the plan itself refuses keeps its `.xmp` file**, as before, and the question names it. The photo that goes has no copy then. That is an earlier decision with its own tests (`companionsOfARefusedFile`, `aPairWithARefusedHalf`).
- **Two choices, never three.** When only `.xmp` files belong to the photos, the choices are without them and with them. When more belongs to them, the choices are with the `.xmp` files and with everything. Who wants a RAW file without its ratings there has to show hidden files and delete the `.xmp` file by itself.
- **A move or a copy of a rated photo has no question, so the `.xmp` file can't be left behind there.** That is what "no step more" means. Undoing it is deleting one file.
- **Stop between a photo and its `.xmp` file** of a move or a copy opens the results with that `.xmp` file, because nobody would see that the two are apart.
- **Only the file's own `.xmp` files.** `IMG.jpg.xmp` never goes along with `IMG.CR2`.
- **Files selected one by one** mean these files. An `.xmp` file that was selected itself (with "Show hidden files") stays only for a photo that was selected too and couldn't go, and it brings no photo along.
- **Rename: all or nothing.** If an `.xmp` file can't get its new name, the photo gets its old one back and the dialog stays open with the reason. The other way, a photo with its new name and a message, would leave the two apart, which is what this is to end. If something can't go back, the text says what has which name.
- **Rename: the photo first, then its `.xmp` files, and the copies last.** The copies are made before anything gets a new name, so a full drive changes nothing. A copy takes the time and the write protection over, as a copy of a move does.
- **Rename: a name that is taken stops it**, and the two ways on are another name or "Rename only this file". The second then shows the ratings of the `.xmp` file that is there, as a rename to such a name did before.
- **Rename: after a crash in the middle nothing is finished by itself.** The next start names the photo that has its new name and the `.xmp` file that has the old one, and shows the folder. Finishing a rename that nobody watches is no part of the journal's contract.
- **Rename: RAW files with the same name in two formats** (`IMG.CR2` and `IMG.NEF`) and one `IMG.xmp`: nobody can tell whose it is, so it keeps its name and is listed, as for the other commands.
- **Files in no group: no list of formats.** What could hold an `.xmp` file back takes it along, so also a text file `IMG.txt` beside an `IMG.xmp` that nothing else needs.
- **A copy that is pasted into another program** (e-mail, chat) carries the photos without the `.xmp` files, and a cut hands other programs nothing (decided by the lead).
- **The sentence of a delete without companions** no longer says that `.xmp` files stay: "Other files that share their names stay where they are."

## Checks

Programs changed or new: `sidecar_tiles_ui`, `sidecar_move`, `sidecar_default_ui` (all three new), `asset_group`, `asset_group_ui`, `operation_journal`, `culling_question_ui`, `mark_filter_ui`, `shown_file_identity`, `shown_file_identity_ui`, `folder_grid`, `operation_journal_service`, `operation_journal_ui`.

Two tests of others were adjusted to the new behaviour: `culling_question_ui` no longer expects the `.xmp` files in the count, and `aMarkBesideTheSelection` in `shown_file_identity` turns hidden items on, because it looks at an `.xmp` tile.

For the new default, tests that used an `.xmp` file only to make a question appear now use a JPEG, a video or a name that is taken (`asset_group_ui`, `mark_filter_ui`, `shown_file_identity_ui`). In `asset_group_ui` the tests of the choice itself expect the new one. `folder_grid` looks for the new sentence.

`sidecar_default_ui` has one table for delete, move and copy: whether a question comes, its choices and numbers, both folders afterwards, the notice and the journal. Dragging files to a folder doesn't exist in Glancelot (dropping one on the window opens it), so there is no test for it. There is no command to undo a delete or a move yet either. What is tested is its base: the journal has each file that went, with what was done to it, and a deleted photo and its `.xmp` file are two items of the Recycle Bin.

Fail-before, as one run with the fixes taken back. These must be red, and the rest of the same programs green:

| Taken back | Red |
| --- | --- |
| `.xmp` isn't a hidden item | `sidecar_tiles_ui`: all four; `culling_question_ui` |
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
| The default | `sidecar_default_ui`: the three rows with three photos |
| No question for a copy | `sidecar_default_ui`: "copy", "copy into its own folder" |
| The wording of the first choice | `sidecar_default_ui`: "delete, a RAW file with its JPEG", "delete, all of a RAW file", "move, a RAW file with its JPEG", "move, a RAW file and its JPEG share it" |
| The number in the title | `sidecar_default_ui`: "delete", "delete, without them" |
| The number in the result | `sidecar_default_ui`: "delete, a photo with a video" |
| Only its own `.xmp` files | `sidecar_default_ui`: "copy, only the JPEG has one" |
| One that was selected itself | `sidecar_default_ui`: the two rows "both selected", the two "by itself" |
| The notice after a move | `sidecar_default_ui`: "move, another file needs it", and with 300 photos |
| What a stop leaves apart | `sidecar_default_ui`: `aStopBetweenTheTwoIsSaid`, the two rows "after the photo" |
| One sentence for a photo that is there already | `asset_group_ui`: `movingWithinOneFolderIsANoticeNotADialog` |
| A record with only a path | `operation_journal`: `aRecordWithOnlyAPathKeepsTheCopy`, the empty file (Linux) |

In that run `sidecar_move` keeps "nobody" and "nobody, and another set goes too" green, and `sidecar_default_ui` "delete, no .xmp file", "delete, another file needs it", "move", "copy, a RAW file with its JPEG" and a stop "before the photo".

Failure and cancel: a folder that can't be read, or only partly, for the plan and for the run; photos that can't be moved; a file that comes after the question; the journal of each.

**The two gaps (January 2).** New tests: `aFileInNoGroupFindsItsSidecars`, `sidecarsOfFilesInNoGroupStopAtTheCap`, `aFileInNoGroupIsNumberedWithItsSidecars` (`asset_group`), `filesOfNoSet`, `aRenameTakesThem`, `aCopyForARenameIsAsProtected`, `aRenameSaysThatANameIsTaken`, `aRenameThatFailsPutsAllBack`, `aRenameThatStopsHalfwaySaysWhatIsWhere` (`sidecar_move`), `aRefusedFileOfNoSetKeepsItsSidecar` (`shown_file_identity`), `aRenameWithItsRatingsKilledInTheMiddle` (`operation_journal_service`), `aRenameTakesThem` and seven rows of `whatGoesAlong` (`sidecar_default_ui`). Changed to the new behaviour: `folderAndLinkRequestsNeverGainCompanions`, `renameShowsWhatKeepsItsNameAndRefusesTheSetWithAReason`, `theKeyboardWalksTheChoices` ("rename") and `theSameNameCanBeTriedAgain`.

The first fault run, which has the table above, also takes back both points as a whole. Red there:

| Taken back | Red |
| --- | --- |
| Files in no group | `asset_group`: eleven rows of `aFileInNoGroupFindsItsSidecars` (below), `sidecarsOfFilesInNoGroupStopAtTheCap`, `aFileInNoGroupIsNumberedWithItsSidecars`, `folderAndLinkRequestsNeverGainCompanions` (where links can be made); `sidecar_move`: `filesOfNoSet`, both; `sidecar_default_ui`, `whatGoesAlong`: "delete, a .psd file", "delete, a .psd file beside its photo", "delete, a video alone, without it", "move, a video alone", "move, a .psd file beside its photo", "copy, a video alone", "copy a .psd file into its own folder" |
| A refused file of any format keeps its `.xmp` file | `shown_file_identity`: `aRefusedFileOfNoSetKeepsItsSidecar`, "move" ("delete" was right before too) |
| The rename as a whole | `sidecar_move`: the five rename tests, every row; `operation_journal_service`: `aRenameWithItsRatingsKilledInTheMiddle`, every row; `sidecar_default_ui`: `aRenameTakesThem`, every row; `asset_group_ui`: `renameShowsWhatKeepsItsNameAndRefusesTheSetWithAReason`, and "rename" of `theKeyboardWalksTheChoices`; `operation_journal_ui`: `theSameNameCanBeTriedAgain` |

The eleven rows are "a video alone", "both names", "in other letters", "in other letters, on a drive that tells them apart", "the one in the same letters first", "each its own", "two share one", "asked for too", "a name without an ending", "the sidecar of a photo that stays" and "an export beside its photo". The other five stay green in both runs: "a set that was asked for has it", "nobody knows whose it is", "a file that never has one", "the sidecar alone" and "a file that is gone".

In `shown_file_identity`, `operation_journal_service` and `operation_journal_ui` only the tests named here count in the first run. Its other faults may reach more tests there.

The second fault run takes back single parts:

| Taken back | Red |
| --- | --- |
| A folder has none | `asset_group`: `folderAndLinkRequestsNeverGainCompanions` |
| The shared key | `asset_group`: `aFileInNoGroupIsNumberedWithItsSidecars` and the eleven rows of `aFileInNoGroupFindsItsSidecars` |
| The letters of the file first | `asset_group`: "the one in the same letters first", which the shared key turns red as well |
| Asked again before the rename | `sidecar_move`, `aRenameTakesThem`: "one that came later needs it", "nobody knows" |
| The name up to the last dot, and the ending | the same: "a name with more dots", "an ending in capitals stays so" |
| The record says "copy" | the same: "its JPEG needs one", "a file of another program needs it" |
| The write protection | `sidecar_move`: `aCopyForARenameIsAsProtected` |
| Said before the rename | `sidecar_move`: `aRenameSaysThatANameIsTaken`, every row; `sidecar_default_ui`: the two rows "the name is taken" |
| All or nothing | `sidecar_move`: `aRenameThatFailsPutsAllBack`, every row; `aRenameThatStopsHalfwaySaysWhatIsWhere`, "an .xmp file" |
| The program follows the photo | the same test, "the photo" |
| A middle name for the `.xmp` file | `operation_journal_service`: `aRenameWithItsRatingsKilledInTheMiddle`, "only other letters" |
| The choices | `sidecar_default_ui`, `aRenameTakesThem`: "a RAW file with its JPEG", "a .psd file"; `asset_group_ui`: `renameShowsWhatKeepsItsNameAndRefusesTheSetWithAReason` |
| The reason below the new name | `sidecar_default_ui`, `aRenameTakesThem`: "another file needs it" |

In the second run `aRenameTakesThem` stays green for "no .xmp file", "both styles", "another ending", "only other letters", "a file that never has one" and "a video alone" in `sidecar_move`, and for "no .xmp file", "its .xmp file", "both styles", "without it", "a RAW file with its JPEG, no .xmp file" and "only other letters" in `sidecar_default_ui`.

**The review (January 2).** New tests: `aPhotoOfTheSameNameIsThere`, `aPhotoOfTheSameNameComesLater`, `twoFilesThatShareOneGoTogether`, `aRenameSaysWhoSharesTheRatings`, `aRenameStaysWhenTheyWouldShareUnsaid`, `aRenameTakesOneThatCameLater`, `aCopyThatStaysIsNamed` (`sidecar_move`), `aPhotoOfTheSameNameIsThere`, `aRenameSaysWhoSharesTheRatings` (`sidecar_default_ui`), `aPhotoWithoutItsRatingsIsNamed` (`restart_report`), `ratingsThatStayedBehind` (`restart_report_ui`), `theReportNamesRatingsThatStayedBehind` (`operation_journal_service`, with a program that is really stopped). `aRenameTakesThem` in `sidecar_move` now expects two reads of the folder in each row, and `shown_file_identity_ui` the new word. In `aSidecarStaysWithAPhotoThatCantGo` (`asset_group`) a folder now takes the second name, because a photo there would take that number from the other photo too.

The third fault run takes back these parts:

| Taken back | Red |
| --- | --- |
| A number that another photo has is no free one | `sidecar_move`, `aPhotoOfTheSameNameIsThere`: "another photo has the number" |
| A video beside a photo has its own | the same: "a video has its own"; `aRenameSaysWhoSharesTheRatings`: "a video has its own" |
| Which files never have one | the same: "a file that never has one" |
| A name that is taken is an ordinary collision | the same: "its name is taken"; `sidecar_default_ui`: "copy into its own folder" |
| The names of "the same photo" | the same: "the same photo", "one name is taken as well"; `sidecar_default_ui`, `aPhotoOfTheSameNameIsThere`: "the same photo, moved", "the same photo, copied" |
| Looked at again before the photo goes | `sidecar_move`: `aPhotoOfTheSameNameComesLater`, every row; `sidecar_default_ui`: "another one comes later" |
| What the command itself put there | `sidecar_move`: `twoFilesThatShareOneGoTogether` |
| The line for several files | `sidecar_move`, `aRenameSaysWhoSharesTheRatings`: "more than one" |
| They share it already | the same: "they share it already" |
| Looked at again before the rename | `sidecar_move`: `aRenameStaysWhenTheyWouldShareUnsaid`, every row; `sidecar_default_ui`, `aRenameSaysWhoSharesTheRatings`: "one that comes later" |
| One that came while the dialog was open | `sidecar_move`, `aRenameTakesOneThatCameLater`: "the first one", "the other style", "another file needs it" |
| ... but not a photo's for a video | the same: "it is a photo's, not the video's" |
| The copy that couldn't be removed | `sidecar_move`: `aCopyThatStaysIsNamed` |
| Still its own in other letters, or with another ending | `restart_report`, `aPhotoWithoutItsRatingsIsNamed`: "another ending, so it is still its own"; `operation_journal_service`, `theReportNamesRatingsThatStayedBehind`: "a rename, only other letters" |
| A record that ends at the photo | `restart_report`: "recorded as far as the photo" |
| No numbers for a rename | `restart_report_ui`, `ratingsThatStayedBehind`: "a rename", "a rename, both styles" |
| How many more | the same: "a move, many photos" |

In that run the other rows of these tests stay green, among them "different photos", "skip", "a file of another program", "both styles", "only its whole name", "no .xmp file" and "another name".

The question as a whole, the line of a rename and the names in the notice are taken back in the first run. Red there as well:

| Taken back | Red |
| --- | --- |
| The question | `sidecar_move`, `aPhotoOfTheSameNameIsThere`: the eight rows from "the same photo" to "one name is taken as well"; `aPhotoOfTheSameNameComesLater`, every row; `sidecar_default_ui`: `aPhotoOfTheSameNameIsThere`, every row |
| The line of a rename | `sidecar_move`, `aRenameSaysWhoSharesTheRatings`: every row that expects a text; `sidecar_default_ui`: "another photo", "another photo's ratings", "another photo's ratings, beside its own" |
| The names in the notice | `restart_report`: the five rows that expect one; `operation_journal_service`, `theReportNamesRatingsThatStayedBehind`: every row (only "a move" by this fault alone, the others also because that run has no such rename); `restart_report_ui`: `ratingsThatStayedBehind`, every row |

And in the second run:

| Taken back | Red |
| --- | --- |
| The button waits for an answer | `sidecar_default_ui`: `aPhotoOfTheSameNameIsThere`, every row |
| The label of the line | `sidecar_default_ui`, `aRenameSaysWhoSharesTheRatings`: "another photo", "another photo's ratings", "another photo's ratings, beside its own" |
| A photo that went alone by choice | `restart_report`: "recorded as far as the photo, which went alone" |
| Asked again before the rename (above) | `sidecar_move`: `aCopyThatStaysIsNamed`; `aRenameTakesOneThatCameLater`: "another file needs it", "it is a photo's, not the video's" |

Of the tests that came with the review, only the rows named here count in the first two runs, because their other faults may reach more of them.

**The open points of the review (January 2).** New tests: `ratingsOfTheSameNameAreThere`, `filesOfTwoFolders`, `aCardToAnEmptyFolderAsksNothing`, `ratingsOfTheSameNameComeLater` (`sidecar_move`), `theQuestionSaysWhatIsThere` with a RAW file and its JPEG in two steps, `whatCameLaterIsNamed` (`sidecar_default_ui`). In `aSidecarStaysWithAPhotoThatCantGo` (`asset_group`) the photo that goes alone in a move now gets a number, because an `.xmp` file with its name is there. Red, by run:

| Run | Taken back | Red |
| --- | --- | --- |
| 1 | The question | `sidecar_move`: the thirteen rows of `ratingsOfTheSameNameAreThere` that ask, the seven of `filesOfTwoFolders`, `theAnswerIsForWhatWasAsked`, the two rows of `anXmpFileComesByItself` that ask, `ratingsOfTheSameNameComeLater`, every row; `sidecar_default_ui`, `theQuestionSaysWhatIsThere`: every row but "all of a card"; `asset_group`, `aSidecarStaysWithAPhotoThatCantGo`: "no number is free" |
| 2 | Two folders in one command | `sidecar_move`: the same seven rows of `filesOfTwoFolders`, `theAnswerIsForWhatWasAsked`; `sidecar_default_ui`: "two folders", "two folders, two photos" |
| 2 | The text for ratings that are there, and the button (above) | `sidecar_default_ui`, `theQuestionSaysWhatIsThere`: every row but "all of a card" |
| 3 | What one folder shared already is no question | `sidecar_move`, `filesOfTwoFolders`: "one folder, files of no set"; `aCardToAnEmptyFolderAsksNothing` |
| 3 | A number that an `.xmp` file has is no free one | `sidecar_move`, `ratingsOfTheSameNameAreThere`: "the number has ratings too", "the number has ratings of the other kind" |
| 3 | A video beside a photo has its own | the same: "a video beside a photo" |
| 3 | Which files never have one | the same: "a file that never has one" |
| 3 | A name that is taken is an ordinary collision | the same: "its name is taken"; `filesOfTwoFolders`: "both have their own" |
| 3 | The names of "the same photo", and what the command itself put there | the same: "the same photo", "it brings its own of the other kind, the same photo"; `filesOfTwoFolders`: the two rows "the same photo"; `theAnswerIsForWhatWasAsked`; `sidecar_default_ui`, `theQuestionSaysWhatIsThere`: every row but "all of a card" |
| 3 | Looked at again before the photo goes | `sidecar_move`, `ratingsOfTheSameNameComeLater`: "a.xmp", "its whole name" |
| 3 | The sentence for an `.xmp` file | `sidecar_default_ui`: `whatCameLaterIsNamed` |

The other rows of these tests stay green in runs 2 and 3.

**The second review (`docs/verification/SIDECARS-REVIEW-R2.md`).** The rule that the lead gave: a photo never comes to read or write an `.xmp` file that another photo also uses, or that belonged to another one, without the person having said so. Every place against it, with its test. All are in `sidecar_move`; those marked UI also in `sidecar_default_ui`. "Whole name" is `a.jpg.xmp`, and the other kind is `a.xmp`. "Here" is where a file comes to, or the new name of a rename.

| What meets | Copy, move, paste: the question | Comes after it | Rename: the line | Comes after it |
| --- | --- | --- | --- | --- |
| `a.xmp` comes, another `a` is here | `aPhotoOfTheSameNameIsThere` (UI) | `aPhotoOfTheSameNameComesLater` (UI) | `aRenameSaysWhoSharesTheRatings`: "a photo has the name", "more than one", "a copy goes along" (UI) | `aRenameStaysWhenTheyWouldShareUnsaid`: "a photo" (UI) |
| `a.jpg` comes without any, `a.xmp` is here | `ratingsOfTheSameNameAreThere`: "the same photo" and the next three (UI) | `ratingsOfTheSameNameComeLater`: "a.xmp" | "it has none, and there is one", "its own stays, and there is one" (UI) | "ratings" |
| `a.jpg` comes without any, its whole name is here | "its whole name" | "its whole name" | "it has none, and there is one with its whole name" | "ratings with its whole name" |
| `a.jpg` comes with its whole name, `a.xmp` is here | the two rows "it brings its own of the other kind" (UI) | "a.xmp, and it brings its own of the other kind" | "its own is of the other kind" | "ratings, and its own is of the other kind" |
| `a.jpg` comes with `a.xmp`, its whole name is here | "it brings a.xmp, and its whole name is there" | "its whole name, and it brings a.xmp" | "a.xmp goes along, and there is one with its whole name", "only another ending, ..." (UI) | "ratings with its whole name, and a.xmp goes along" |
| Two of these at once | one question for the set, which names the other photo: `aPhotoOfTheSameNameIsThere`: "ratings with its whole name are there too", `ratingsOfTheSameNameAreThere`: "both kinds are there" | the set stays | "both ways at once", "there are two" | the first one that wasn't said |
| The same name of an `.xmp` file on both sides | the name is taken: a number or skip, `aPhotoOfTheSameNameIsThere`: "its name is taken" | nothing is replaced: `asset_group`, a name that appears after the plan | `aRenameSaysThatANameIsTaken` | `aRenameThatFailsPutsAllBack`: "the name is taken by then" |
| An `.xmp` file that was picked itself, `a.xmp` or a whole name | `anXmpFileComesByItself`, every row | as in the first row | "an .xmp file by itself", "an .xmp file by itself, with a whole name" | "a photo, and an .xmp file gets its name by itself" |
| Files of two folders in one command, both kinds | `filesOfTwoFolders`: the five rows that ask, and "the second has the other kind", "the first has the other kind" (UI) | they are known | one file at a time | |
| The number that "Different photos" gives | "another photo has the number", "the number has ratings too", "the number has ratings of the other kind" | as above | none | |
| "Same photo", and a third file | `theAnswerIsForWhatWasAsked` | as above | | |
| What shared one where it comes from | no question: `twoFilesThatShareOneGoTogether`, "one folder, ...", `aCardToAnEmptyFolderAsksNothing` | | "they share it already" | |
| The file that stays needs it too | a copy goes along: `whoKeepsIt` | asked again: `whoKeepsIt`, the rows with a late file | a copy: `aRenameTakesThem` | "one that came later needs it" |
| Taken back | a transfer has no take-back in the app | | everything has its old name, so nothing is shared: `aRenameThatFailsPutsAllBack`; a copy that stays is named: `aCopyThatStaysIsNamed` | |

What the table leaves out on purpose: "Only the selected files" of a delete and "Rename only this file" leave an `.xmp` file behind because the person chose that. Commands other than the ones in the table aren't part of this bundle.

Also new: `aPhotoAtTheEndOfALongRecordIsNamed` (`restart_report`), a record of 4,200 items. Each page looks for a cancel first. No test stops it in the middle. Notes 3 to 6 of that review are for 1.1, as the lead decided.

| Run | Taken back | Red |
| --- | --- | --- |
| 1 | The names in the notice | `restart_report`: `aPhotoAtTheEndOfALongRecordIsNamed` |
| 3 | The whole record | `restart_report`: `aPhotoAtTheEndOfALongRecordIsNamed` |
| 3 | The other kind, for what comes | `sidecar_move`, `ratingsOfTheSameNameAreThere`: the two rows "it brings its own of the other kind"; `ratingsOfTheSameNameComeLater`: "a.xmp, and it brings its own of the other kind"; `filesOfTwoFolders`: "the second has the other kind" |
| 3 | The question names the other photo | `aPhotoOfTheSameNameIsThere`: "ratings with its whole name are there too"; `ratingsOfTheSameNameAreThere`: "both kinds are there" |
| 3 | The other kind, for a rename | `sidecar_move`, `aRenameSaysWhoSharesTheRatings`: "its own is of the other kind", "a.xmp goes along, and there is one with its whole name", "only another ending, and there is one with its whole name", "both ways at once"; `sidecar_default_ui`: "another photo's ratings, beside its own" |
| 3 | An `.xmp` file that is renamed by itself | `aRenameSaysWhoSharesTheRatings`: the two rows "an .xmp file by itself" |
| 3 | A whole name that was picked itself | `anXmpFileComesByItself`: "the photo of that whole name" |
| 3 | The sentence after a cut | `sidecar_default_ui`: `whatCameLaterIsNamed`, with the sentence for an `.xmp` file above |

## Notes of the review that stay as they are

- For 1.1: a video that gets the name of a photo with an `.xmp` file is told that it will show those ratings, which it won't.
- Notes 3 to 6 of the second review, for 1.1: a file in no set is numbered by itself, how old the look again can be on a slow drive, and two details of texts.
- Note 2: two choices that do the same, where the whole set would take nothing more than the first choice.
- Note 3: the two halves of a pair moved one after the other. The second one's `.xmp` file finds the name taken, so the question is the ordinary one about a name, with a number or skip and without "Same photo". When the second one brings no `.xmp` file, the new question comes.
- Note 4: a stop between a photo and its `.xmp` file leaves them apart, and says so.
- Links: nothing changes, as the lead decided.
- For 1.1, accepted for 1.0 by the lead: the notice after an interruption is lost if the program is closed before somebody has read it.

## Files and grant

Inside the brief, except: `CollisionPolicy::KeepNames` in `include/glancelot/copy_move_service.hpp` (one value at the end, and comments), `src/app/restart_report.{hpp,cpp}`, `ui/RestartReport.qml`, `ui/UiRadioButton.qml` (`tabStop`, for a group with nothing chosen) and `docs/contracts/OPERATION-JOURNAL.md`, all for the review. Also `include/glancelot/file_operation_service.hpp` (a comment only, which listed `assetInOrder`), the two adjusted tests above, and `docs/handoff/C2B-HANDOFF.md` (the brief asks for the correction). For the rename: the comment of `planRename` in `include/glancelot/mutation_service.hpp`, `copyToTemporary` in `src/app/copy_safety.hpp`, `docs/SUPPORTED-CAPABILITIES.md` (one sentence).

## Unverified

- Windows, as a whole. The plan for that machine is with the lead.
- The wait of the window while 20,000 `.xmp` files stay: `manyThatStay` logs it and sets no limit.
- How long the preview of a rename takes in a very large folder on a slow network drive: it lists the folder once more to say whose ratings are shared, also for a photo without an `.xmp` file and for "Rename only this file". It runs on a worker, and right before the rename a photo without an `.xmp` file asks for four names only.
- How a rename with an `.xmp` copy feels on a slow network drive: it reads the folder once more right before the rename, and saves the copy to the drive. Nothing of that runs for a photo without an `.xmp` file.
- How long a paste takes in a very large folder on a slow network drive: the destination is listed once for the plan, as before, and now again right before the first file goes, also for photos without an `.xmp` file. Both run on a worker.
- No test covers the timing flag in the performance log (an `.xmp` file that stays is no cancelled delete).
- A real drive that can't confirm that files are saved, with an `.xmp` copied in a move on one drive.

## Open questions for the lead

- `.acr` and `.on1`: add them to the list once a page of the maker says what they are.
