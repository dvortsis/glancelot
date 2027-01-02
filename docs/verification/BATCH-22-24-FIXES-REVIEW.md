# Batches 22 and 24: review of the late fixes

| Part | Range | Verdict |
| --- | --- | --- |
| A, batch 22 (PR 176) | `c3bdd46561239cde39f3cb77c1a8f46fb5fb8288..8326ee4a128d9ea6a3097f61bc654cb8eeba8a39` | **CHANGES REQUIRED**, one small point |
| B, batch 24 (PR 182) | `8cea45725592cebeaae8ba56374f8f1d25d89602..72cc7ef70ccc9593e2921258d0761918485c6a7c` | **APPROVED by reading**, if the runs named below are as they should be |

Reviewer: fresh, wrote none of it. Method: reading, and the logs that existed. Nothing was built or run for this review. Commits after `72cc7ef7` on `lead/integrate-24` are not covered.

## Part A: batch 22

### Blocking

**A1.** Private finding, `src/app/copy_move_service.cpp`. The details went to the lead. The fix is small and needs new test rows. A review of that diff is enough afterwards.

### What is right

- **The shadowed constant.** Inside an item, `notConfirmed` meant "it isn't the file you confirmed", so the comparison in `takeBack` never matched, and a whole copy was called unfinished. All three places that meant the other text now say `anotherFile`, and none was missed. The Windows run of `b1f6f74c` shows the fault before the fix: `aWholeCopyThatCannotBeChecked` got `CopyLeft`.
- **It repairs a second place.** A folder that couldn't be checked, and of which nothing was moved, failed with "it isn't the file you confirmed". It now says that the check wasn't possible. The handoff doesn't mention this.
- **`mismatch` moved up** and keeps its text and its uses.
- **What is removed, and when, is unchanged.** Only the code that is reported differs. The journal is settled before with the reason itself, so no new code gets into it.
- **Nothing else reads the codes.** Only `failureText()` does. No new code begins with another one, so none is taken for another. The line "Files that weren't transferred are still where they were" still shows for both.

### Is the text true?

A1 aside. These are the cases that this change gives other words, when the copy can't be removed:

| What happened | Code | True? |
| --- | --- | --- |
| The drive reported an error for the contents or the name | `CopyNotSaved` | Yes |
| Cancelled while it was saved or compared; no name was free; the name couldn't be given; it couldn't be recorded | `CopyStays` | Yes. It doesn't say which of these it was (A2) |
| Nobody can say whether it is saved, and it has its name | `CopyNotChecked` | Yes |
| The same, still under its temporary name | `CopyStays` | Yes |
| Cancelled, or an error, before the last byte | `CopyLeft` | Yes |
| The copy has another size than the original | `CopyLeft` | Not when another program made it longer (A3) |

### Not blocking

- **A2.** `CopyStays` gives no reason when the name was taken or couldn't be given. The text before didn't either.
- **A3.** A copy that another program made longer is called "not fully copied", and the comment above the new test says that this is for missing bytes only. The text points to the right file, so it does no harm.
- **A4.** `ui/TransferFlow.qml`, `onItemFinished`: the expression that recognises an error of the drive knows "Could not save the copy" but not `CopyNotSaved`. If other copies of the same paste couldn't be confirmed, and that was reported first, the line above the list keeps the milder reason. Add the code to the expression.

### The two QML lines in `SavingMarks.qml`

Right. "Close anyway" now closes its own question, in the way that a drive that doesn't answer already did. `Main.qml` asks `transferFlow` first and the marks last, so nothing can refuse the close after the question has gone. When all marks were saved in the same moment, the window closes as before.

### The merge `b63df4bb`

Nothing was lost. `git show --remerge-diff` is empty. Against `166bcaee` only the two files of `eae6e318` differ, and by the same lines.

### The tests that were called wrong

| Test | Test or app? |
| --- | --- |
| `companionSummaryIsBounded` | Test. 400 JPEG files were listed and never written. A file that isn't there is left out, as it should be |
| `starsThatNobodyCouldTell`, "darktable's" | Test. `QString::count()` with a regular expression counts overlapping matches, so each leading space gave one more |
| `thePreviewBesideTheGrid`, "another tile" | Test. It chose in the model alone. A click and a key go through the grid's `select()`, which also says that the person chose |
| `aDeepTreeIsCopiedAndABottomlessOneIsReported` | Test. Both of its Windows failures came from the limit for long paths, which is decided and tested elsewhere |
| `theWindowIsSavedBeforeTheMarks`, key 5 did nothing | App, a small one: the question stayed open in a closed window. Fixed, and nobody can meet it |

### Runs for part A

Done: `b22-a6558d7e-three.log` is `a6558d7e` with the diff `b63df4bb..8326ee4a` as a patch. `copy_move_service.cpp` is the same file as at `8326ee4a`. It compiles on Linux, and `asset_group`, `asset_group_ui` and `operation_journal_service` are green. The run of `b1f6f74c` has `3ebd8e7f` and `166bcaee` in it, with `xmp_engine`, `shown_file_identity_ui`, `input_layout_ui` and `closeAnywaySaysHowManyPhotos` green.

Still to be seen, at the head with A1 fixed:

1. Linux: `operation_journal_service`, `asset_group` and `asset_group_ui` green, with the new rows for A1, and those red without the fix.
2. Windows: `aWholeCopyThatCannotBeChecked`, all 6 rows of `aWholeCopyThatStaysIsNotCalledUnfinished`, both rows of `aDeepTreeIsCopiedAndABottomlessOneIsReported`, all 4 rows of `aCopyThatStaysBehindIsSaid`, and `long_paths` green.
3. The fault run "faults" for the words. Red: `aWholeCopyThatCannotBeChecked` (Windows); `aWholeCopyThatStaysIsNotCalledUnfinished` in the rows about the name, the contents, compared and saved; `aCopyThatStaysBehindIsSaid(not saved, unreadable)`; `whatCouldNotBeCheckedIsSaid` in the two new rows.
4. The fault run "mismatch". Red: only `aWholeCopyThatStaysIsNotCalledUnfinished(another program wrote to it)`.
5. `b22-166bcaee-fault-anyway`: `closeAnywaySaysHowManyPhotos` red at line 808 of `culling_ui_tests.cpp`.

## Part B: batch 24

Nothing blocks.

### Does a listing ever touch a photo of another folder?

No. `src/app/compare_follow.cpp` has three loops, and such a pane gets through each without a change:

1. The first stops before it looks at the listing, so nothing is known about the pane's file (`mine.known` is false) and `listed` stays false.
2. The search for a new name compares only files that are known on both sides (`isFile()`), so it can't take a file of the open folder for this photo, also not one with the same name.
3. The rules are skipped (`!listed`). The last loop then has nothing to do: the answer stays `Keep`, with the path, the contents and the flags as they were.

If the photo is renamed, deleted or replaced in its own folder, its picture stays, and the next command finds out: delete, rename, paste and export compare the file with the one that was shown. `fileCommandsLeaveAnotherFileAlone` covers this.

### Do the photos of the open folder follow as before?

Yes. `listed` is true for exactly the panes that passed the first test before, and for them no line has changed.

### The note in `CullingBar.qml`

Right. It can't start during a comparison, its timer stops when one begins, and it is hidden at once. So it can't come back afterwards. A mark that failed has a notice of its own and isn't affected.

### Not blocking

- **B1. A rating in a comparison goes by path.** Nothing watches the other folder. If another program puts a different photo under the name of a compared one there, the pane shows the earlier picture until the comparison ends, and a rating goes to the new photo. That is N2 of `BATCH-22-MERGE-REVIEW.md`, which was decided not to block, but here it can last for the whole comparison and not only for a moment. Whoever takes up N2 should cover this case.
- **B2. Two of the five new rows can't fail through this fault.** In `photosOfOtherFoldersAreLeftAlone`, "on its way" and "gone" were kept before the fix too. They are worth having, but they aren't evidence for it.

### The tests that were called wrong

| Test | Test or app? |
| --- | --- |
| `theNumbersAsTheyWereTellOfAnExchange` | Test. The real worker always sends `sourceToken`, empty if it can't prove anything. `DecodeClient::responseSourceToken()` refuses an answer without it, as it should |
| `theWindowIsSavedBeforeTheMarks`, the sidecar is missing | Test, as far as can be read: a PNG gets `p2.png.xmp`, and the test read `p2.xmp`. The old log can't show that the mark was written in time. Only the green run does, so it is a condition below |
| `aKeyInAComparisonMarksTheSelectedPhoto`, `p4.xmp` and `p1.xmp` are absent | Test. Those names were never possible. The list of all sidecars can fail |
| The same, X and then U | Test. Two quick keys can become one write with nothing in it |
| `photosOfOtherFoldersAreLeftAlone`, `fileCommandsLeaveAnotherFileAlone` | App, as the handoff says. For the second this is by reading, until fault run a shows it |

### Why was the bar or its note visible in the comparison?

My reading: it was the note, not the bar. It isn't proven.

- **Not the bar.** `allowed` in `Main.qml` needs `!app.comparing`. The lines right before the red one found the marks on the panes, so the comparison was there. A binding that had got stuck would have left a "binding loop" warning, and the log has none.
- **The note** is the only part that can lag, because it fades out for 150 ms after it is no longer wanted. But no key can start it during a comparison. So it has to come from a mark made before.
- **Where from.** The row itself marks nothing before it compares. The last mark outside a comparison is `rate-1` in `theNextUnreviewed`, two functions earlier. Its 1.2 s go on while tests change, and `elsewhere` shows the note for a photo of a folder that is no longer open, also beside the bar. That needs the row "staying" to take about a second or less. The log has no times for it, so this is possible and no more.

If this is right, `81401b6e` removes the cause, because the first comparison stops the timer. If the row is red again, the note is ruled out by `!comparing`, it was the bar, and the new text says which condition let it through. Either way it is a matter of looks and touches no photo and no rating.

### Runs for part B

The logs of `72cc7ef7` were empty, so **nothing shows yet that this head compiles.**

1. `b24-72cc7ef7-red` and `-beside`: `compare_follow`, `compare_panes`, `compare_panes_ui` and `culling_ui` green. By name: all 5 rows of `photosOfOtherFoldersAreLeftAlone`, `aPhotoOfAnotherFolderStays`, `theNumbersAsTheyWereTellOfAnExchange`, `fileCommandsLeaveAnotherFileAlone`, both rows of `aKeyInAComparisonMarksTheSelectedPhoto`, `aMarkFromBeforeIsntSaidInAComparison`, `aMarkThatCantBeRecordedIsTakenBack`, `theWindowIsSavedBeforeTheMarks`.
2. `b24-72cc7ef7-fault-a`. Red: `photosOfOtherFoldersAreLeftAlone` in its three "shown" rows, `aPhotoOfAnotherFolderStays`, `fileCommandsLeaveAnotherFileAlone` with "The selected photo isn't shown" in its text, and `aMarkFromBeforeIsntSaidInAComparison` at line 276, right after the comparison began. If "going on after a mark" is red there too, its text says whether the note was carried over, which would settle the question above.
3. `b24-72cc7ef7-fault-b`. Red: `aMarkFromBeforeIsntSaidInAComparison` at line 279 (`wanted`), both rows of `aKeyInAComparisonMarksTheSelectedPhoto` and `aMarkThatCantBeRecordedIsTakenBack` at the list of sidecars, and `theWindowIsSavedBeforeTheMarks` at the rating.
4. Windows: the same four programs green. None of this has run there.

If `fileCommandsLeaveAnotherFileAlone` stays green in fault run a, its red result had another cause, and that has to be found before the batch lands.
