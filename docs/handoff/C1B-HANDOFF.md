# C1B handoff: ratings into sidecars, through the worker and the journal

`SidecarService` puts stars, flags and colour labels into XMP sidecars. The decoder process finds the sidecars of a photo and reads and edits the XMP. The viewer reads and writes the files, each write recorded in the operation journal with the earlier content sealed first. Nothing calls it yet: the keys are C2.

| | |
| --- | --- |
| Branch | `claude/c1b`, PR 131, stacked on `claude/b2-slim-b3-report` (PR 129) |
| Exact base | cut from `2733158b9efe78bacb6b28c00f6648113adc7086`; merged forward up to `4ff9bfcaa011f74029214e4eb4bd19389aee3837`. Then `main` at `5bcb9bdf24006163d515142348987325131010f2` (`994deab6`), and the base at `8f2105132f6186517600956fcf53d9e388235a9a` (`0fd6f1f1`), `b60f529f` (`4888b427`, one document), `777e6343` (`4d5e5bac`) and `cfeda6a6244ac6a31f6d998f8810a39d88cec4b2` (`8d498e6e`, approved), which has `main` by now. The last three had no conflict. Then its final head `4f3c94fc631237e45b0cf5d20406f2d18ab5616d` with batch 18 (`67993cf0`), no conflict and nothing resolved by hand |
| To see only this part | `git diff 4ff9bfca d4bb6c58`, `git show --cc 994deab6`, `git show 8beb0656`, `git show --cc 0fd6f1f1`, for the part about errors of the drive `git show` of `2ac6f20a`, `a511c828`, `d4af7727` and `a61d7a87`, and for the rule of the kept copies `git diff b1369aab 0035c86d -- src include tests` |
| State | approved by reading at `d4bb6c58`, and the rule of the kept copies at `bd2d03b3` (`C1B-REVIEW-RULE.md`). Since then the four tests and the comment that this review asked for, each in a commit of its own. Green on Linux at `0035c86d`; the runs at the head are in "Tests". Not built on Windows yet |

## What changed

- **`src/worker/sidecar_protocol.hpp`** (new): the messages, their version and the limit of every length, used by both sides.
- **`src/worker/sidecar_server.hpp`** (new) and one dispatch line in `src/worker/main.cpp`: `glancelot-decoder --sidecar-server`, with the requests `resolve`, `read` and `rewrite`. It lists folders. It opens no photo or sidecar and writes nothing.
- **`src/app/sidecar_service.{hpp,cpp}`** (new): the service, its two threads and the write itself.
- **`src/app/mutation_journal.{hpp,cpp}`**, in its own commit: `Record` gets `preimagePathFor`, `seal` and `replaceInPlace`. The defaults refuse. The real record replaces a file only after the item was sealed, once per seal, and only with the recorded paths. A file that another program has open for a moment is tried again, for `copy_safety::patienceMs` at most and five times that for a whole operation, and only while it is the file that was sealed. A replace that failed although nobody has the file open any more is tried once more; if that fails too, the reason of the first attempt is given.
- **`src/app/operation_journal.cpp`**, in its own commit with its test and one sentence in the contract: finished sidecar writes have a limit of their own, 1,000, and go first when the journal is full.
- **`src/app/metadata_keys.{hpp,cpp}`**: a number outside -1 to 5 from the sidecar overlay counts as none, as it does inside a photo. `invalidate()` leaves a stamp, and a rating that was read before it isn't stored but asked for again.
- **`ViewerController::sidecarService()`**, `cmake/SidecarTests.cmake`, one include line in `CMakeLists.txt`.

## The merge of `main`

Resolved by hand in `994deab6`:

| Place | What it is now |
| --- | --- |
| `CMakeLists.txt`, the list of QML files | both additions: `ui/RatingBadge.qml` from `main` and `ui/RestartReport.qml` from the base |
| `src/app/command_registry.cpp`, before `quit` | both blocks: `kept-files` from the base, then `about` from `main` |
| `docs/WORK-QUEUE.yaml`, the row COPY-DURABLE | as the base has it (PR 126, in review); the row of `main` was older |

Adapted to `main` afterwards, in `8beb0656`:

| Place | Change | Why |
| --- | --- | --- |
| `src/app/sidecar_service.cpp`: the snapshot in `prepare()`, and the held file and the result's identity in `write()` | `detail::readTarget()` instead of `snapshotTarget()` | `snapshotTarget()` doesn't find very long paths, because renaming, moving and deleting refuse them. Sidecars are written there, so the service uses the look-up that finds them |
| `src/app/mutation_journal.hpp`, `isStill()` | the same | It decides whether a replace may be tried again |
| `tests/path_writes_tests.cpp` | three lines with a reason and the text `kRecordedFirst` | `main` has every place that writes by path listed. `photoPath()` refuses a photo whose path has a name that ends in a dot or a space, and `recordIntents()` refuses such a target and temporary copy before anything is written |

Looked at and left as it is: the worker's listing and its checks, `heldOpen()` and `isRemote()` use `detail::systemPath()` since an earlier round. The replace, the sealed copy and the removal of the moved file use the long form of `copy_safety` and of the journal. What goes through `QFile` and `QFileInfo` gets the long form from Qt. In `src/app/copy_move_service.cpp`, which merged by itself, `recordAhead` now asks the same question about odd names twice, once from each side. That is harmless and belongs to PR 126.

## The merge of the newer base

Resolved by hand in `0fd6f1f1`:

| Place | What it is now |
| --- | --- |
| `docs/WORK-QUEUE.yaml`, the row COPY-DURABLE | as the base has it. `0fd6f1f1` lost its lines `branch` and `pr`; the commit after `f9cfecdc` puts them back, and the file is the base's again |
| `src/app/mutation_journal.cpp`, the end of `replaceInPlace()` | the waiting of this part, with the comment of the base: after any text the original stays |
| `src/app/mutation_journal.hpp`, its comment and declaration | the parameters and the paragraph about waiting of this part, the base's wider meaning of "true with a text" |

Everything else merged by itself. The change of meaning in that text is what the section "After an error of the drive" is about.

## One write

1. The worker names the sidecars. The viewer accepts only the photo's two possible sidecar names in its own folder.
2. The viewer takes a snapshot of the sidecar, reads it and has it edited. "Nothing to change" ends here, without a record. An empty sidecar, or one that changes while it is read, is left for later: all of them together get two seconds, and then a second look. One that is still empty is a save conflict. The writes behind this one go on meanwhile, except one that could share a sidecar with any of its photos, also with one that is already written. So the results of a photo come in the order of the calls.
3. The intent is recorded. If that fails, nothing is written.
4. The new content goes into a temporary copy, which is synced.
5. The earlier content is sealed in the journal. The journal compares size, time and identity; then the checksum of the sealed copy is compared with what was read in step 2. Any difference is a save conflict.
6. The sidecar is replaced, and the outcome is recorded. If the file that was moved aside can't be removed, its content decides: only another content is another program's version.

## For C2

- `write(photos, edit)` returns at once with an id. `pendingEdit(photo)` with `sidecar::preview(marks, edit)` shows the key immediately; `finished(result)` brings the marks as written, or the failure for each photo.
- While the last write waits (150 ms) or stands in the queue, another one for the same photos joins it. One call is one operation in the journal and one `finished()`, for any number of photos.
- **Changed on December 31, 2026:** `landed()` is now also true for `Code::Unconfirmed`, so such a photo has `marks` and counts in `written`, not in `failed`. A text of C2 for that code is never shown any more. **`WriteResult::note` is new:** a finished, translated sentence that C2 shows when it isn't empty. It says that the change is saved, that the drive reported an error for the folder, and what to do. It comes once for each folder as long as the app runs. `detail` of an `Unconfirmed` photo is only for logs.
- `read(photos)` answers with `marksRead()`. `reader()` does the same for a worker thread and is meant for `setRatingOverlay`. **C2 installs the overlay** (lead, December 25, 2026); this part installs nothing. `PhotoMarks::rating()` is the overlay's value.
- **Order:** what `marksRead()` says is never older than a `finished()` that came before it. A photo that is written again and again while it is read comes back with `known == false`.
- **`PhotoMarks::known == false`** now also means an empty sidecar. Don't take it as "no marks".
- **`hasStars`, `hasFlag`, `hasLabel` in `PhotoResult`** mean the same as in `PhotoMarks`: without them, what is inside the photo still counts. A label on a photo with 4 stars inside gives `marks.stars == 0` and `hasStars == false`. These fields, `marks` and the doubts below are what a read after the write would say.
- **`starsInDoubt`, `flagInDoubt`, `labelInDoubt` in `PhotoMarks` and `PhotoResult`** replace the single `conflicting`. Drop only the mark that is in doubt:

  | What the sidecars say | In doubt |
  | --- | --- |
  | Other stars, neither or only one rejected | stars |
  | One rejects, and the other has stars, a pick or no flag | flag. The stars too, unless the rejection hides the same number |
  | Both reject, whatever stars they hide | nothing |
  | Other labels | label |
  | One sidecar contradicts itself about rating, pick or rejection | stars and flag: a rejection is a rating, and nobody can tell them apart there |
  | One sidecar has two labels | label |

  `marks` has what the first sidecar says. Never delete a photo with `flagInDoubt`, or one that isn't `known`.
- **A sidecar that says something else than the photo's own metadata is no conflict.** The sidecar wins, and no field says so.
- **Rejecting and unmarking** brings back what the photo showed, also when the stars came from its other sidecar or from inside the photo.
- **`finished()` isn't always in the order of the calls:** a write with an empty sidecar can take two seconds, and later ones for other photos overtake it. Go by the id. For one photo the results are always in the order of the calls. A mark for a photo of a selection with an empty sidecar can therefore take two seconds; `pendingEdit()` shows it meanwhile.
- **`write()` returns 0** also when more than 100,000 photos would be waiting. It is the same refusal as for a full queue, for which C2A has a text already.
- **New code `WrittenNotChecked`** (it is `landed()`): the mark is written, but the file that was replaced is still there and can't be read, so nobody knows whether another program saved it at the same moment. `detail` is that file. A text like the one for `WrittenOverEdit` fits, with "may have".
- **`writesPending`** (a property with `writesPendingChanged()`) is true while a write waits or runs. It changes after `finished()` and `pendingChanged()`. `finishQueue()` still runs at the end, gives what is left five seconds and leaves out the rest. So C2 has to hold closing while it is true, see "Time with many kept copies".
- **`PhotoResult::help`** is a translated sentence for the user, set where the code alone doesn't say what helps: an empty sidecar (`Changed`) and a rejection of a photo that can't be read (`Unreadable`). Show it instead of the text for the code when it isn't empty.
- `WriteResult::why` goes into `mutation_journal::unrecordedText`. The other codes have no text of their own.
- `Written` with a `detail`: the earlier file is still beside the sidecar because another program had it open, and it was compared. The journal lists it. Nothing has to be said.
- A write invalidates the keys of the photos it was given. A RAW whose JPEG was rated shares the sidecar: C2 has to invalidate that row, or pass the whole asset group.
- A photo with a save conflict should be read again before the user decides.

## Tests

`tests/sidecar_write_tests.cpp` (`sidecar_write`): a real journal and the real decoder, in a `QTemporaryDir`. The program starts itself as a viewer that is killed, and as a decoder that misbehaves. It has counting stand-ins for `xmp::read` and `xmp::rewrite` and doesn't link the engine; `cleanup()` checks after every test that the count is 0.

### Changes that must fail

Each run has the code of `67993cf0` with the changes below and must fail in the rows named. No row is named for two changes of one run. Other rows that fail because several changes of a run reach them prove nothing and aren't listed. Runs e and f only make sense on Windows and **haven't run yet**.

| Run | Change | Rows that fail |
| --- | --- | --- |
| a | `sealed_` is only looked at, not used up | `aRecordRefusesWhatIsNotSealed` |
| a | a write without a change goes on | `nothingToChangeNeedsNoRecord` |
| a | undo `RestorePreimage` for a new file | `aNewSidecar` |
| a | no check for the kind and the link | `whatIsNoOrdinaryFileStays`, `aLinkedSidecarIsNotFollowed` |
| a | a refused batch doesn't stop the next one | `aJournalThatStopsPartwayStopsTheWrites` |
| a | `finish` although an outcome was lost | `aLostOutcomeIsFoundAtTheNextStart` |
| a | 100 failures of the worker instead of 3 | `aBrokenWorkerIsNotAskedForEveryPhoto` |
| a | stars don't end a rejection when edits are joined | `previewAndJoinedEditsMatchTheEngine` |
| a | a photo that is damaged twice counts as unreadable | `aDamagedPhotoCanBeRejected` |
| a | no `invalidate` after a write | `aWriteMakesTheRowReadAgain` |
| a | nothing is joined in the queue | `quickKeysBecomeOneWrite`, `pendingWritesAreAnnounced` |
| a | no check of the edit and the number of photos | `senselessEditsAreNotQueued` |
| a | sidecar writes count with the others in the history | `ratingsLeaveTheRestOfTheHistory` |
| a | no check for a regular file in the worker | `noSidecarForWhatIsNoPhoto` |
| a | a failed photo gets marks too | `aPhotoWithOneBadSidecar` |
| a | a busy held file isn't waited for | `aFileThatIsOpenForAMomentIsWaitedFor` (the drive works) |
| a | `Written` instead of `WrittenOverEdit` | `aSaveInTheLastMomentIsKept` (small; too large to read) |
| a | the temporary copy stays after a failure | `aFailedReplaceLeavesTheSidecar`, `aJournalThatCantSealWritesNothing`, `aDriveThatCantSaveTheNewContentLeavesTheSidecar`, `aChangedSidecarIsNotOverwritten` (another size; same size; same size and time; removed; appeared; appeared at the last moment) |
| a | the request's number isn't compared | `aBadWorkerLeavesTheSidecar` (another request) |
| a | the stars the photo shows aren't passed on | `aRejectionKeepsTheStarsInsideThePhoto`, `aRejectionNeedsToKnowTheStars`, `aRejectionKeepsWhatThePhotoShows` (only the shared one has stars; only the photo has stars), `aSharedSidecarGetsTheStarsOfThePhotoItSpeaksFor` |
| a | the overlay's number without the range check | `aRatingOutOfRangeCountsAsNone` (-2; 6; 100; -128) |
| a | the stamp isn't compared | `whatWasReadBeforeAnInvalidationIsNotStored`, `aSidecarWrittenWhileTheGridReads`, `aPhotoThatIsWrittenAgainAndAgainStaysUnread` |
| a | the write doesn't announce the sidecar to the readers | `singleReadsShareAListing`, `aReadThatAWriteOvertakes` (a sidecar; a new sidecar), `aPhotoThatIsWrittenAgainAndAgainIsUnknown` |
| a | the decoder accepts every version | `theDecoderChecksItsRequests` (another version) |
| a | an empty sidecar is edited like any other | `anEmptySidecarIsNotReplaced`, `aSaveThatEndsSoonIsWaitedFor`, `anEmptySidecarHoldsUpNobodyElse`, `aLaterWriteToTheSameSidecarWaits`, `anOlderWriteKeepsItsMoment` |
| a | a sidecar that contradicts itself isn't looked at closely | `aSidecarThatContradictsItself` (rejected and picked; two labels; both) |
| a | stars are never in doubt between two sidecars | `sidecarsThatDisagree` (stars and other stars; a rejection and stars; stars and a rejection), `aRejectionKeepsWhatThePhotoShows` (other stars; the own one says none) |
| a | labels are never in doubt between two sidecars | `sidecarsThatDisagree` (two labels; two labels of their own), `aRejectionKeepsWhatThePhotoShows` (other labels) |
| a | a folder name of at most 200 characters | `namesOfAllKinds` (a long path) |
| a | an empty sidecar counts as known | `anEmptySidecarIsUnknown` |
| a | what another pass has stored is stored again | `whatAnotherPassHasReadIsNotStoredAgain` |
| a | no second attempt after a failed replace | `aReplaceThatFailsOnceIsTriedOnceMore` |
| a | no limit for the photos | `photosInTheQueueHaveALimit` |
| a | a failure of the worker counts as an unreadable file | `aRejectionThatTheWorkerFailsIsSaidToBeSo` |
| b | the default `seal` answers Ok | `aRecordRefusesWhatIsNotSealed` |
| b | a new sidecar isn't noticed by a shared listing | `aNewSidecarIsSeenAtOnce` |
| b | no check for write protection | `whatIsNoOrdinaryFileStays` |
| b | a photo without a sidecar isn't known | `whatSidecarsSay` |
| b | the two limits of the history in the other order | `ratingsLeaveTheRestOfTheHistory` |
| b | the undo way isn't recorded | `aWriteIsRecordedWithTheEarlierContent`, `aNewSidecar` |
| b | the copy isn't synced | `aDriveThatCantSaveTheNewContentLeavesTheSidecar` |
| b | the viewer parses a sidecar itself | `manyPhotosAreOneOperation` |
| b | an overtaken answer isn't replaced | `aSidecarWrittenWhileTheGridReads` |
| b | closing doesn't wait | `closingWritesWhatIsQueued`, `quickKeysBecomeOneWrite`, `anotherPhotoInBetweenKeepsTheOrder`, `photosInTheQueueHaveALimit` |
| b | the status of `intents` is ignored | `withoutAJournalNothingIsWritten` (full before the intent), `aJournalThatStopsPartwayStopsTheWrites` |
| b | every name in the folder is accepted | `aBadWorkerLeavesTheSidecar` (another file; a photo; another folder) |
| b | only the first sidecar is written | `whichSidecar` (both), `theOwnSidecarGivesTheMarks`, `aPhotoWithOneBadSidecar`, `sidecarsThatDisagree` (stars and other stars; a rejection and stars; stars and a rejection; a rejection of four stars, and four stars; a rejection and a pick; a pick and no pick; two labels; two labels of their own; a rejection and a label; stars and a pick), `aRejectionKeepsWhatThePhotoShows` (only the shared one has stars; only the own one has stars; only the photo has stars; other stars; the own one says none; other labels), `aRejectionNeedsToKnowTheOtherSidecar`, `aRejectionWaitsForTheOtherSidecar` |
| b | the held file isn't compared | `aFileThatIsStillOpenIsNobodysEdit` |
| b | unknown stars count as none | `aRejectionNeedsToKnowTheStars` |
| b | only a photo's own sidecar name counts when a later write is held back | `aLaterWriteToTheSameSidecarWaits` |
| b | only the sidecars that are still to be written hold a later write back | `aWriteThatIsPartlyDoneComesFirst` (other stars; a rejection that is taken back), `aWriteThatIsPartlyDoneCanEndEarly` (it gives up) |
| b | a sidecar that is left when the app closes is still looked at | `aWriteThatIsPartlyDoneCanEndEarly` (the app closes) |
| b | a rejection in the second sidecar counts as 0 stars | `aRejectionInOnlyOneSidecar` (the shared one, without stars) |
| b | a refused trial edit counts as proof | `aDoubtIsNotAboutTheOtherMark` |
| b | the reason of the second attempt is given | `aFailureGivesItsFirstReason` |
| b | the rating counts as in doubt every time | `aSidecarThatContradictsItself` (two labels) |
| b | nine rounds instead of five | `aPhotoThatIsWrittenAgainAndAgainStaysUnread` |
| c | closing doesn't stop the write that runs | `closingInTheMiddleKeepsWhatIsDone` |
| c | `writesPending` isn't announced at the start | `pendingWritesAreAnnounced` |
| c | the first write in the queue is joined, not the last | `anotherPhotoInBetweenKeepsTheOrder` |
| c | the sidecars in the order of the list, not of the photo | `theOwnSidecarGivesTheMarks` |
| c | an edit without content is accepted | `aBadWorkerLeavesTheSidecar` (nothing new) |
| c | `hasStars` is always true | `aLabelLeavesTheStarsInsideThePhoto`, `sidecarsThatDisagree` (a pick and no pick; two labels; two labels of their own) |
| c | `rating()` ignores the rejection | `whatSidecarsSay`, `aNewSidecarIsSeenAtOnce`, `aRejectionKeepsTheStarsInsideThePhoto`, `aDamagedPhotoCanBeRejected`, `aRejectionKeepsWhatThePhotoShows` (only the shared one has stars; only the own one has stars; only the photo has stars; other stars; the own one says none; other labels), `aSidecarThatContradictsItself` (two labels) |
| c | the engine's refusal is ignored | `aSidecarThatCantBeEditedStays`, `aSidecarThatIsCutShortStays`, `manyPhotosAreOneOperation`, `aPhotoWithOneBadSidecar`, `aRejectionNeedsToKnowTheOtherSidecar` |
| c | a held file that can't be read isn't said | `aFileThatCantBeComparedIsSaidToBeSo` |
| c | the size of the held file isn't compared | `aSaveInTheLastMomentIsKept` (too large to read) |
| c | no wait when it is the last write | `anOlderWriteKeepsItsMoment` |
| c | the label counts as in doubt every time | `aSidecarThatContradictsItself` (rejected and picked) |
| c | finished photos still count in the queue | `photosInTheQueueHaveALimit` |
| c | an answer that stays overtaken counts as known | `aPhotoThatIsWrittenAgainAndAgainIsUnknown` |
| e | the attempt goes on although the file changed | `aSidecarInUseIsWaitedFor` (it is saved) |
| e | the checksum isn't compared | `aChangedSidecarIsNotOverwritten` (same size and time) |
| e | the sidecar is looked up as for a rename or a deletion | `namesOfAllKinds` (a long path) |
| f | a file in use isn't waited for | `aSidecarInUseIsWaitedFor` (it is only read) |
| g | each photo gets its own target | `manyPhotosAreOneOperation`, `theOwnSidecarGivesTheMarks`, `aSharedSidecarGetsTheStarsOfThePhotoItSpeaksFor` |
| g | only the stars inside the photo are passed on | `aRejectionKeepsWhatThePhotoShows` (only the shared one has stars; only the own one has stars) |
| g | an unknown other sidecar counts as one without stars | `aRejectionNeedsToKnowTheOtherSidecar` |
| g | two rejections with different stars before are in doubt | `sidecarsThatDisagree` (both rejected, with other stars before; both rejected, one with stars before), `aRejectionKeepsWhatThePhotoShows` (other stars; the own one says none) |
| g | flags are never in doubt between two sidecars | `sidecarsThatDisagree` (a rejection and stars; stars and a rejection; a rejection of four stars, and four stars; a rejection and a pick; a pick and no pick) |
| g | a write that waits holds up the others | `anEmptySidecarHoldsUpNobodyElse` |
| g | a flag in the first sidecar hides the stars of the second | `starsAndFlagCanBeInTwoSidecars` (the own one has the flag; picked here, the own one has a label) |
| g | stars in the first sidecar hide the flag of the second | `starsAndFlagCanBeInTwoSidecars` (the shared one has the flag) |
| g | stars in a sidecar that a rejection hides aren't passed on | `aRejectionInOnlyOneSidecar` (the own one, and the shared one has stars) |
| g | `path_writes` without a reason for `heldOpen` | `everyPlaceAsksOrHasAReason` |
| h | the first photo of a sidecar decides, not the one it speaks for | `aSharedSidecarGetsTheStarsOfThePhotoItSpeaksFor` |
| i | the outcome is recorded before the replace (in the process that is killed) | `killed` (after the seal, existing sidecar; after the seal, new sidecar) |
| j | `isInUnsavedFolder()` isn't asked for a new sidecar | `aChangeCountsAlsoWhenTheDriveReportsAnError` |
| j | the content of the replaced file isn't compared with the last one of the chain | `aFileThatIsNotOursEndsTheChain` (another content, and the next write is confirmed; another content, and the next write isn't) |
| j | a kept copy counts although its file is gone or another one | `aCopyThatIsGoneCountsNoMore` (it was removed; another file has its name) |
| j | the note comes also when nobody could ask the drive | `aDriveThatCantBeAskedIsNoError` |
| j | `releaseBackup` doesn't compare the sidecar | `releaseRemovesOnlyTheProvenOriginal` (the sidecar changed again) |
| j | `releaseBackup` doesn't notice that both names are one file | `releaseRemovesOnlyTheProvenOriginal` (both names are one file) |
| j | `releaseBackup` takes items without a clear result | `releaseRemovesOnlyTheProvenOriginal` (the original is away; the result is unknown) |
| j | `releaseBackup` removes a record that can be undone | `releaseKeepsARecordThatCanBeUndone` |
| k | every write that isn't confirmed keeps what it moved aside | `oneCopyIsKeptForEachSidecar` (one photo, 20 times), `aNewSidecarKeepsOneCopy` |
| k | the note comes with every write | `aChangeCountsAlsoWhenTheDriveReportsAnError` |
| k | a confirmed write releases nothing | `aSavedChangeRemovesTheCopy`, `aDriveThatCantBeAskedIsNoError` |
| k | `releaseBackup` refuses when the file is gone | `releaseRemovesOnlyTheProvenOriginal` (gone already) |
| k | `releaseBackup` removes a record with the sealed copy of another item | `releaseKeepsARecordWithAnotherCopy` |
| l | `landed()` without `Unconfirmed` | `aChangeCountsAlsoWhenTheDriveReportsAnError`, `oneCopyIsKeptForEachSidecar` (one photo, 20 times; 20 photos, once each), `aSavedChangeRemovesTheCopy`, `aDriveThatCantBeAskedIsNoError` |
| l | `removeHeld` doesn't wait | `aFileThatIsOpenForAMomentIsWaitedFor` (after an error of the drive) |
| l | closing isn't checked between two copies | `closingStopsBetweenTwoCopies` |
| l | `releaseBackup` removes whatever is held | `releaseRemovesOnlyTheProvenOriginal` (another file is held; as large as the original), `anotherProgramsVersionStaysBesideTheCopy` |
| m | an unconfirmed write is recorded as `Done` | `aChangeCountsAlsoWhenTheDriveReportsAnError` |
| m | `releaseBackup` leaves the record | `releaseRemovesOnlyTheProvenOriginal` (the original; gone already), `aSavedChangeRemovesTheCopy` |
| m | the identity of the replaced file isn't compared with the last one of the chain | `aFileThatIsNotOursEndsTheChain` (another file, and the next write is confirmed; another file, and the next write isn't) |
| n | neither content nor identity is compared, so the chain goes on after any file | `anotherWindowsWritesAreNotOurs`, `aSidecarThatWasLostAndMadeAnewLeavesTheCopy` (in one run), `twoSpellingsOfAFolderShareNothing` |
| o | a confirmed write releases the copy also when another program saved in the last moment | `aFileThatComesDuringAWriteIsNotOurs` (another content, before a confirmed write) |
| o | a file number of 0 counts as the same file | `aDriveWithoutFileNumbersKeepsEveryCopy` |
| o | the file that was moved aside isn't compared with the last one of the chain | `aFileThatComesDuringAWriteIsNotOurs` (the same content, before a write that isn't confirmed) |
| o | the new file isn't compared before and after the replace | `aFileThatComesDuringAWriteIsNotOurs` (the same content, after a write that isn't confirmed) |

The runs j to o are for the section "After an error of the drive". The identity is compared in two places; the changes m and n take it out of both. Without the end of a chain at a confirmed write nothing would fail alone: the next write always compares the file with the last one of the chain, and that isn't there any more. What follows is from the runs at `8beb0656`, before that section; the runs at `67993cf0` follow once its main run has passed. At `8beb0656` every row of the runs a, b, c, g, h and i failed on Linux, and no row failed that no change explains. Three expectations were wrong at first:

- In run a, `aRejectionKeepsWhatThePhotoShows (only the own one has stars)` stayed green, because another change of that run removes the doubt that the row would show. Run g proves the row.
- In run b, `aSharedSidecarGetsTheStarsOfThePhotoItSpeaksFor` stayed green, because another change of that run writes only one sidecar. Its change is alone in run h now. `pendingWritesAreAnnounced` doesn't depend on waiting at the end; runs a and c prove it.
- In run g, the rows of `killed` failed, but only because the record refused the replace once the outcome was there. Run i has the same change below that check.

What the new and changed rows of the last rounds say when they fail:

| New or changed row | Run | What it says |
| --- | --- | --- |
| `aSaveInTheLastMomentIsKept(small)` | a | `Compared values are not the same Actual (result.photos.at(0).code) : 0 Expected (SidecarCode::WrittenOverEdit): 2` |
| `aSaveInTheLastMomentIsKept(too large to read)` | a | `Compared values are not the same Actual (result.photos.at(0).code) : 0 Expected (SidecarCode::WrittenOverEdit): 2` |
| `aRejectionKeepsWhatThePhotoShows(only the shared one has stars)` | a | `Compared values are not the same Actual (result.photos.at(0).marks->starsBeforeReject): 0 Expected (shown) : 4` |
| `aRejectionKeepsWhatThePhotoShows(only the photo has stars)` | a | `Compared values are not the same Actual (result.photos.at(0).marks->starsBeforeReject): 0 Expected (shown) : 3` |
| `aSharedSidecarGetsTheStarsOfThePhotoItSpeaksFor()` | a | `Compared values are not the same Actual (client.read(jpg).rating()) : std::optional(0) Expected (std::optional<std::int8_t>(2)): std::optional(2)` |
| `aPhotoThatIsWrittenAgainAndAgainStaysUnread()` | a | `Compared values are not the same Actual (asked): 1 Expected (5) : 5` |
| `aPhotoThatIsWrittenAgainAndAgainIsUnknown()` | a | `Compared values are not the same Actual (int(contentOf(log).count("read"))): 1 Expected (round) : 2` |
| `anEmptySidecarHoldsUpNobodyElse()` | a | `Compared values are not the same Actual (client.results[0].id): 1 Expected (second) : 2` |
| `aLaterWriteToTheSameSidecarWaits()` | a | `Compared values are not the same Actual (client.results[0].photos.at(0).code): 0 Expected (SidecarCode::Changed) : 4` |
| `anOlderWriteKeepsItsMoment()` | a | `'!QTest::qWaitFor([&] { return client.results.size() > 1; }, 500)' returned FALSE. ()` |
| `aSidecarThatContradictsItself(rejected and picked)` | a | `Compared values are not the same Actual (doubtsIn(before)): "" Expected (doubts) : "stars flag"` |
| `aSidecarThatContradictsItself(two labels)` | a | `Compared values are not the same Actual (doubtsIn(before)): "" Expected (doubts) : "label"` |
| `aSidecarThatContradictsItself(both)` | a | `Compared values are not the same Actual (doubtsIn(before)): "" Expected (doubts) : "stars flag label"` |
| `sidecarsThatDisagree(stars and other stars)` | a | `Compared values are not the same Actual (doubtsIn(before)): "" Expected (doubts) : "stars"` |
| `sidecarsThatDisagree(a rejection and stars)` | a | `Compared values are not the same Actual (doubtsIn(before)): "flag" Expected (doubts) : "stars flag"` |
| `sidecarsThatDisagree(stars and a rejection)` | a | `Compared values are not the same Actual (doubtsIn(before)): "flag" Expected (doubts) : "stars flag"` |
| `aRejectionKeepsWhatThePhotoShows(other stars)` | a | `Compared values are not the same Actual (doubtsIn(client.read(photo))): "" Expected (unmarked) : "stars"` |
| `aRejectionKeepsWhatThePhotoShows(the own one says none)` | a | `Compared values are not the same Actual (doubtsIn(client.read(photo))): "" Expected (unmarked) : "stars"` |
| `sidecarsThatDisagree(two labels)` | a | `Compared values are not the same Actual (doubtsIn(before)): "" Expected (doubts) : "label"` |
| `sidecarsThatDisagree(two labels of their own)` | a | `Compared values are not the same Actual (doubtsIn(before)): "" Expected (doubts) : "label"` |
| `aRejectionKeepsWhatThePhotoShows(other labels)` | a | `Compared values are not the same Actual (doubtsIn(result.photos.at(0))): "" Expected (rejected) : "label"` |
| `namesOfAllKinds(a long path)` | a | `Compared values are not the same Actual (client.write({photo}, stars(3)).written): 0 Expected (1) : 1` |
| `whatAnotherPassHasReadIsNotStoredAgain()` | a | `Compared values are not the same Actual (cache.stamp()): 22 Expected (*stored) : 21` |
| `aReplaceThatFailsOnceIsTriedOnceMore()` | a | `Compared values are not the same Actual (result.photos.at(0).code): 13 Expected (SidecarCode::Written) : 0` |
| `photosInTheQueueHaveALimit()` | a | `Compared values are not the same Actual (service.write({c, d}, stars(1))): 2 Expected (0u) : 0` |
| `aRejectionThatTheWorkerFailsIsSaidToBeSo()` | a | `Compared values are not the same Actual (result.photos.at(0).code) : 9 Expected (SidecarCode::WorkerFailed): 12` |
| `photosInTheQueueHaveALimit()` | b | `'QFile::exists(rig.file("c.xmp")) && !QFile::exists(rig.file("d.xmp"))' returned FALSE. ()` |
| `sidecarsThatDisagree(stars and other stars)` | b | `Compared values are not the same Actual (doubtsIn(result.photos.at(0))): "" Expected (doubtsIn(after)) : "stars"` |
| `sidecarsThatDisagree(a rejection and stars)` | b | `Compared values are not the same Actual (doubtsIn(result.photos.at(0))): "" Expected (doubtsIn(after)) : "stars flag"` |
| `sidecarsThatDisagree(stars and a rejection)` | b | `Compared values are not the same Actual (doubtsIn(result.photos.at(0))): "" Expected (doubtsIn(after)) : "stars flag"` |
| `sidecarsThatDisagree(a rejection of four stars, and four stars)` | b | `Compared values are not the same Actual (doubtsIn(result.photos.at(0))): "" Expected (doubtsIn(after)) : "flag"` |
| `sidecarsThatDisagree(a rejection and a pick)` | b | `Compared values are not the same Actual (doubtsIn(result.photos.at(0))): "" Expected (doubtsIn(after)) : "flag"` |
| `sidecarsThatDisagree(a pick and no pick)` | b | `Compared values are not the same Actual (doubtsIn(result.photos.at(0))): "" Expected (doubtsIn(after)) : "flag"` |
| `sidecarsThatDisagree(two labels)` | b | `Compared values are not the same Actual (doubtsIn(after)) : "label" Expected (doubts == "label" ? QString() : doubts): ""` |
| `sidecarsThatDisagree(two labels of their own)` | b | `Compared values are not the same Actual (doubtsIn(after)) : "label" Expected (doubts == "label" ? QString() : doubts): ""` |
| `sidecarsThatDisagree(a rejection and a label)` | b | `Compared values are not the same Actual (doubtsIn(after)) : "label" Expected (doubts == "label" ? QString() : doubts): ""` |
| `sidecarsThatDisagree(stars and a pick)` | b | `'*result.photos.at(0).marks == after.marks' returned FALSE. ()` |
| `aRejectionKeepsWhatThePhotoShows(only the shared one has stars)` | b | `Compared values are not the same Actual (result.photos.at(0).sidecars.size()): 1 Expected (2) : 2` |
| `aRejectionKeepsWhatThePhotoShows(only the own one has stars)` | b | `Compared values are not the same Actual (result.photos.at(0).sidecars.size()): 1 Expected (2) : 2` |
| `aRejectionKeepsWhatThePhotoShows(only the photo has stars)` | b | `Compared values are not the same Actual (result.photos.at(0).sidecars.size()): 1 Expected (2) : 2` |
| `aRejectionKeepsWhatThePhotoShows(other stars)` | b | `Compared values are not the same Actual (result.photos.at(0).sidecars.size()): 1 Expected (2) : 2` |
| `aRejectionKeepsWhatThePhotoShows(the own one says none)` | b | `Compared values are not the same Actual (result.photos.at(0).sidecars.size()): 1 Expected (2) : 2` |
| `aRejectionKeepsWhatThePhotoShows(other labels)` | b | `Compared values are not the same Actual (result.photos.at(0).sidecars.size()): 1 Expected (2) : 2` |
| `aRejectionNeedsToKnowTheOtherSidecar()` | b | `Compared values are not the same Actual (result.photos.at(0).code): 0 Expected (SidecarCode::Refused) : 10` |
| `aRejectionWaitsForTheOtherSidecar()` | b | `Compared values are not the same Actual (client.results[1].photos.at(0).marks->starsBeforeReject): 0 Expected (4) : 4` |
| `aLaterWriteToTheSameSidecarWaits()` | b | `Compared values are not the same Actual (client.results[0].id): 2 Expected (first) : 1` |
| `aWriteThatIsPartlyDoneComesFirst(other stars)` | b | `'!QTest::qWaitFor([&] { return client.results.size() > 1; }, 500)' returned FALSE. ()` |
| `aWriteThatIsPartlyDoneComesFirst(a rejection that is taken back)` | b | `'!QTest::qWaitFor([&] { return client.results.size() > 1; }, 500)' returned FALSE. ()` |
| `aWriteThatIsPartlyDoneCanEndEarly(it gives up)` | b | `'at(first) < at(second) && at(second) != client.results.end()' returned FALSE. ()` |
| `aWriteThatIsPartlyDoneCanEndEarly(the app closes)` | b | `'at(first) < at(second) && at(second) != client.results.end()' returned FALSE. ()` |
| `aRejectionInOnlyOneSidecar(the shared one, without stars)` | b | `Compared values are not the same Actual (ratingInTheGrid(*file)): 0 Expected (before) : 3` |
| `aDoubtIsNotAboutTheOtherMark()` | b | `Compared values are not the same Actual (doubtsIn(said)) : "stars flag label" Expected (QStringLiteral("stars flag")): "stars flag"` |
| `aFailureGivesItsFirstReason()` | b | `Compared values are not the same Actual (result.photos.at(0).detail) : "the file could not be replaced safely" Expected (QStringLiteral("injected replace failure")): "injected replace failure"` |
| `aSidecarThatContradictsItself(two labels)` | b | `Compared values are not the same Actual (doubtsIn(before)): "stars flag label" Expected (doubts) : "label"` |
| `aPhotoThatIsWrittenAgainAndAgainStaysUnread()` | b | `Compared values are not the same Actual (asked): 9 Expected (5) : 5` |
| `sidecarsThatDisagree(a pick and no pick)` | c | `Compared values are not the same Actual (result.photos.at(0).hasStars): 1 Expected (after.hasStars) : 0` |
| `sidecarsThatDisagree(two labels)` | c | `Compared values are not the same Actual (result.photos.at(0).hasStars): 1 Expected (after.hasStars) : 0` |
| `sidecarsThatDisagree(two labels of their own)` | c | `Compared values are not the same Actual (result.photos.at(0).hasStars): 1 Expected (after.hasStars) : 0` |
| `aRejectionKeepsWhatThePhotoShows(only the shared one has stars)` | c | `Compared values are not the same Actual (client.read(photo).rating()) : std::optional(0) Expected (std::optional<std::int8_t>(-1)): std::optional(-1)` |
| `aRejectionKeepsWhatThePhotoShows(only the own one has stars)` | c | `Compared values are not the same Actual (client.read(photo).rating()) : std::optional(0) Expected (std::optional<std::int8_t>(-1)): std::optional(-1)` |
| `aRejectionKeepsWhatThePhotoShows(only the photo has stars)` | c | `Compared values are not the same Actual (client.read(photo).rating()) : std::optional(0) Expected (std::optional<std::int8_t>(-1)): std::optional(-1)` |
| `aRejectionKeepsWhatThePhotoShows(other stars)` | c | `Compared values are not the same Actual (client.read(photo).rating()) : std::optional(0) Expected (std::optional<std::int8_t>(-1)): std::optional(-1)` |
| `aRejectionKeepsWhatThePhotoShows(the own one says none)` | c | `Compared values are not the same Actual (client.read(photo).rating()) : std::optional(0) Expected (std::optional<std::int8_t>(-1)): std::optional(-1)` |
| `aRejectionKeepsWhatThePhotoShows(other labels)` | c | `Compared values are not the same Actual (client.read(photo).rating()) : std::optional(0) Expected (std::optional<std::int8_t>(-1)): std::optional(-1)` |
| `aSidecarThatContradictsItself(two labels)` | c | `Compared values are not the same Actual (before.rating()) : std::optional(0) Expected (std::optional<std::int8_t>(-1)): std::optional(-1)` |
| `aRejectionNeedsToKnowTheOtherSidecar()` | c | `Compared values are not the same Actual (result.photos.at(0).code): 12 Expected (SidecarCode::Refused) : 10` |
| `aFileThatCantBeComparedIsSaidToBeSo()` | c | `Compared values are not the same Actual (result.photos.at(0).code) : 0 Expected (SidecarCode::WrittenNotChecked): 15` |
| `aSaveInTheLastMomentIsKept(too large to read)` | c | `Compared values are not the same Actual (result.photos.at(0).code) : 0 Expected (SidecarCode::WrittenOverEdit): 2` |
| `anOlderWriteKeepsItsMoment()` | c | `'!QTest::qWaitFor([&] { return client.results.size() > 1; }, 500)' returned FALSE. ()` |
| `aSidecarThatContradictsItself(rejected and picked)` | c | `Compared values are not the same Actual (doubtsIn(before)): "stars flag label" Expected (doubts) : "stars flag"` |
| `photosInTheQueueHaveALimit()` | c | `'service.write({c}, stars(4)) != 0' returned FALSE. ()` |
| `aPhotoThatIsWrittenAgainAndAgainIsUnknown()` | c | `'!said[0].known' returned FALSE. ()` |
| `aSharedSidecarGetsTheStarsOfThePhotoItSpeaksFor()` | g | `Compared values are not the same Actual (client.write({raw, jpg}, flag(xmp::Flag::Reject)).written): 1 Expected (2) : 2` |
| `aRejectionKeepsWhatThePhotoShows(only the shared one has stars)` | g | `Compared values are not the same Actual (result.photos.at(0).marks->starsBeforeReject): 3 Expected (shown) : 4` |
| `aRejectionKeepsWhatThePhotoShows(only the own one has stars)` | g | `Compared values are not the same Actual (doubtsIn(result.photos.at(0))): "stars" Expected (rejected) : ""` |
| `aRejectionNeedsToKnowTheOtherSidecar()` | g | `Compared values are not the same Actual (contentOf(rig.file("IMG.CR2.xmp"))): "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\" x:xmptk=\"Glancelot\">\n <rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n <rdf:Des` |
| `sidecarsThatDisagree(both rejected, with other stars before)` | g | `Compared values are not the same Actual (doubtsIn(before)): "stars" Expected (doubts) : ""` |
| `sidecarsThatDisagree(both rejected, one with stars before)` | g | `Compared values are not the same Actual (doubtsIn(before)): "stars" Expected (doubts) : ""` |
| `aRejectionKeepsWhatThePhotoShows(other stars)` | g | `Compared values are not the same Actual (doubtsIn(result.photos.at(0))): "stars" Expected (rejected) : ""` |
| `aRejectionKeepsWhatThePhotoShows(the own one says none)` | g | `Compared values are not the same Actual (doubtsIn(result.photos.at(0))): "stars" Expected (rejected) : ""` |
| `sidecarsThatDisagree(a rejection and stars)` | g | `Compared values are not the same Actual (doubtsIn(before)): "stars" Expected (doubts) : "stars flag"` |
| `sidecarsThatDisagree(stars and a rejection)` | g | `Compared values are not the same Actual (doubtsIn(before)): "stars" Expected (doubts) : "stars flag"` |
| `sidecarsThatDisagree(a rejection of four stars, and four stars)` | g | `Compared values are not the same Actual (doubtsIn(before)): "" Expected (doubts) : "flag"` |
| `sidecarsThatDisagree(a rejection and a pick)` | g | `Compared values are not the same Actual (doubtsIn(before)): "" Expected (doubts) : "flag"` |
| `sidecarsThatDisagree(a pick and no pick)` | g | `Compared values are not the same Actual (doubtsIn(before)): "" Expected (doubts) : "flag"` |
| `anEmptySidecarHoldsUpNobodyElse()` | g | `Compared values are not the same Actual (client.results[0].id): 1 Expected (second) : 2` |
| `starsAndFlagCanBeInTwoSidecars(the own one has the flag)` | g | `Compared values are not the same Actual (int(client.read(photo).rating().value_or(-9))): -9 Expected (4) : 4` |
| `starsAndFlagCanBeInTwoSidecars(picked here, the own one has a label)` | g | `'result.photos.at(0).hasStars && result.photos.at(0).hasFlag' returned FALSE. ()` |
| `starsAndFlagCanBeInTwoSidecars(the shared one has the flag)` | g | `'picked.hasStars && picked.hasFlag' returned FALSE. ()` |
| `aRejectionInOnlyOneSidecar(the own one, and the shared one has stars)` | g | `'client.read(photo).flagInDoubt' returned FALSE. ()` |
| `everyPlaceAsksOrHasAReason()` | g | `'problems.isEmpty()' returned FALSE. ()` |
| `aSharedSidecarGetsTheStarsOfThePhotoItSpeaksFor()` | h | `Compared values are not the same Actual (client.read(jpg).rating()) : std::optional(4) Expected (std::optional<std::int8_t>(2)): std::optional(2)` |

### Runs

**Green at `0035c86dc8b7b5453c7c0631b94c101d23073547`,** with the rule of the kept copies, before the last tests and the merge of the final base:

```
 1/11 Test  #95: xmp_engine .......................   Passed   24.49 sec
 2/11 Test  #41: operation_journal_ui .............   Passed   33.88 sec
 3/11 Test  #39: operation_journal_service ........   Passed   58.97 sec
 4/11 Test  #40: restart_report ...................   Passed   40.35 sec
 5/11 Test #103: meta_roles_ui ....................   Passed    8.09 sec
 6/11 Test  #42: restart_report_ui ................   Passed    9.31 sec
 7/11 Test  #84: path_writes ......................   Passed    0.08 sec
 8/11 Test  #82: long_paths .......................   Passed    0.02 sec
 9/11 Test  #83: long_paths_journal ...............   Passed    0.01 sec
10/11 Test  #96: sidecar_write ....................   Passed   60.20 sec
11/11 Test  #38: operation_journal ................   Passed   29.14 sec
100% tests passed, 0 tests failed out of 11
1/2 Test  #23: fs_watch .........................   Passed   77.87 sec
2/2 Test #102: meta_roles .......................   Passed   17.00 sec
100% tests passed, 0 tests failed out of 2
```

**Queued with the code of `67993cf0`:** the main run. After it the runs a, b, c, g and i to o, and one with the code of `b1369aab` under the new tests. Run h isn't repeated, its change isn't near the new code.

At `4888b427`, before the rule of the kept copies changed, with one change in the tests, 3,000 kept records instead of 300 in `manyKeptCopiesStayUsable`:

```
operation_journal: 241 passed, 0 failed, 8 skipped (they need Windows)
path_writes: 29 passed, 0 failed, 0 skipped
sidecar_write: 165 passed, 0 failed, 0 skipped, 72.9 s
```

Before the section "After an error of the drive", at `8beb065674cc2f6f33672eaecc913cc75a4f02c1`:

```
 1/11 Test  #38: operation_journal ................   Passed   28.22 sec
 2/11 Test  #95: sidecar_write ....................   Passed   39.61 sec
 3/11 Test  #39: operation_journal_service ........   Passed   50.58 sec
 4/11 Test  #94: xmp_engine .......................   Passed   24.48 sec
 5/11 Test  #41: operation_journal_ui .............   Passed   18.63 sec
 6/11 Test #102: meta_roles_ui ....................   Passed    7.74 sec
 7/11 Test  #81: long_paths .......................   Passed    0.02 sec
 8/11 Test  #82: long_paths_journal ...............   Passed    0.01 sec
 9/11 Test  #83: path_writes ......................   Passed    0.08 sec
10/11 Test  #42: restart_report_ui ................   Passed    5.06 sec
11/11 Test  #40: restart_report ...................   Passed   17.17 sec
100% tests passed, 0 tests failed out of 11
1/2 Test  #23: fs_watch .........................   Passed   76.11 sec
2/2 Test #101: meta_roles .......................   Passed   16.31 sec
100% tests passed, 0 tests failed out of 2
```

`long_paths` and `long_paths_journal` have cases for Windows only, so they say nothing here.

```
run a: Totals: 68 passed, 84 failed, 0 skipped, 0 blacklisted, 204275ms
run b: Totals: 94 passed, 58 failed, 0 skipped, 0 blacklisted, 23354ms
run c: Totals: 110 passed, 42 failed, 0 skipped, 0 blacklisted, 203109ms
run g: Totals: 119 passed, 33 failed, 0 skipped, 0 blacklisted, 128796ms (sidecar_write)
run g: Totals: 28 passed, 1 failed, 0 skipped, 0 blacklisted, 72ms (path_writes)
run h: Totals: 151 passed, 1 failed, 0 skipped, 0 blacklisted, 35023ms
run i: Totals: 148 passed, 4 failed, 0 skipped, 0 blacklisted, 33759ms
```

Five tests skip themselves for an account that may read or write every file, or that can't make a link: `whatIsNoOrdinaryFileStays`, `aLinkedSidecarIsNotFollowed`, `aFileThatCantBeComparedIsSaidToBeSo`, `aFileThatIsOpenForAMomentIsWaitedFor` and `aRejectionNeedsToKnowTheStars`. None was skipped in these runs.

Earlier runs that were red or didn't end, with cause and lesson:

- The first one (`0a3b7904`): `ratingsLeaveTheRestOfTheHistory` expected a wrong number (fixed in `b547be66`), and `aRatingOutOfRangeCountsAsNone` compared a file's time with another clock (`fa897afe`). Lesson: give a test's files a fixed time.
- `e6115160` didn't link: the service used a function that only the journal's sources have (`ffef7170`). Lesson: what the service uses from `mutation_journal.hpp` is inline there.

### Time with many kept copies

Measured on Linux at `4888b427` with a stand-in for the drive, one write at a time, the middle of 10 or 11 writes. The photo folder has about 9,000 files before and after.

| | 11 records | 3,000 more |
| --- | --- | --- |
| A write, from the call to `finished()` | 79 ms (69 to 102) | 357 ms (348 to 365) |
| Of it the journal without any item: begin and finish | 12 ms | 196 ms |
| The first write after the records came, once | | 780 ms |
| After a restart: the journal's check in the background, `open()` and `reconcile()` only; the app's check also looks for what to show | | 22.4 s |
| After a restart: start of the service | | 0 ms |
| After a restart: the first write (it searched the journal then, which it no longer does), the second, one without a copy | | 703, 423 and 383 ms |

The mark is on the screen at once, from `pendingEdit()`. What comes later is the sidecar and `finished()`.

**That matters when the app closes.** `finishQueue()` gives the writes that wait 5 s in all and leaves out the rest (decision 10). Writes for different photos aren't joined, so 5 s are enough for about 60 of them at 79 ms and for about 14 at 357 ms. Quick culling can have more than that waiting. So C2 has to hold closing while `writesPending` is true.

Why, read from the code and not measured part by part:

- **The write.** `Core::withRoom()` measures the whole journal, and a write calls it three times: in `begin()`, in `reserve()` for the earlier content, and at the end in `setState()`. Each time it lists the folder three times and looks at the size and time of every record twice. Begin and finish alone are two of the three and cost 184 ms more with the records, so 92 ms each; three are 276 ms, and the write is 278 ms slower. What the service does itself has no visible part in it after the first write.
- **The check at the start.** `reconcile()` lists the whole journal folder once for each record that keeps a file (`claim()`, `preimages()`), so its time grows with the square of their number.

**Without any error of the drive,** the history of sidecar writes may have 1,000 records (decision 14), and the same measurements look at them too. Once it is full, each write makes one record too many at its end, removes the oldest and measures a fourth time. This is read from the code and not measured; the test has only records that can't be removed.

### A test that had to change

`sizeLimitHolds` in `tests/operation_journal_tests.cpp` asserted the old rule: when the journal is full, the oldest operation goes, there a folder operation before six sidecar writes. The rule changed (decision 14, approved by the lead), so it now checks that the folder operation stays and that the oldest sidecar write is gone. It fails when sidecar writes don't go first, and when the size limit removes nothing.

## Decisions taken

1. **Two threads, each with its own worker process,** for writes and for reads, so that a large selection doesn't hold up the rows on screen. The process stays for 30 s after the last request; starting one for each key press would be slower.
2. **Only the last queued write is joined.** Two photos can share a sidecar, so joining across another photo's write would change the order.
3. **The conflict check compares contents,** not only size and time: a rating can change without changing either.
4. **An edit goes into every sidecar that belongs to the photo** (`IMG.CR2.xmp` and `IMG.xmp`), as ASSET-GROUP and the engine say. Photos that share one write it once. A sidecar that may belong to another photo is left alone and the photo gets its own.
5. **For reading, stars, flag and label come each from the first sidecar that has them.** Only a rejection doesn't mix with the stars of another sidecar, because it hides stars: a first sidecar that rejects takes none from the second, and a rejection in the second one doesn't reject a photo that has stars or a flag from the first. The stars that the second one kept with its rejection count; when it kept none, the ones inside the photo do. Such a pair is in doubt. The grid's overlay asks the same reader, so both agree.
6. **A rejection keeps the stars inside the photo,** which would otherwise be hidden by a 0 when the rejection ends. The service reads them with `readMetaKeys`, the reader that the grid uses in the viewer process, which also looks at the XMP packet inside a photo. So "no XMP is parsed in the viewer" is true for sidecars and for the engine, and the counter of the tests sees only the engine. Stars from the photo's other sidecar come first, because they are what it shows, or would show without a rejection that hides them. When neither is known, the rejection is refused with a text. A photo that can be read but is damaged has no stars and can be rejected.
7. **A write-protected sidecar is refused on every system.** Linux would allow the replacement.
8. **A drive that reports an error while saving** makes the item `Failed` in the journal and `Unconfirmed` in the result, which counts as saved (lead, December 31, 2026). Decisions 22 to 28 are about that.
9. **After three failures of the worker in a row the rest of the operation is given up,** so a hanging worker costs three deadlines and not one for each photo.
10. **Closing the app** gives queued writes 5 s. What isn't written by then is left out, and no file is left half-written.
11. **Codes instead of sentences** in the result, with two exceptions in `PhotoResult::help`. They are in the context `Sidecar` of the test catalog.
12. **The worker lists the whole folder for each write.** It is one listing of names, without looking at each file. An index could replace it if it is measured as slow in very large folders.
13. **Reads of single photos share a listing for two seconds,** because an overlay asks photo by photo and a listing for each would take minutes in a folder with thousands of sidecars. The viewer checks each such answer against the disk, and a write of this app ends the listing at once. The folder's modified time isn't used: some cards don't keep it.
14. **1,000 sidecar writes stay in the history,** five times the limit of the others: several hundred photos with a few key presses each. A smaller number would end undo within one culling session. Each write reads the state of all records first, so a much larger one would slow every key press. What records cost is in "Time with many kept copies".

15. **An answer that a write overtook is read again,** up to five times, instead of being marked as old: C2 would have to ask again anyway. Only the photos concerned are read again. They are found by the sidecar's name without its folder, so that another spelling of the folder isn't missed.
16. **One moment of two seconds for all empty sidecars of a write.** A moment for each would hold up a large selection for minutes. It stays one operation with one `finished()`, and its journal record stays open for that time; a running operation isn't shown as interrupted. A sidecar that is cut short is refused at once, as before.
17. **The attempt to remove or replace a file that is in use** ends after `patienceMs` for one item and after five times that for an operation, and at once when the app closes. A new sidecar is placed by `placeNewFile()`, which waits `patienceMs` for each file.
18. **A photo that is only online, and whose sidecar has no stars, can't be rejected** (asked for: reject it without the stars, and let the end of the rejection remove the rating). The format can't say it. `RatingBeforeReject` is always written, 0 means that there were no stars, and the end of a rejection always writes a rating (docs/DEP-DECISIONS.md, the table in C1A-HANDOFF.md). It needs a third value there, in the engine and in its rules, and older versions would read it as 0 stars. That is a change for CLOUD-FILES. The lead decided on December 30, 2026 that the refusal stays in 1.0, with its text. Nothing is downloaded.
19. **For a sidecar that contradicts itself, the worker finds out what about** by trying two edits in memory, one of the label and one of the rating: what is left tells. The engine has one bit for all. It costs two more passes, only for such files. An edit that the engine refuses proves nothing: then the rating counts as in doubt, and the label only when the rating doesn't explain it. So a label that contradicts itself too can be missed beside a rating that can't be edited.
20. **Later writes overtake one that waits for another program's save,** unless one of their photos could share a sidecar with one of its photos. All of its photos count, also those that are written by then, because its result says what they have. They are compared by the sidecar's name without its folder, as in decision 15. So two photos of the same name in two folders wait for each other, which costs two seconds at most.
21. **100,000 photos** may wait or run in all writes together, and as many in reads. A single request is always taken when nothing else is there.

22. **Only an error of the drive gives the note.** A write can also be `Unconfirmed` because nobody could ask, for example while a virus scanner has the new file open. Then the earlier sidecar is kept all the same and the next write of that sidecar in the same run settles it if it is confirmed, but "the drive reported an error" would be wrong, so there is no note.
23. **The note names one folder,** because photos of several drives can be in one write. A second new folder in the same write gets its note with the next one.
24. **A sidecar is recognised by its exact path.** Another spelling of the folder has a chain of its own, so it can cost one more copy. Each chain compares the file itself before anything goes, so none removes or releases what the other one left.
25. **The chain is the only proof** (the lead's rule, after the last review). The service removes a file only if it is exactly the one that it put in place last, by content, file number, size and time, and only while the copy that it kept itself is untouched. On a drive without lasting file numbers nothing is ever removed. A file whose number isn't the one of the temporary copy it was written as starts no chain either, because another program may have replaced it in that moment.
26. **What another program or window wrote** between two of our writes, or in the last moment before a replace, ends the chain and stays when the drive doesn't confirm our write. The marks are changed in it, not in the older one. If nobody can read what was moved aside, nothing is released.
27. **The copies go before `finished()`,** so the window for kept files is right when it refreshes. If a copy or its record is in use then, it stays for the person and isn't tried again. Closing is checked between two copies.
28. **The new calls are on `Record`, not on `Journal`.** The app's journal is wrapped by a class that passes each call of `Journal` on by hand (`src/app/restart_report.cpp`), and a call with a default that it doesn't know would do nothing there. A write that needs them has a record anyway.

## After an error of the drive

Lead decision of December 31, 2026. The base gives a text after a replace when the drive reports an error, when it did so earlier for that folder in this run of the app, and when nobody could ask the drive.

1. **Saved, with a note.** Such a write is `Unconfirmed`, which `landed()`. The journal records the item as `Failed`, as its contract says, so there is no undo for it, and the window for kept files lists the copy. A new sidecar gives no text after an earlier error, so the service asks `isInUnsavedFolder()` itself, which costs nothing as long as there was no error.
2. **One kept copy for each unbroken chain.** What the replace moved aside goes only if it is the last file of the service's own chain and the chain's copy is still there. `Record::removeHeld()` removes it before the outcome is recorded, with `Operation::removeBackup()` and its proof. In every other case it stays and is the copy of a new chain. A sidecar that was made after the error keeps its first version like that.
3. **The copy goes after a confirmed write that goes on from the chain's last file.** Confirmed is a replace without a text. `OperationJournal::releaseBackup(operation, index, sha256)` removes it only while the sidecar has the new content, and only if the held file has the content that `sealPreimage` copied; the comparison and the removal are `removeIfContent()`, as in `removeBackup()`. A record without a `Done` item goes with its last copy, unless it has the sealed copy of another item. Any other stays in the history. A new file releases nothing.
4. **A restart ends every chain.** Nothing is searched, and nothing is taken over from an earlier run or another window. An error that the drive reports counts for its folder until the program is started again, so after a real error nothing in that folder is confirmed in the same run, and the copies of that run stay until the person clears them. A copy goes by itself only when nobody could ask the drive for a moment and the next write of that sidecar is confirmed.
5. **The price is accepted** (lead, December 31, 2026): after an error that the drive really reports, one copy for each photo changed in that folder stays until the person clears it.
6. **One odd case is accepted** (lead). This window writes S1 without a confirmation and keeps S0. Another window, or the same folder by another path, writes S2 and keeps S1. The person deletes the sidecar and puts S1 back. When this window writes again without a confirmation, S1 is exactly the last file of its chain, so it goes, although its name may have been saved by then. S0 stays, and S1 is still sealed in the journal until that record is pruned. The same can happen in one window when nobody could ask the drive for a moment, and the name of S1 was saved afterwards without a write of the service, as by renaming the photo and taking that back (point 2 of `C1B-REVIEW-RULE.md`).
7. **A photo that isn't marked again keeps its copy** (lead). Nothing asks the drive about it at the next start.
8. **Speed.** All of it runs on the service's own thread. The drive gets no further question, and the outcomes of a write are recorded in one step as before.

## Known limit

A RAW and a JPEG whose stars differ, where the RAW has its own sidecar and both have the shared one, which has no stars: rejected together and unmarked again, each shows its own stars as before, but the shared sidecar now has the JPEG's, so the RAW's stars are `starsInDoubt`. A rejection has to write down the stars, and one file can't say two numbers. The same format change as in decision 18 could end it.

## Grant check

`git diff --name-only 4ff9bfca d4bb6c58` and `git diff --name-only 994deab6 HEAD`:

- In the row: `src/worker/main.cpp`, `src/app/sidecar_service.{hpp,cpp}`, `src/app/viewer_controller.cpp`, `include/glancelot/viewer_controller.hpp`, `tests/sidecar_write_tests.cpp`, `cmake/SidecarTests.cmake`, `CMakeLists.txt`, this file.
- Granted by the lead with the task: `src/app/metadata_keys.cpp`. The stamp that the lead asked for after the review also needed `src/app/metadata_keys.hpp`.
- Granted by the lead on December 25, 2026: `app/main.cpp`, one connection and the include it needs; `src/app/operation_journal.cpp` (`withRoom`), `src/app/operation_journal_internal.hpp` and one sentence in `docs/contracts/OPERATION-JOURNAL.md`, for the limit of the history.
- Granted by the lead on December 25, 2026: `tests/operation_journal_tests.cpp`, the assertion in `sizeLimitHolds`.
- Granted by the lead on December 30, 2026: `translations/glancelot_en_XA.ts`, the two texts of the service.
- Granted on December 31, 2026: three lines in `tests/path_writes_tests.cpp`. That test fails for every new place that writes by path until its author adds the reason.
- Granted by the lead on request: `src/app/mutation_journal.{hpp,cpp}` (virtual functions of `Record` with defaults that refuse or do nothing, enforced order, own commits) and `src/worker/sidecar_{server,protocol}.hpp` (version, limits on both sides, the same process limits as decoding).

- Granted by the lead on December 31, 2026: `include/glancelot/operation_journal.hpp`, `src/app/operation_journal_reconcile.cpp`, the paragraph in `docs/contracts/OPERATION-JOURNAL.md` and the test in `tests/operation_journal_tests.cpp`, all for `releaseBackup()`; and `tests/path_writes_tests.cpp`.

## Open questions for the lead

Answered on December 25, 2026: `app/main.cpp` may connect `SidecarService::finished` to `RestartReport::refresh` (done), C2 installs the rating overlay, and sidecar writes get a limit of their own in the journal (decision 14). On December 30, 2026: the catalog is part of this packet, a photo's own metadata is never a conflict, and photos at very long paths are to be supported.

Open:

1. Decision 18 and the known limit need a change of the sidecar format, in CLOUD-FILES.
2. The time with many records ("Time with many kept copies"). JOURNAL-SPEED (PR 148) is the packet for it; what follows is why. The smallest remedy, in `src/app/operation_journal.cpp`: `begin()` writes a small grant for the earlier content of a sidecar write into the record when there is room, so `reserve()` needs no measurement of its own, and a sidecar write doesn't measure again at its end, because the next `begin()` does. That leaves one of three measurements, by calculation about 170 ms instead of 357, and two of four once the history is full. To come near the 20 ms that the lead named, that one has to take size and time from a single listing and look at each record once. For the check at the start: one listing before the loop, passed on to `claim()`, as `list()` and `unnamedFiles()` do it.
3. The window for kept files has to offer clearing these copies together, see step 9 of the contract. Today it has one entry for each file, and Move to Trash, Put back and the others act on one entry. Not built here.

Answered on December 31, 2026: the decision above replaces the earlier plan to refuse a write in such a folder; no text from the replace counts as confirmed; `releaseBackup()` has its grant; a photo that isn't marked again keeps its copy.

## Unverified

- Everything on Windows. A green Linux run says nothing about the Windows branches: `isRemote` and `synced` in the service, the file in use in `mutation_journal.cpp`, the binary pipes of the worker, and `die()`, `fakeWorker()`, `InUse` and `main()` of the test. They need MSVC, in the hosted `viewer` job or the full gate. The runs e and f only make sense there.
- A photo at a very long path on Windows: the row "a long path" of `namesOfAllKinds` is expected to pass there now, and to fail in run e.
- **For the Windows run:** `aSidecarWithANamedStreamLosesNothing` has a sidecar with a named stream and two writes that aren't confirmed. It must keep the first content, and it prints how many copies stay. One means that Windows leaves the new file's time alone, two that each such write leaves a copy. And `oneCopyIsKeptForEachSidecar` (one photo, 20 times) shows whether the new file keeps its number through `ReplaceFileW`.
- Real sidecars from Lightroom, Capture One and darktable; the samples are written by hand.
- Network drives, drives that are full, and files that are only online.
- How long one key press takes on Windows and on a real drive until the sidecar is written. On Linux it is measured, see "Time with many kept copies".
