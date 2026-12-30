# C1B handoff: ratings into sidecars, through the worker and the journal

`SidecarService` puts stars, flags and colour labels into XMP sidecars. The decoder process finds the sidecars of a photo and reads and edits the XMP. The viewer reads and writes the files, each write recorded in the operation journal with the earlier content sealed first. Nothing calls it yet: the keys are C2.

| | |
| --- | --- |
| Branch | `claude/c1b`, PR 131, stacked on `claude/b2-slim-b3-report` (PR 129) |
| Exact base | cut from `2733158b9efe78bacb6b28c00f6648113adc7086`; merged forward up to `4ff9bfcaa011f74029214e4eb4bd19389aee3837` |
| To see only this part | `git diff 4ff9bfca HEAD` |
| State | **Waiting for its next test runs, not ready for review** (December 29, 2026). One Linux run, of the older commit `0a3b7904`: it builds, and 3 of 9 test programs fail (see "The Linux run"). The newer commits have never been compiled or run, and nothing has run on Windows |

## What changed

- **`src/worker/sidecar_protocol.hpp`** (new): the messages, their version and the limit of every length, used by both sides.
- **`src/worker/sidecar_server.hpp`** (new) and one dispatch line in `src/worker/main.cpp`: `glancelot-decoder --sidecar-server`, with the requests `resolve`, `read` and `rewrite`. It lists folders. It opens no photo or sidecar and writes nothing.
- **`src/app/sidecar_service.{hpp,cpp}`** (new): the service, its two threads and the write itself.
- **`src/app/mutation_journal.{hpp,cpp}`**, in its own commit: `Record` gets `preimagePathFor`, `seal` and `replaceInPlace`. The defaults refuse. The real record replaces a file only after the item was sealed, once per seal, and only with the recorded paths.
- **`src/app/operation_journal.cpp`**, in its own commit with its test and one sentence in the contract: finished sidecar writes have a limit of their own, 1,000, and go first when the journal is full.
- **`src/app/metadata_keys.cpp`**: a number outside -1 to 5 from the sidecar overlay counts as none, as it does inside a photo.
- **`ViewerController::sidecarService()`**, `cmake/SidecarTests.cmake`, one include line in `CMakeLists.txt`.

## One write

1. The worker names the sidecars. The viewer accepts only the photo's two possible sidecar names in its own folder.
2. The viewer takes a snapshot of the sidecar, reads it and has it edited. "Nothing to change" ends here, without a record.
3. The intent is recorded. If that fails, nothing is written.
4. The new content goes into a temporary copy, which is synced.
5. The earlier content is sealed in the journal. The journal compares size, time and identity; then the checksum of the sealed copy is compared with what was read in step 2. Any difference is a save conflict.
6. The sidecar is replaced, and the outcome is recorded.

## For C2

- `write(photos, edit)` returns at once with an id. `pendingEdit(photo)` with `sidecar::preview(marks, edit)` shows the key immediately; `finished(result)` brings the marks as written, or the failure for each photo.
- While the last write waits (150 ms) or stands in the queue, another one for the same photos joins it. One call is one operation in the journal and one `finished()`, for any number of photos.
- `read(photos)` answers with `marksRead()`. `reader()` does the same for a worker thread and is meant for `setRatingOverlay`. **C2 installs the overlay** (lead, December 25, 2026); this part installs nothing. `PhotoMarks::rating()` is the overlay's value.
- `WriteResult::why` goes into `mutation_journal::unrecordedText`. The other codes have no text for the user yet.
- A write invalidates the keys of the photos it was given. A RAW whose JPEG was rated shares the sidecar: C2 has to invalidate that row, or pass the whole asset group.
- A photo with a save conflict should be read again before the user decides.

## Tests

`tests/sidecar_write_tests.cpp` (`sidecar_write`): a real journal and the real decoder, in a `QTemporaryDir`. The program starts itself as a viewer that is killed, and as a decoder that misbehaves. It has counting stand-ins for `xmp::read` and `xmp::rewrite` and doesn't link the engine; `cleanup()` checks after every test that the count is 0.

**To be run as fail-before evidence.** Each line is one change that has to make the test fail.

| Test | Change that must make it fail |
| --- | --- |
| `aRecordRefusesWhatIsNotSealed` | the default `seal` returns Ok; the default `replaceInPlace` returns true; `RealRecord::replaceInPlace` without the `sealed_` check; without the comparison of the paths; `find` instead of `erase` in `sealed_` |
| `aJournalThatCantSealWritesNothing` | the temporary copy isn't removed after a refused seal. Ignoring the status of `seal` alone isn't enough: `replaceInPlace` refuses too |
| `aWriteIsRecordedWithTheEarlierContent` | no `preimagePath` in the intent; undo `None`; the partial copy isn't renamed but copied and left |
| `aNewSidecar` | undo `RestorePreimage` for a new file |
| `nothingToChangeNeedsNoRecord` | `prepare()` doesn't return for `changed == false` |
| `aSidecarThatCantBeEditedStays` | the refusal of the engine is ignored |
| `whatIsNoOrdinaryFileStays`, `aLinkedSidecarIsNotFollowed` | without the checks for the kind and link, or for write protection, in `prepare()` |
| `killed` | replace before `seal`; outcomes recorded before the replace |
| `withoutAJournalNothingIsWritten` | the status of `intents` is ignored; a missing journal is treated as "write without a record" |
| `aJournalThatStopsPartwayStopsTheWrites` | `refuse()` doesn't set `refused_`, so the next batch is recorded and written |
| `aLostOutcomeIsFoundAtTheNextStart` | `finish` is called although `lost_` is set |
| `ratingsLeaveTheRestOfTheHistory` | sidecar writes are counted with the others; they have no limit; when the size limit needs room, the oldest operation of any kind goes first |
| `aChangedSidecarIsNotOverwritten` | the snapshot is taken after the content is read; on Windows, for "same size and time", without the checksum comparison; `placeNewFile` replaced by a plain rename for "appeared at the last moment" |
| `aSaveInTheLastMomentIsKept` | the held file is removed without the journal's comparison; `edited` isn't reported |
| `aFailedReplaceLeavesTheSidecar` | the temporary copy isn't removed after a failure |
| `aDriveThatCantSaveIsNotDone` | the text in `why` is ignored after a successful replace |
| `aBadWorkerLeavesTheSidecar` | for each row, without its check in `Worker::ask`, `bodyBytes`, `namesASidecar` or `prepare()` |
| `theFakeWorkerIsGoodOtherwise` | shows that the rows above fail for the reason they name |
| `aHangingWorkerIsNotAskedForEveryPhoto` | without `kMaxFailures` |
| `theDecoderChecksItsRequests` | for each row, without its check in `sidecar_server::run` |
| `whichSidecar`, `noSidecarForWhatIsNoPhoto` | only the first existing sidecar is written; the grouping is left out; the check for a regular file is left out |
| `manyPhotosAreOneOperation` | targets aren't joined for RAW and JPEG; one record for each photo |
| `quickKeysBecomeOneWrite` | without the joining in `write()`; `pendingChanged` only after the write |
| `anotherPhotoInBetweenKeepsTheOrder` | an earlier write in the queue is joined, not only the last one |
| `closingWritesWhatIsQueued` | the destructor stops the write lane at once |
| `senselessEditsAreNotQueued` | without `sensible()` |
| `previewAndJoinedEditsMatchTheEngine` | in `combined`, stars don't end a rejection; in `preview`, the stars from before a rejection are lost |
| `aRejectionKeepsTheStarsInsideThePhoto` | `photoStars` isn't sent, or is used although the sidecar has stars |
| `whatSidecarsSay` | `rating()` ignores the flag; a photo without a sidecar isn't `known` |
| `singleReadsShareAListing` | `reuse` is always false; without `countReplaced()` |
| `aNewSidecarIsSeenAtOnce` | without `stillTrue()` |
| `aRatingOutOfRangeCountsAsNone` | the overlay's number is used without `ratingFrom` |
| `aWriteMakesTheRowReadAgain` | without `invalidate` |
| `cleanup()` | a call of `xmp::read` anywhere in the service |

On Linux, the row "same size and time" may already be caught by the journal's own comparison, so the checksum comparison may show its effect only on Windows.

### The Linux run

One run on December 26, 2026, in the Linux test container (GCC, Release, offscreen), of `0a3b7904` with one patched line in `sizeLimitHolds`. No commit has exactly that tree: that line was committed later, in a longer form.

```
1/9 operation_journal ..........***Failed   18.35 sec
2/9 operation_journal_service ..   Passed   28.64 sec
3/9 restart_report .............   Passed   16.42 sec
4/9 operation_journal_ui .......   Passed   18.24 sec
5/9 restart_report_ui ..........***Failed   35.68 sec
6/9 xmp_engine .................   Passed   24.14 sec
7/9 sidecar_write ..............***Failed   21.86 sec   (72 passed, 8 failed, 0 skipped)
8/9 meta_roles .................   Passed   17.05 sec
9/9 meta_roles_ui ..............   Passed    7.85 sec
67% tests passed, 3 tests failed out of 9
```

| Red | Cause | State |
| --- | --- | --- |
| `sidecar_write`: `ratingsLeaveTheRestOfTheHistory`, 10 instead of 11 | A wrong number in the test. Finishing an operation prunes too, so the limit holds exactly afterwards | Corrected in `b547be66`, not run |
| `sidecar_write`: `aRatingOutOfRangeCountsAsNone`, all 7 rows, no keys stored | The test, from reading the code. It took the modified time from `snapshotTarget`, which counts from 1970 on Linux, while `loadMetaKeys` compares with `std::filesystem`'s file clock. The file then looked changed and its keys weren't stored. The app isn't affected: `loadMetaKeys` gets its times only from the folder listing, which uses the file clock too, and the times from `snapshotTarget` are only compared with each other | Corrected in `fa897afe`, not run: the test takes the time from the listing's clock |
| `operation_journal`: `stillHeldOnlyLooks`, `discardRemovesWhatNothingElseCan(damaged)` | Not from this part: the same two failed in a run of the base at `2733158b` | The base has changed since. Look again in the next run |
| `restart_report_ui`: `everyRowOfALongListIsInReach`, `itFitsASmallWindowWithLargeText(100 %)` | Both also failed in a run of PR 129's branch without this part | Belongs to PR 129. Look again in the next run |

Lessons from the two red tests of this part:

- Work out an expected count from every step that can change it. Finishing a journal operation prunes, not only starting one.
- Take a file time from the same clock as the code under test. `snapshotTarget` and `std::filesystem` count from different years on Linux.

### Next steps

1. Run on Linux: `sidecar_write`, `xmp_engine`, `operation_journal*`, `restart_report*`, `meta_roles*`, and `fs_watch`, because `src/worker` changed.
2. Run the fail-before table above; none of it has been run. Three prepared patches have at least one change for every test in it except `theFakeWorkerIsGoodOtherwise`, which is the control, but not every change in it.
3. Build and test on Windows, then a fresh review.

### A test that had to change

`sizeLimitHolds` in `tests/operation_journal_tests.cpp` asserted the old rule: when the journal is full, the oldest operation goes, there a folder operation before six sidecar writes. The rule changed (decision 14, approved by the lead), so it now checks that the folder operation stays and that the oldest sidecar write is gone. It fails when sidecar writes don't go first, and when the size limit removes nothing.

## Decisions taken

1. **Two threads, each with its own worker process,** for writes and for reads, so that a large selection doesn't hold up the rows on screen. The process stays for 30 s after the last request; starting one for each key press would be slower.
2. **Only the last queued write is joined.** Two photos can share a sidecar, so joining across another photo's write would change the order.
3. **The conflict check compares contents,** not only size and time: a rating can change without changing either.
4. **An edit goes into every sidecar that belongs to the photo** (`IMG.CR2.xmp` and `IMG.xmp`), as ASSET-GROUP and the engine say. Photos that share one write it once. A sidecar that may belong to another photo is left alone and the photo gets its own.
5. **For reading, the first sidecar that says anything about stars or flag counts;** the label is looked at separately.
6. **A rejection keeps the stars inside the photo,** which would otherwise be hidden by a 0 when the rejection ends. The service reads them with `readMetaKeys`, the reader that the grid uses in the viewer process, which also looks at the XMP packet inside a photo. So "no XMP is parsed in the viewer" is true for sidecars and for the engine, and the counter of the tests sees only the engine. Photos whose content is only online are left out.
7. **A write-protected sidecar is refused on every system.** Linux would allow the replacement.
8. **A drive that reports an error while saving** makes the item Failed in the journal and `Unconfirmed` in the result, never Done.
9. **After three failures of the worker in a row the rest of the operation is given up,** so a hanging worker costs three deadlines and not one for each photo.
10. **Closing the app** gives queued writes 5 s. What isn't written by then is left out, and no file is left half-written.
11. **Codes instead of sentences** in the result, so this part adds no text to translate.
12. **The worker lists the whole folder for each write.** It is one listing of names, without looking at each file. An index could replace it if it is measured as slow in very large folders.
13. **Reads of single photos share a listing for two seconds,** because an overlay asks photo by photo and a listing for each would take minutes in a folder with thousands of sidecars. The viewer checks each such answer against the disk, and a write of this app ends the listing at once. The folder's modified time isn't used: some cards don't keep it.
14. **1,000 sidecar writes stay in the history,** five times the limit of the others: several hundred photos with a few key presses each. A smaller number would end undo within one culling session. Each write reads the state of all records first, so a much larger one would slow every key press. The time with 1,000 records isn't measured.

## Grant check

`git diff --name-only 4ff9bfca HEAD`:

- In the row: `src/worker/main.cpp`, `src/app/sidecar_service.{hpp,cpp}`, `src/app/viewer_controller.cpp`, `include/glancelot/viewer_controller.hpp`, `tests/sidecar_write_tests.cpp`, `cmake/SidecarTests.cmake`, `CMakeLists.txt`, this file.
- Granted by the lead with the task: `src/app/metadata_keys.cpp`.
- Granted by the lead on December 25, 2026: `app/main.cpp`, one connection and the include it needs; `src/app/operation_journal.cpp` (`withRoom`), `src/app/operation_journal_internal.hpp` and one sentence in `docs/contracts/OPERATION-JOURNAL.md`, for the limit of the history.
- Granted by the lead on December 25, 2026: `tests/operation_journal_tests.cpp`, the assertion in `sizeLimitHolds`.
- Granted by the lead on request: `src/app/mutation_journal.{hpp,cpp}` (three virtual functions, defaults that refuse, enforced order, own commit) and `src/worker/sidecar_{server,protocol}.hpp` (version, limits on both sides, the same process limits as decoding).

## Open questions for the lead

Answered on December 25, 2026: `app/main.cpp` may connect `SidecarService::finished` to `RestartReport::refresh` (done), C2 installs the rating overlay, and sidecar writes get a limit of their own in the journal (decision 14).

## Unverified

- All commits after `0a3b7904`, everything on Windows, and every line of the fail-before table. The newer code was read line by line for GCC and MSVC, which found nothing that shouldn't compile.
- A green Linux run says nothing about the Windows branches: `isRemote` and `synced` in the service, the binary pipes of the worker, and `die()`, `fakeWorker()` and `main()` of the test. They need MSVC, in the hosted `viewer` job or the full gate.
- Real sidecars from Lightroom, Capture One and darktable; the samples are written by hand.
- Network drives, drives that are full, and files that are only online.
- How long one key press takes until the sidecar is written, also in a folder with many thousands of photos.
