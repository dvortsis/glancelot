# C1B handoff: ratings into sidecars, through the worker and the journal

`SidecarService` puts stars, flags and colour labels into XMP sidecars. The decoder process finds the sidecars of a photo and reads and edits the XMP. The viewer reads and writes the files, each write recorded in the operation journal with the earlier content sealed first. Nothing calls it yet: the keys are C2.

| | |
| --- | --- |
| Branch | `claude/c1b`, PR 131, stacked on `claude/b2-slim-b3-report` (PR 129) |
| Exact base | cut from `2733158b9efe78bacb6b28c00f6648113adc7086`; merged forward up to `4ff9bfcaa011f74029214e4eb4bd19389aee3837`. Then `main` at `5bcb9bdf24006163d515142348987325131010f2` was merged (`994deab6`), which the base doesn't have yet |
| To see only this part | `git diff 4ff9bfca d4bb6c58`, `git show --cc 994deab6` for the merge, and `git diff 994deab6 HEAD` |
| State | approved by reading at `d4bb6c58`. Not reviewed yet: the section "The merge of `main`". The runs at `8beb0656` are queued |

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
- **`writesPending`** (a property with `writesPendingChanged()`) is true while a write waits or runs. It changes after `finished()` and `pendingChanged()`. Closing can wait for it; `finishQueue()` still runs at the end and gives what is left five seconds.
- **`PhotoResult::help`** is a translated sentence for the user, set where the code alone doesn't say what helps: an empty sidecar (`Changed`) and a rejection of a photo that can't be read (`Unreadable`). Show it instead of the text for the code when it isn't empty.
- `WriteResult::why` goes into `mutation_journal::unrecordedText`. The other codes have no text of their own.
- `Written` with a `detail`: the earlier file is still beside the sidecar because another program had it open, and it was compared. The journal lists it. Nothing has to be said.
- A write invalidates the keys of the photos it was given. A RAW whose JPEG was rated shares the sidecar: C2 has to invalidate that row, or pass the whole asset group.
- A photo with a save conflict should be read again before the user decides.

## Tests

`tests/sidecar_write_tests.cpp` (`sidecar_write`): a real journal and the real decoder, in a `QTemporaryDir`. The program starts itself as a viewer that is killed, and as a decoder that misbehaves. It has counting stand-ins for `xmp::read` and `xmp::rewrite` and doesn't link the engine; `cleanup()` checks after every test that the count is 0.

(The table of changes that must fail follows with the runs at `a942bc58`.)

(The runs follow here.)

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
8. **A drive that reports an error while saving** makes the item Failed in the journal and `Unconfirmed` in the result, never Done.
9. **After three failures of the worker in a row the rest of the operation is given up,** so a hanging worker costs three deadlines and not one for each photo.
10. **Closing the app** gives queued writes 5 s. What isn't written by then is left out, and no file is left half-written.
11. **Codes instead of sentences** in the result, with two exceptions in `PhotoResult::help`. They are in the context `Sidecar` of the test catalog.
12. **The worker lists the whole folder for each write.** It is one listing of names, without looking at each file. An index could replace it if it is measured as slow in very large folders.
13. **Reads of single photos share a listing for two seconds,** because an overlay asks photo by photo and a listing for each would take minutes in a folder with thousands of sidecars. The viewer checks each such answer against the disk, and a write of this app ends the listing at once. The folder's modified time isn't used: some cards don't keep it.
14. **1,000 sidecar writes stay in the history,** five times the limit of the others: several hundred photos with a few key presses each. A smaller number would end undo within one culling session. Each write reads the state of all records first, so a much larger one would slow every key press. The time with 1,000 records isn't measured.

15. **An answer that a write overtook is read again,** up to five times, instead of being marked as old: C2 would have to ask again anyway. Only the photos concerned are read again. They are found by the sidecar's name without its folder, so that another spelling of the folder isn't missed.
16. **One moment of two seconds for all empty sidecars of a write.** A moment for each would hold up a large selection for minutes. It stays one operation with one `finished()`, and its journal record stays open for that time; a running operation isn't shown as interrupted. A sidecar that is cut short is refused at once, as before.
17. **The attempt to remove or replace a file that is in use** ends after `patienceMs` for one item and after five times that for an operation, and at once when the app closes. A new sidecar is placed by `placeNewFile()`, which waits `patienceMs` for each file.
18. **A photo that is only online, and whose sidecar has no stars, can't be rejected** (asked for: reject it without the stars, and let the end of the rejection remove the rating). The format can't say it. `RatingBeforeReject` is always written, 0 means that there were no stars, and the end of a rejection always writes a rating (docs/DEP-DECISIONS.md, the table in C1A-HANDOFF.md). It needs a third value there, in the engine and in its rules, and older versions would read it as 0 stars. That is a change for CLOUD-FILES. The lead decided on December 30, 2026 that the refusal stays in 1.0, with its text. Nothing is downloaded.
19. **For a sidecar that contradicts itself, the worker finds out what about** by trying two edits in memory, one of the label and one of the rating: what is left tells. The engine has one bit for all. It costs two more passes, only for such files. An edit that the engine refuses proves nothing: then the rating counts as in doubt, and the label only when the rating doesn't explain it. So a label that contradicts itself too can be missed beside a rating that can't be edited.
20. **Later writes overtake one that waits for another program's save,** unless one of their photos could share a sidecar with one of its photos. All of its photos count, also those that are written by then, because its result says what they have. They are compared by the sidecar's name without its folder, as in decision 15. So two photos of the same name in two folders wait for each other, which costs two seconds at most.
21. **100,000 photos** may wait or run in all writes together, and as many in reads. A single request is always taken when nothing else is there.

## Known limit

A RAW and a JPEG whose stars differ, where the RAW has its own sidecar and both have the shared one, which has no stars: rejected together and unmarked again, each shows its own stars as before, but the shared sidecar now has the JPEG's, so the RAW's stars are `starsInDoubt`. A rejection has to write down the stars, and one file can't say two numbers. The same format change as in decision 18 could end it.

## Grant check

`git diff --name-only 4ff9bfca d4bb6c58` and `git diff --name-only 994deab6 HEAD`:

- In the row: `src/worker/main.cpp`, `src/app/sidecar_service.{hpp,cpp}`, `src/app/viewer_controller.cpp`, `include/glancelot/viewer_controller.hpp`, `tests/sidecar_write_tests.cpp`, `cmake/SidecarTests.cmake`, `CMakeLists.txt`, this file.
- Granted by the lead with the task: `src/app/metadata_keys.cpp`. The stamp that the lead asked for after the review also needed `src/app/metadata_keys.hpp`.
- Granted by the lead on December 25, 2026: `app/main.cpp`, one connection and the include it needs; `src/app/operation_journal.cpp` (`withRoom`), `src/app/operation_journal_internal.hpp` and one sentence in `docs/contracts/OPERATION-JOURNAL.md`, for the limit of the history.
- Granted by the lead on December 25, 2026: `tests/operation_journal_tests.cpp`, the assertion in `sizeLimitHolds`.
- Granted by the lead on December 30, 2026: `translations/glancelot_en_XA.ts`, the two texts of the service.
- Not in the row: three lines in `tests/path_writes_tests.cpp`. That test fails for every new place that writes by path until its author adds the reason.
- Granted by the lead on request: `src/app/mutation_journal.{hpp,cpp}` (three virtual functions, defaults that refuse, enforced order, own commit) and `src/worker/sidecar_{server,protocol}.hpp` (version, limits on both sides, the same process limits as decoding).

## Open questions for the lead

Answered on December 25, 2026: `app/main.cpp` may connect `SidecarService::finished` to `RestartReport::refresh` (done), C2 installs the rating overlay, and sidecar writes get a limit of their own in the journal (decision 14). On December 30, 2026: the catalog is part of this packet, a photo's own metadata is never a conflict, and photos at very long paths are to be supported.

Open: decision 18 and the known limit need a change of the sidecar format, in CLOUD-FILES.

## Unverified

- Everything on Windows. A green Linux run says nothing about the Windows branches: `isRemote` and `synced` in the service, the file in use in `mutation_journal.cpp`, the binary pipes of the worker, and `die()`, `fakeWorker()`, `InUse` and `main()` of the test. They need MSVC, in the hosted `viewer` job or the full gate. The runs e and f only make sense there.
- A photo at a very long path on Windows: the row "a long path" of `namesOfAllKinds` is expected to pass there now, and to fail in run e.
- Real sidecars from Lightroom, Capture One and darktable; the samples are written by hand.
- Network drives, drives that are full, and files that are only online.
- How long one key press takes until the sidecar is written, also in a folder with many thousands of photos.
