# SIDECARS review, round 2: the fixes

**No compile or run evidence exists for this head: the logs of `e76fc762` were still empty when this was written. Every "holds" below counts only once the head is built and the rows under "For the lead to check" are right.**

- Pull request 195, branch `claude/sidecars`
- Reviewed: `git diff 1d966991 e76fc762`, without what came with the merges of `lead/integrate-25`
- Reviewed head: `e76fc7620813669b94e411716bde180e0b3cda5b`
- By reading only, by a reviewer who didn't work on the bundle. What the lead had decided was taken as given.

## Verdict: CHANGES REQUIRED

| Part | Verdict |
| --- | --- |
| Move, copy and paste ask when a photo of the same name is already there | CHANGES REQUIRED: B3, which the lead has |
| The look again before each file goes | APPROVED, conditional on the build and the runs |
| Rename says who shares the ratings | CHANGES REQUIRED: B2 and B3, which the lead has |
| The notice after an interrupted rename or move | CHANGES REQUIRED: B1 |

The fixes are small. A re-review of the fix diff is enough.

## Blocking

**B1. The notice after an interruption doesn't name the photo in a large move.**

- *Where.* `apartFrom` in `src/app/restart_report.cpp` (lines 413-436) reads the record from its first item, at most `kMaxPages` = 64 pages of `kMaxIntentBatch` = 64. That is the first 4,096 items. One move can have 100,000.
- *Scenario.* More than about 2,050 photos with an `.xmp` file each are moved to another folder. The computer stops after item 4,096, between a photo and its `.xmp` file. Each `.xmp` file runs right after its photo, so the two that were parted are at the end of what was recorded, which is never read.
- *What the person sees.* "A change to your files was cut short", with the two numbers. No name, no folder, no "Show". The photo has no stars in its new folder, and the grid hides the `.xmp` file in the old one. Nothing is lost, but this is what B2 of the first round was about, and a large move is the one most likely to be interrupted.
- *Smallest fix.* Read the whole record, which has at most `kMaxItemsPerOperation` items, on the worker as now. Look whether it was cancelled at each page, and find the `.xmp` file by its key instead of comparing each photo with each one (lines 445-455), because the two lists can then be long. Reading only the last pages isn't enough: what failed earlier in the move is shown when the command ends, so after a crash nobody has seen that either.
- *Test.* No test has more than a few items. Add a record with more than 4,096 whose last photo is done and whose `.xmp` file isn't. It fails today.

**B2. One point about the line in the rename dialog.** The lead has the scenario, the lines and a proposed fix. No test row covers it.

**B3. One case that the question, and the line in the rename dialog, leave out.** The lead has the scenario, the lines and a proposed fix. Two test rows and a sentence of `docs/contracts/ASSET-GROUP.md` say the opposite today and change with it.

## Not blocking

1. **(1.0) One point about a command with files from two folders.** No selection in the app can hold such files today, so nobody can reach it. The lead has the details.
2. **(1.0) "Paste again to choose." after a cut.** When at least one file was moved, the cut is used up and the clipboard is empty, so pasting again does nothing (`ui/TransferFlow.qml`, lines 333-336). For a move, say "Cut it and paste again to choose."
3. **(1.1) "New names" and files that are in no set.** A RAW file, its JPEG, their video and the `.xmp` files get one number, and it is free for all of them. A file that is in no set, such as a `.psd`, is numbered on its own. The lead has the details.
4. **(1.1) How old the look again can be.** Up to one second plus twenty times what the listing takes, as the contract says. On a drive that needs ten seconds for a listing, that is minutes.
5. **(1.1) A reason that isn't quite right.** In a rare order of names, a file is left with "came into the folder after you confirmed" although the other one was there before. The file stays, so it is safe.
6. **(1.1) One more point about the line in the rename dialog.** The lead has it.

## What was looked at, and holds

- **A question isn't answered by accident.** Nothing is chosen at first, the button is off and Cancel has the focus. Enter does nothing on the choices until one is picked, and a held arrow key is ignored. Each paste starts without an answer. An answer stays only for the same plan in the same dialog, and the person still has to press the button. The paths that run without a dialog never run with such a row.
- **`KeepNames`.** Only the confirmed dialog takes it, and it is turned into "keep both" with the agreed names before the run. No number of it is stored, no other `switch` needs it, and older callers would treat it as "keep both".
- **Names.** Numbers avoid files that are there, `.xmp` files that are there, and names given out in the same command. The record and undo have the name that was really used.
- **Skip** leaves the whole set, so no `.xmp` file goes without its photo, and the count in the dialog agrees with that.
- **Nothing is replaced.** A file that nobody was asked about stays, with the reason.
- **Rename.** An `.xmp` file that appears while the dialog is open goes along. When another file has come, the rename stops, names it, and the next press goes on. Copies that are left are named.
- **Time.** The plan and the run work on workers. The destination is listed once for the plan and once before the first file, then seldom. Matching uses lookups by name, so 50,000 files there and 5,000 photos in one paste bring no quadratic work.
- **Merges.** The three merge commits have exactly the trees that Git makes of their parents, so none needed a hand.
- **Texts.** Right for one and for many, and all in the catalog. Long labels wrap and the dialog scrolls. Nothing was rendered, so 200 % text in the smallest window is unverified.
- **Tests.** No fixed sleeps, and no deadline under 10 s. By reading, the faults hit the lines that the new rows are about.
- **Compile errors:** none found by reading, tests included. No new code that only Windows compiles. That is no substitute for a build.

## For the lead to check in the logs

- *Plain run*, all green, no new QML warnings:
  - `sidecar_move`: `aPhotoOfTheSameNameIsThere`, `ratingsOfTheSameNameAreThere`, `filesOfTwoFolders`, `aCardToAnEmptyFolderAsksNothing`, `ratingsOfTheSameNameComeLater`, `aPhotoOfTheSameNameComesLater`, `twoFilesThatShareOneGoTogether`, `aRenameSaysWhoSharesTheRatings`, `aRenameStaysWhenTheyWouldShareUnsaid`, `aRenameTakesOneThatCameLater`, `aCopyThatStaysIsNamed`, `aRenameTakesThem`
  - `sidecar_default_ui`: `aPhotoOfTheSameNameIsThere`, `theQuestionSaysWhatIsThere`, `whatCameLaterIsNamed`, `aRenameSaysWhoSharesTheRatings`
  - `restart_report`: `aPhotoWithoutItsRatingsIsNamed`; `restart_report_ui`: `ratingsThatStayedBehind`; `operation_journal_service`: `theReportNamesRatingsThatStayedBehind`
  - `asset_group`: `aSidecarStaysWithAPhotoThatCantGo`
  - whole programs: `shown_file_identity_ui`, `copy_move`, `long_paths`, `dialog_frame_ui`, `mutation`
- *Fault runs 1 to 3*: exactly the red rows of the tables in `docs/handoff/SIDECARS-HANDOFF.md`.
- *Windows*: the build with MSVC, and the same rows.
- After the fixes: the new rows for B1, B2 and B3, red without the fix.

# The fixes of B1 to B3

**No compile or run evidence exists for this head either: the logs of `2ac95a16` were still empty when this was written.**

- Reviewed: `git diff e76fc762 2ac95a16` and nothing else, by the same reviewer, by reading only
- Reviewed head: `2ac95a166fc77d94ce17b199283e3dac0a82a4e0`

## Verdict: APPROVED, conditional on the build and the runs

| Point | Result |
| --- | --- |
| B1 | Fixed. The whole record is read page by page, each page looks for a cancel first, and the `.xmp` files are found by key. Each page starts from the scan that is kept in memory, so the time grows with the length of the record and not with its square. |
| B2, B3 | Fixed, in the question, in the look right before the files go, in the line of the rename dialog and in the look right before the rename. |
| Note 1 | Fixed for the order that the new test has. See below for the other order. |
| Note 2 | Fixed, with both sentences in the catalog. |

Nothing blocking was found, and no compile error by reading, tests included. The three fault patches apply to this head.

## Not blocking

1. **(1.0, one sentence and one row) The table of the handoff has no row for two files of one name where nobody has an `.xmp` file that both read yet.** No question comes then, as was decided and as the tests expect. But the first mark can make one that both read. The rule in ASSET-GROUP.md now says "never", so it should name this as the limit of the rule.
2. **(1.1) Note 1 in the other order of the files.** Nobody can reach it today. The lead has the details.
3. **(1.1) The table doesn't name the files that the start-up check puts back.** They return to their own old name and replace nothing. One row that says so would complete it.

## For the lead to check in the logs of `2ac95a16`

- *Plain run*, all green, no new QML warnings. The rows listed above, and these new or changed ones:
  - `sidecar_move`: every row of `ratingsOfTheSameNameAreThere`, `filesOfTwoFolders`, `ratingsOfTheSameNameComeLater`, `aRenameSaysWhoSharesTheRatings`, `aRenameStaysWhenTheyWouldShareUnsaid`, `anXmpFileComesByItself`; `theAnswerIsForWhatWasAsked`; `aPhotoOfTheSameNameIsThere`: "ratings with its whole name are there too"
  - `sidecar_default_ui`: `theQuestionSaysWhatIsThere`: "it brings its own of the other kind"; `whatCameLaterIsNamed`; `aRenameSaysWhoSharesTheRatings`: "another photo's ratings, beside its own"
  - `restart_report`: `aPhotoAtTheEndOfALongRecordIsNamed`, and how long it takes
- *Fault runs*: exactly the red rows of the handoff. Above all in run 3: `aPhotoAtTheEndOfALongRecordIsNamed`; the two rows "it brings its own of the other kind"; "a.xmp, and it brings its own of the other kind"; "the second has the other kind"; "its own is of the other kind"; "a.xmp goes along, and there is one with its whole name"; `theAnswerIsForWhatWasAsked`.
- *Windows*: the build with MSVC, and the same rows.
