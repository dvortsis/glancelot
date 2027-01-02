# Marks that wait are written down after a moment (MARKS-AT-FORCED-EXIT, second part)

- **Branch:** `claude/marks-waiting`, a draft pull request with base `lead/integrate-27`. The tip is the head of the pull request.
- **Base:** `d7e6949156dfcaaf54f82d639bb47c9680eb2235`, the tip of `lead/integrate-27` when this was cut.
- **Runs:** nothing was compiled when this was written. One plain run and one with faults are queued on the Linux machine, with `-faults` in the name of the second. What must be green and red is below.

## What a person sees

Nothing new while marks are saved quickly. Marks that wait longer than a moment, as on a slow or sleeping drive, are written down as at the end of the app. The next start makes the same offer with the same words, and only for marks that aren't saved by then. No setting and no text is new.

## How it works

- Each waiting mark has the time of its first key. Once one has waited for a second, `CullingController` writes all open marks with the `kept_marks::Store` that was there: the same file, the same lock for each window, the same comparison.
- The interface thread only copies the lines. Comparing with what the person saw, sorting, encoding and writing run on the thread that the file already had.
- One save at a time. What is asked for meanwhile follows as one save. Between two saves lies at least a second, and ten times as long as the last one took. After a save that didn't work it is half a minute.
- While others still wait, what is saved goes from the file after five seconds. When all are saved, the file goes, as before.
- A file that was written while marks were on their way says `"waiting":true`. Then the next start first looks which of them are saved and leaves those out. Files without the word are offered at once, as before.
- The last mark of a photo wins. If the file can have an earlier mark of a photo that is marked again, or of its RAW or JPEG half, the file gets the new mark before the sidecar does. The sidecar waits for that for two seconds at most, and not at all if the drive with the file refuses or hangs.
- `QSaveFile` writes beside the file and renames, so it is whole or not there. What such a write leaves behind is removed at the next start, only under the lock of that file and only with a name that `QSaveFile` makes.

About 170 lines of program code, comments included.

## Decisions taken

| Decision | Instead of | Why |
| --- | --- | --- |
| The age of each mark counts | How long the line hasn't been empty | Somebody who marks quickly on a fast drive always has something in the line |
| All open marks are written, not only the old ones | Only those that waited for a second | One save has them all, and the next one comes later |
| A mark for a photo that the file may name waits for the file | Both at the same time | Else the file could name an earlier mark as the last one. It costs a wait of up to about a second for that sidecar and those behind it. The mark shows at once all the same |
| Only marks that are saved are left out of the offer, and marks that can share a sidecar stay together until all of them are | Leaving out everything that needs no write | The other answers belong to "Save them now", as today |
| The offer waits for that look for five seconds at most. Then all are offered, and the text is put right when the drive answers | Waiting as long as the drive takes | A sleeping drive must not hide the offer |
| A file written at closing has no such word and is offered at once | Looking first always | This part stays as it was reviewed |
| A name without a capital letter, such as `.json.backup`, isn't removed | Removing every name of that form | A person can have chosen it. One of 64 leftovers stays because of that |
| The file's version stays 1 | 2 | No version with this file was released, and a reader that doesn't know the word ignores it |

## What one save costs

`whatOneSaveCosts` prints it for 1, 100 and 2,000 marks: the time on the interface thread, and the time and the size of a save. Read the numbers in the log of the plain run; nothing was measured when this was written. 100 quick marks cost no save on a fast drive. On a drive that takes a tenth of a second for each, a few; `aSlowDriveNeedsAFew` prints how many, and is red above 25.

## Files

`src/app/culling_controller.*`, `src/app/kept_marks.*`, `tests/marks_waiting_tests.cpp`, `cmake/MarksWaitingTests.cmake`, `CMakeLists.txt` (one line), `tests/path_writes_tests.cpp` (one more place in the settings folder that removes a file), `docs/SUPPORTED-CAPABILITIES.md` (one sentence), `docs/RELEASING.md` (the word in the file), this handoff. No shared header, no text, no translation.

## Tests and fail-before

`marks_waiting` runs the controller with the real service, journal and decoder, in folders of a `QTemporaryDir`. It starts itself as a second copy of the app, which ends at a chosen moment or is ended through its own process object.

The fault patch runs one test with one fault each. All of `marks_waiting_fault_1` to `_16` must be red, each by a comparison and not by the limit of 300 s. `marks_waiting_control` must be green: it is red if the program wasn't built.

| Fault | Taken away | Must be red |
| --- | --- | --- |
| 1 | the age of each mark | `aQuickDriveNeedsNoFile` |
| 2 | the rest between two saves | `aSlowDriveNeedsAFew` |
| 3 | the save while marks wait | `whatWaitedIsOffered`, both rows |
| 4 | the look before the offer | `whatWasSavedIsNotOffered`, both rows |
| 5 | marks of one sidecar stay together | `marksOfOneSidecarStayTogether` |
| 6 | writing beside the file | `aFileIsWholeOrNotThere`, both rows |
| 7, 8 | removing leftovers; asking for the lock first | `whatIsHalfWrittenGoes` |
| 9 | the file before the sidecar | `theFileHasTheLastMark`, both rows |
| 10 | the other half of a RAW and JPEG pair | the same, the row with the RAW file |
| 11 | the same for a mark of an earlier run | `theFileKnowsThatAnEarlierMarkEnded` |
| 12 | the limit for that wait | `aFileThatHangsHoldsNothingUp` |
| 13 | the rest between two saves while a key is held | `aHeldKeyNeedsAFew` |
| 14 | the limit for the look | `aSlowDriveHidesNoOffer` |
| 15 | taking out what is saved | `whatIsSavedLeavesTheFile` |
| 16 | the word in the file | `theFileSaysThatMarksWereWaiting` |

Without a fault of its own: `whatOneSaveCosts`, which measures.

The plain run has `marks_waiting`, `kept_marks`, `kept_marks_ui`, `culling_controller`, `culling_ui`, `culling_large_ui`, `culling_pairs_ui`, `culling_question_ui`, `mark_filter`, `mark_filter_ui`, `restart_report`, `restart_report_ui`, `path_writes`, `sidecar_write`, `window_slots` and `batch27_join`. All must be green. No assertion of an earlier test was changed.

`aQuickDriveNeedsNoFile` says "this machine can't tell" if a mark took longer than 0.9 s in each of five rounds. That is the machine, not the app.

## Unverified

- Compiling and every test, until the runs are read. Windows entirely; the plan for it is ready.
- A selection of tens of thousands of photos on a slow drive. The copy on the interface thread grows with their number.

## Known gaps

- If the drive with the settings takes longer than two seconds, a sidecar is written before the file knows of it.
- A photo that is marked again in the first moment of a start, before the file of an earlier run has been read, isn't held back for the file.
- Programs of others: as in `MARKS-AT-FORCED-EXIT-HANDOFF.md`.

`ui-design-skills`: no control, text or layout changes, so none was needed.
