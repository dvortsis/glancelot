# Marks that wait are written down after a moment (MARKS-AT-FORCED-EXIT, second part)

- **Branch:** `claude/marks-waiting`, a draft pull request with base `lead/integrate-27`. The tip is the head of the pull request.
- **Base:** `d7e6949156dfcaaf54f82d639bb47c9680eb2235`, the tip of `lead/integrate-27` when this was cut.
- **After the review** (`docs/verification/MARKS-WAITING-REVIEW.md`): `lead/integrate-27` at `4cfcb2cd` was merged in. Then one commit for its blocking point, which is mechanical, and one for the other points. See "After the review".
- **Runs:** the first head, `128ef2e6`, was built and run on Linux. One function of `marks_waiting` was red by a mistake in the test, and `mark_filter_ui` and `culling_question_ui` were red as on the base. The program code after the review hasn't been compiled. One plain run and one with faults are queued, with `-faults` in the name of the second. What must be green and red is below.

## What a person sees

Nothing new while marks are saved quickly. Marks that wait longer than a moment, as on a slow or sleeping drive, are written down as at the end of the app. The next start makes the same offer with the same words, and only for marks that aren't saved by then. No setting and no text is new.

## How it works

- Each waiting mark has the time of its first key. Once one has waited for a second, `CullingController` writes all open marks with the `kept_marks::Store` that was there: the same file, the same lock for each window, the same comparison.
- The interface thread only copies the lines. Comparing with what the person saw, sorting, encoding and writing run on the thread that the file already had.
- One save at a time. What is asked for meanwhile follows as one save. Between two saves lies at least a second, and ten times as long as the next one will take, but five seconds at most. After a save that didn't work it is half a minute.
- While others still wait, what is saved goes from the file after five seconds. When all are saved, the file goes, as before.
- A file that was written while marks were on their way says `"waiting":true`. Then the next start first looks which of them are saved and leaves those out. Files without the word are offered at once, as before.
- The last mark of a photo wins. If the file can have an earlier mark of a photo that is marked again, or of its RAW or JPEG half, the file gets the new mark before the sidecar does. A mark waits for the save that has it, and not for a later one. Without a good save the sidecar goes on after two seconds, or later if saves take long, and at once if the drive with the file refuses or hangs.
- `QSaveFile` writes beside the file and renames, so it is whole or not there. What such a write leaves behind is removed at the next start, only under the lock of that file and only with a name that `QSaveFile` makes.

About 250 lines of program code, comments included.

## After the review

1. A newly set mark is written down within a second in every case, also while the next save is set for what has been saved. Only the rest between two saves can make that longer.
2. Each command that waits knows its last mark, and it goes on as soon as the file has that one. A key after the beginning of a save starts a new command, so that it doesn't hold the earlier one back.
3. The time that a sidecar waits for the file follows the last good save: two seconds, and twice as long as that save took. Before one of that size has been timed, the number of marks that wait is taken instead, at 20 for each millisecond. Never more than ten seconds without anything going on. Before such a save the file rests for as long as the last one took, so the drive has at least half of the time for others.
4. The test hook counts a write after it has noted what it needs.
5. A mark that an earlier run has kept counts for the RAW or JPEG half too.
6. The rest between two saves follows the next save and not the last one (decision of the lead). Its time is estimated from the number of marks that it will have, and from the time and the number of the last good one. So after a very large save, a new mark among few is written down within about a second again. While very many wait, the file is written at most every five seconds, and the time of the save comes on top. What waits for the file before its sidecar is written keeps its own rest, see 3.

## Decisions taken

| Decision | Instead of | Why |
| --- | --- | --- |
| The age of each mark counts | How long the line hasn't been empty | Somebody who marks quickly on a fast drive always has something in the line |
| All open marks are written, not only the old ones | Only those that waited for a second | One save has them all, and the next one comes later |
| A mark for a photo that the file may name waits for the file | Both at the same time | Else the file could name an earlier mark as the last one. It costs a wait of up to about a second for that sidecar and those behind it, and longer with very many marks. The mark shows at once all the same |
| The wait follows the time of a save | A fixed time and fewer saves while many marks wait | A save of 2,000 marks took 69 ms, so one of 100,000 takes two to three seconds, and a fixed two seconds would end before it. Fewer saves would make every mark wait longer. The keys don't wait for either: a mark shows at once |
| In that estimate, the next save is at most the last one plus a millisecond for each 20 marks | Only the time for each mark of the last save | A save with one mark takes 19 ms, nearly all of it for the file itself. Taken for each mark, 100 marks would seem to need two seconds and would rest for the full five |
| More than 1,000 waiting photos stay one command when a save starts | A new command with each save | The line takes 100,000 photos, and the same large selection marked several times would soon be refused. Such a selection can wait up to ten seconds while a key is held |
| Only marks that are saved are left out of the offer, and marks that can share a sidecar stay together until all of them are | Leaving out everything that needs no write | The other answers belong to "Save them now", as today |
| The offer waits for that look for five seconds at most. Then all are offered, and the text is put right when the drive answers | Waiting as long as the drive takes | A sleeping drive must not hide the offer |
| A file written at closing has no such word and is offered at once | Looking first always | This part stays as it was reviewed |
| A name without a capital letter, such as `.json.backup`, isn't removed | Removing every name of that form | A person can have chosen it. One of 64 leftovers stays because of that |
| The file's version stays 1 | 2 | No version with this file was released, and a reader that doesn't know the word ignores it |

## What one save costs

Measured on the Linux machine at `128ef2e6` by `whatOneSaveCosts`:

| Marks | On the interface thread | A save, elsewhere |
| --- | --- | --- |
| 1 | 0.07 ms | 19 ms |
| 100 | 0.04 ms | 23 ms |
| 2,000 | 0.65 ms | 69 ms |

The next plain run also prints it for 50,000. 100 quick marks cost no save on a fast drive. On a drive that takes a tenth of a second for each, the file was written or removed 5 times.

## Files

`src/app/culling_controller.*`, `src/app/kept_marks.*`, `tests/marks_waiting_tests.cpp`, `cmake/MarksWaitingTests.cmake`, `CMakeLists.txt` (one line), `tests/path_writes_tests.cpp` (one more place in the settings folder that removes a file), `docs/SUPPORTED-CAPABILITIES.md` (one sentence), `docs/RELEASING.md` (the word in the file), this handoff. No shared header, no text, no translation.

## Tests and fail-before

`marks_waiting` runs the controller with the real service, journal and decoder, in folders of a `QTemporaryDir`. It starts itself as a second copy of the app, which ends at a chosen moment or is ended through its own process object.

The fault patch runs one test with one fault each. All of `marks_waiting_fault_1` to `_23` must be red, each by a comparison and not by the limit of 300 s. `marks_waiting_control` must be green: it is red if the program wasn't built.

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
| 11 | the same for a mark of an earlier run | `theFileKnowsThatAnEarlierMarkEnded`, both rows |
| 12 | the limit for that wait | `aFileThatHangsHoldsNothingUp` |
| 13 | the rest between two saves while a key is held | `aHeldKeyNeedsAFew` |
| 14 | the limit for the look | `aSlowDriveHidesNoOffer` |
| 15 | taking out what is saved | `whatIsSavedLeavesTheFile` |
| 16 | the word in the file | `theFileSaysThatMarksWereWaiting` |
| 17 | starting the timer again for a new mark | `aNewMarkIsWrittenDownInTime` |
| 18 | each mark waits for the save that has it | `eachMarkWaitsForItsOwnSave`, all rows |
| 19 | a later key starts a new command | the same, both rows with the same photo |
| 20 | the other half for a mark of an earlier run | `theFileKnowsThatAnEarlierMarkEnded`, the row with the RAW file |
| 21 | the wait follows the time of a save | `theFileHasTheLastMark`, the row with a file that takes long |
| 22 | the wait starts again after a good save | `eachMarkWaitsForItsOwnSave`, the row with a file that takes long |
| 23 | the rest follows the next save | `aLargeSaveDoesntHoldTheNextMarkUp` |

Without a fault of its own: `whatOneSaveCosts`, which measures. Without a test of its own: the limit of ten seconds, and the 1,000 photos that stay one command.

The plain run has `marks_waiting`, `kept_marks`, `kept_marks_ui`, `culling_controller`, `culling_ui`, `culling_large_ui`, `culling_pairs_ui`, `culling_question_ui`, `mark_filter`, `mark_filter_ui`, `restart_report`, `restart_report_ui`, `path_writes`, `sidecar_write`, `window_slots` and `batch27_join`. All must be green. No assertion of an earlier test was changed.

`aQuickDriveNeedsNoFile` says "this machine can't tell" if a mark took longer than 0.9 s in each of five rounds. That is the machine, not the app.

## Unverified

- Compiling the code after the review and every test of it, until the runs are read. Windows entirely; the plan for it is ready.
- A selection of tens of thousands of photos on a slow drive, until the row for 50,000 is read. The copy on the interface thread grows with their number.

## Known gaps

- Programs of others: as in `MARKS-AT-FORCED-EXIT-HANDOFF.md`.

`ui-design-skills`: no control, text or layout changes, so none was needed.
