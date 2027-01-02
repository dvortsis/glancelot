# C2B review, round 3: which sidecars go

**No build yet.** When this was written, no log showed that this head compiles: the five logs of `4c17aedb` were empty. The verdict comes from reading alone and counts only with the runs under "What the lead checks".

- **Verdict: APPROVED, on condition of those runs.** Nothing blocking was found.
- Pull request: 186, branch `claude/c2b`
- Reviewed: `git diff b73e6b36736198667cdbe1444ce43b015bfc986c 4c17aedb9f4a0c3e5e643677c04a5fabed8483ec`. Only the handoff changed after that.
- Reviewer: fresh context, no part in the packet or in the earlier reviews. Line numbers are those of `4c17aedb`.

## Why no sidecar goes too early

The look right before the sidecars go decides, and it is strict. `SidecarRule::look` (`file_operation_service.cpp:303`) then counts every file that is still listed in the folder, unless it is a sidecar or a folder. It doesn't ask whether that file was meant to go. So a mistake in the plan, such as with upper and lower case or an old list, can only make the number in the question wrong.

| Case | What happens |
|---|---|
| Names in other case, `IMG.xmp` and `IMG.jpg.xmp`, two dots, no extension, unknown formats | Both ways of naming are compared without case, for any format. In doubt the sidecar stays |
| Live Photo | The video keeps `live.mov.xmp`, and both if it was part of the command. `live.xmp` goes with the picture, as decided |
| Links and hard links | A link counts as a file that stays. A second name of one file keeps its own sidecar |
| A folder that can't be read, ends with an error, or looks empty | The sidecar itself must have been seen in the listing (`listed`), or it stays |
| A photo that can't be moved, or has changed | It is still in the folder, so its sidecar stays |
| A photo that vanished without this command | `waiting_` still has it, so its sidecar stays, with a reason of its own |
| Stop | Nothing goes after it, also when it comes during the look |
| Several folders | The sidecars of each folder come after the last file of that folder, and each folder has its own look |
| Online-only files, network drives | They are in the listing like any other. Read only, not tried |

With "only the selected files", a sidecar stays only for a file that was selected too, as decided.

## Not blocking

1. **The sentence for two names of one file.** "It's inside another item that's already included." is wrong there, because that file stays. `planDeletion` (`file_operations.cpp:394`) knows which of its three cases it is, and could say so with its message, as `kAnotherFolder` does. Proposed:
   - another name of the same file: "It's another name of a file in this list, so it stays in place."
   - inside a folder that goes: the sentence of today
   - the same path twice: "It's already in this list."
2. **Helper files of other programs hold the sidecar back.** `.AAE` of an iPhone, `.THM`, `.pp3` and `.dop` count as files that may need `IMG.xmp`. The rule says so, but an iPhone photo that was edited on the phone then always leaves its `.xmp` behind, and the question says "It stays, because “IMG_1234.AAE” may need it." For the lead: a short list of endings that never have an `.xmp` of their own would avoid that.
3. **A sidecar that is left over isn't quite harmless.** The handoff says that it does no harm. But it still says "rejected", so a later photo with the same name in that folder shows as rejected. That makes point 2 worth doing. After Stop it can be all sidecars of the photos that have gone, no longer those of one photo.
4. **The notice isn't read out.** "… “IMG.xmp” stays, because another file may need it." is shown as `success` (`DeleteFlow.qml:461`), and `showNotice` announces only `alert` and `warning`. The file's own comment has `warning` for "it was done, with a word about it". Use that, or announce the text.
5. **Two sentences that can be untrue.**
   - "“%1” is still there and may need it" is also said of a file that came while the question was open. "It stays in place, because “%1” may need it." is true for both, and the question uses it already.
   - If a photo is gone before the plan, the list of companions says that "“b.jpg” may need it", next to "It no longer exists."
6. **Work on the interface thread.** The folder is read on the worker only. But `describeKept` (`:444`) runs in the handler of the finished plan and builds a map of all sidecars that stay. With thousands of them that is still short, next to the list of targets that is made there too. `theQuestionInALargeFolder` has none that stay, so its time doesn't show it. It could run on the worker.
7. **`assetInOrder` is now the same as `asset`.** Order and rule are the same for each scope. The name can go.
8. **Old words and flags.** The comment of `LeftInPlace` in `asset_group_internal.hpp` ("Only a photo that the same command refuses holds a sidecar back") is no longer true for a deletion. The timing record still gets `Cancelled` when only sidecars stayed (`:783`).
9. **With many photos the question doesn't say how many sidecars stay.** They are single rows among up to 512, most of which say "Included". A line such as "40 .xmp files stay, because other files may need them." would do, and the text exists for the notice already.
10. **Cases without a test:** two folders in one command, a folder that is called `IMG`, and a listing that ends with an error after some files. The code is right in all three.

## Questions of the brief

**Is the question short and true?** Apart from points 1 and 5, yes. It names the file that each sidecar stays for. The numbers are those of the list that is then carried out.

**Undo and the journal.** Glancelot has no Undo of its own for a move to the Recycle Bin. The list of results says so, and the journal notes none. Everything comes back by restoring it from there, photos and sidecars as single items. The new order changes nothing about that:
- After Stop or a crash between the two steps, the photos are in the Recycle Bin and their sidecars still in the folder. A restored photo finds its sidecar again.
- Each batch is in the journal before its first file is touched, and a sidecar that stayed is noted as not done.
- Nothing relies on the old meaning of `Completed`. The report after a restart looks at interrupted operations, and counts such items as not started, which is true.

**Cost.** One more listing for the plan and one for the run, both on the worker. Memory grows with the sidecars of the command and the files that hold one back, not with the folder. Stop and Cancel are looked at for each entry of the listing. A drive that doesn't answer holds the worker, as it does in every other listing.

**The two tests that say the opposite now** (`planScopedAssetListsAndTrashesTheIncludedList` and `choosingAssetTrashesWhatItShowsAndIsNotRemembered`): right. `IMG.tif` stays, so `IMG.xmp` stays with it. Who wants it gone can select it and choose "Only the selected files".

**The new tests** can each fail for the reason that they name. I read the four fault patches: they apply to this head, and their faults in the sidecar rule hit the lines that the handoff names. There are no fixed sleeps, and no deadline under 10 s.

**Smaller points of round 2.** The unreadable rating behind a rejection, the key for a lost mark, the three passes through the files, and the reason for a photo that is gone: all done.

**Compile errors.** I looked for them and found none.

## What the lead checks

1. `c2b-4c17aedb`, plain: it compiles, and every program of the handoff's list is green. Above all:
   - `asset_group`: `planScopedAssetListsAndTrashesTheIncludedList`, `sidecarsGoAfterTheirPhotos` (three rows), `onlySidecarsGoWithThePhotos`, `aSidecarStaysWithEveryFileThatNeedsIt` (68 rows on Linux), `aVideoKeepsItsSidecar`, `aSidecarStaysWithWhatIsLeft` (two rows, not skipped), `aSidecarStaysInDoubt` (six rows), `sidecarsAmongTheNamedFiles`, `sidecarsStayWhenTheirFolderCantBeRead` (four rows), `stopWhileTheFolderIsReadAgain`, `theFolderIsReadOnceEachTime`
   - `asset_group_ui`: `aSidecarThatStaysIsSaidInTheNotice`, `choosingAssetTrashesWhatItShowsAndIsNotRemembered`
   - `operation_journal_service`: `aSidecarThatStaysWithItsPhotoIsNoStop`
   - `mark_filter_ui`: `aPhotoThatStaysKeepsItsSidecar`, `rejectedPhotosGoThroughTheConfirmation`
   - `meta_roles`: `whetherTheRatingIsKnown`, the row "JPEG, a rejection in XMP, and 99 in EXIF"
   - `shown_file_identity`: `companionsOfARefusedFile`, `aPairWithARefusedHalf`, `aSelectedSidecarOfAPhotoThatStays`
   - `diagnostics` and `translation_coverage_ui`
2. `culling_question_ui`: green in less than about 200 seconds, and its line doesn't end with "not every .xmp file could be checked".
3. `faults1` to `faults4`: each compiled, and exactly the rows red that the handoff lists. For this round above all `asset_group`:
   - `faults1`: `aSidecarStaysWithEveryFileThatNeedsIt` (the rows "comes"), `sidecarsAmongTheNamedFiles`, `stopWhileTheFolderIsReadAgain`, and `aSidecarStaysInDoubt` (the rows "while the question is open")
   - `faults2`: `aSidecarStaysWithEveryFileThatNeedsIt` (the rows "is there"), `aSidecarStaysWithWhatIsLeft`, `sidecarsStayWhenTheirFolderCantBeRead`
   - `faults3`: `sidecarsAmongTheNamedFiles`
   - `faults4`: `aVideoKeepsItsSidecar`, `aSidecarStaysInDoubt` (six rows), and in `operation_journal_service` `aSidecarThatStaysWithItsPhotoIsNoStop`
4. On Windows: the same programs `asset_group`, `asset_group_ui`, `operation_journal_service`, `shown_file_identity`, `mark_filter_ui` and `culling_question_ui`.

## Unverified

- Compiling, on either system, and every test
- Windows with a real Recycle Bin, network drives and online-only files
- Time and memory with 100,000 files, until the line of `culling_question_ui` is there
- The notice and the question in a running app, and with a screen reader
