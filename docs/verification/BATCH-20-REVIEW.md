# Batch 20: review of the join

**Verdict: APPROVED.** Nothing blocking. Five notes, none of which has to be settled before the gate.

| | |
|---|---|
| Head | `8d127dc3a4b9c9dab2b976e6b89823c780078125` (`lead/integrate-20`) |
| Base | `a38fd11a52b24b78d94f6531a0075d61f3372e5c` (batch 19, `lead/integrate-19`) |
| How | By reading. Nothing was built or run for this review. The reviewer wrote none of the packets. |

| PR | Packet head | Merge | Packet review |
|---|---|---|---|
| 131 | `a9751920` | `01e7ec9c` | approved at this head |
| 148 | `82f95f95` | `2871f95b` | approved at `e92f6e92`; the merge `c8a570d4` after it is reviewed here, and the last commit changes only the handoff |
| 154 | `db77cc32` | `6b9ce555` | approved at this head |
| 142 | `7ab75024` | `ce627251` | approved at this head |
| 143 | `3d4eeefe` | `0876db38` | approved at this head |
| 150 | `a6e158a4` | `699c35ac` | approved at this head |
| 151 | `635a33ae` | `8d127dc3` | approved at this head |

## 1. The merges

`git show --remerge-diff` of all seven shows two places resolved by hand, and both keep both sides: the includes of `src/worker/main.cpp` and two test includes in `CMakeLists.txt`. Every added and removed line of the batch was compared with the packets' own diffs by a script. No line is in the batch and in no packet. Three lines of 131 and 154 are missing because 148 itself rewrote them.

## 2. `c8a570d4`, the newer 131 inside 148

There was no conflict and no edit by hand. What was followed through the joined code:

- `releaseBackup()` finds the seal by its recorded place, so the grant line that 148 writes before the intents doesn't disturb it. It gives up its claim, and with it the open record, before it deletes. It now lists the folder for the other copies, through `preimages()`. 148 moved the inside of that function into `listFolder()`. It gives the same copies and still says when it couldn't see them all, and then the record stays.
- `releaseKeepsARecordWithAnotherCopy` came with the merge. With a history of zero, 148's `withRoom()` takes the record as surplus after the next operation began, and `mayRemove()` accepts it, because the second item has an outcome.
- Tests that damage a record by its line number (`restart_report_tests.cpp`, `operation_journal_service_tests.cpp`) do it only to operations that aren't sidecar writes, where the intent is still the second line. Tests that count appends (`sidecar_write_tests.cpp`) still count right, because header and grant are one append.
- `ratingsLeaveTheRestOfTheHistory` gives the same numbers with 148: the write that begins has its place in the count, and one byte too few removes exactly one rating.

## 3. What merges cleanly and could still be wrong

- **One worker, two duties.** `--sidecar-server` is a start mode of its own, and the picture modes refuse an argument that begins with `--`. It ends at the end of its input or at a request that makes no sense. The viewer's side has a deadline for each kind of request, a limit on message sizes and on failures in a row. The image reader's memory limits are set in the picture modes only. Only the decoder links the XMP engine, also without tests.
- **The journal.** A sidecar write goes: header and grant, intent, new content written and synced, seal, replace, outcome, end, and only then the release of an earlier copy. A crash between any two of them leaves a record that the next start can decide, or one copy too many. Moving a kept copy to the trash while a chain of writes still counts on it makes the next write keep its own copy, so nothing is lost. A record that another window uses gets its second turn, or stays in the list. When the journal is full, the window for kept files still works, because moving needs no new record.
- **Closing.** See note 1. Nobody waits for somebody who waits for them. Today no command starts a sidecar write or read, so the queue is empty and adds nothing to the time.
- **Dialogs.** The guard of 142 works only in a dialog that sets `working`, and that is the export dialog. `noteNewButtons()`, which 154 uses, is unchanged in meaning. 143 changes only what a button draws.
- **Settings.** `backdrop` is in the policy, and import refuses a value that isn't valid. "Reset viewing" and "reset all" remove it. After an import or a reset the file counts, not a choice that still waits.

## 4. The named lines, read again

`moveAllToTrash()` with both turns, `operation_journal.cpp`, `operation_journal_format.cpp`, `releaseBackup()`, `UiDialog.qml` and `UiButton.qml`: nothing blocking. Note 2 comes from here.

## 5. Tests and build files

- Each test, program, resource and CMake include is registered once. Result files and settings folders differ, also between `tabs_recovery` and `tabs_recovery_slow`, which use the same program.
- The list in `path_writes_tests.cpp` was checked with a copy of its scanner in Python: all 51 entries have the exact number of places, and no place is without an entry. The same script agrees with the base (48 entries).
- Each program that shows `Main.qml` gets `canvasBackdrop`, through `installViewerContext()` or by itself. `SidecarService` is in `glancelot_platform`, which every program with the viewer controller links.
- All strings of the QML files are in the catalog `glancelot_en_XA.ts`. The queue file has no key and no row twice.
- No fixed sleep without its reason, and no wait for a result that ends before 10 seconds. The two waits of 500 ms assert that nothing happens, and say so. Two tests in `kept_files_clear_tests.cpp` measure that something does not wait, with a limit: closing in the middle of a move takes less than 8 seconds (one is meant), and the call that starts a move returns within one second (note 4).
- This review said that it found nothing a compiler should refuse. That was wrong: `restart_report.cpp` line 700 didn't compile (see the last section). Each header that brings in `windows.h` for the worker defines `NOMINMAX` first.

## Notes, not blocking

1. **For the packet that brings the first command for ratings.** On closing, `SidecarService::finishQueue()` runs before the window's position is saved, because it is connected first. With a drive that hangs it can wait about 9 seconds (2 for reads, up to 7 for writes). Then come the position, and up to 10 seconds for the recovery session. At a sign-out the system may not wait that long. It would be better to save the position first. How long each system really waits is not verified.
2. **Wording in a rare case (154).** `trashOne()` reports "not moved to the trash" also when the operation's record can't be opened for writing, because the file is still there. When that happens to the first files of a folder, the others get "The trash didn't take the first files", although the trash was never asked. Nothing is moved or lost. The text could name the record instead.
3. **Pull request text.** It is true and understandable. It could add that the merge inside 148 is covered by this review, since the review of JOURNAL-SPEED ends before it.
4. `kept_files_clear_tests.cpp` line 571: the call only hands the files over, so one second is plenty. But it measures the clock, and a machine that is busy at that moment could make it red without a fault in the code. A higher limit, as in line 524, would prove the same.
5. `docs/handoff/JOURNAL-SPEED-HANDOFF.md` ends with an empty line too many.

## Not verified

- The joined head has not been compiled or run, on Linux or on Windows.
- Everything that only Windows does: sizes and times in a folder listing against the index, closing a record before it is read again, and the worker's binary input and output.
- The fault runs and the measurements of 148, which its handoff lists as still to come.
- The looks of 143, 150 and 154 on a real screen.

## The new head, `212ee3420b76587f1cc6d35a5c48bcae42b1a09f`: APPROVED

- Since `8d127dc3` there is the merge of `main` with batch 19 (`36bc17fa`), which changes no file, and one line in `tests/kept_files_clear_tests.cpp`. It settles note 4: the test now asks `busy()` right after `moveAllToTrash()` instead of the clock.
- The check is right and doesn't depend on the machine's speed: `running` goes up inside the call and goes down only in the watcher's `finished` slot, which needs this thread's event loop. It isn't a full proof that the call doesn't wait, because after a wait without an event loop `busy()` would still be true. The test that closes in the middle of a move covers that: its second file is held until after the call, and it expects that the third is never tried.

## The head after the compile error, `0fe98563d0edaf96ef84be3815f7e30f1ccff0dc`: right by reading, approval waits for a green Linux run

- One line changed since `212ee342`: `announcementShown()` passes `{false, {}}` to `lookNow()` instead of `{false, 0}`. 154 had made the second field a set, and this call was missed there, in the packet review and here. The empty set names no operation, as the 0 did before. So the last look is used again, except for what was in use then and what is new or has changed since. That is right here, because only the list of announced things was written, and it is read again in any case.
- All callers of `lookNow()` and `act()` fit the set now. The other types and functions that the batch changed (the journal's `Completed`, `Folder::Record`, `Entry`, `withRoom()`, `claim()`, `mayRemove()`, `replaceInPlace()`, `store()` of the metadata cache, the recovery session) were searched for callers that still have the old form. None was found, but only the compiler settles that.

## The head with both fixes, `0c6b0473380f854ede212379b6733dd4612ff359`: right by reading, approval waits for green runs

Reviewed: `git diff 0fe98563 0c6b0473`. It is `51c3bab7` (143, the faster contrast test) and `24c7d139` (154, kept files). Both branches start at `0fe98563`, they change different files, and neither merge has an edit by hand. Nothing blocks.

**Kept files in the batch.** `KEPT-FILES-CLEAR-REVIEW-B20.md` and `KEPT-FILES-CLEAR-REVIEW-SPEED.md` approve the change itself, on a base that had 131 and 148 already. Here only how it fits:

- **148.** `trashBackup()` has a log of its own, opened by `claim()` for a record that nobody runs. It closes that log after the entry, still with the operation's lock, and adds nothing afterwards, so 148's way to open a closed log again isn't used. What is known of the record is apart from 148's index and its last scan, and doesn't change them: the next look sees another size and reads what was added. A record that the history drops in between isn't found any more, and then `claim()` refuses as before.
- **131.** `releaseBackup()` calls `claim()` without an item, so it always reads the whole record. If it has the record while the files are moved, the file gets its second turn. If it was there in between, the record has grown, and all of it is read again. The sidecar service works on threads of its own, where nothing is known.
- The list of writing places (`path_writes_tests.cpp`) was checked again with the same script: 51 entries, all counts right.

**`tests/contrast_ui_tests.cpp`**, reviewed here for the first time:

- **Nothing is checked less.** All seven buttons and both dots are still looked at in each of the 80 palettes, with the same limit of 3:1, and the count of 80 is still checked. The pass now also asks for exactly one ring, for the keyboard focus and for the button's fill in each palette. All eight kinds of selected items are still looked at in three families, light and dark, and so is an item of each kind that isn't selected.
- **The dots** are read while the settings are closed. Their colour and the page's are plain bindings to the theme, so they follow. The test stops if one of the items is gone.
- **All buttons on one screen.** The delete confirmation is opened without its dimmed background for this pass, and `cleanup()` puts that back. The samples lie beside the dialog. If something covered a button, line and surroundings would have the same colour, and that is a miss, not a pass.
- **Misses** are collected and reported with the button, the palette, the ratio and the three colours. After a mark that isn't drawn within 10 seconds, the other palettes are looked at without waiting. That can add misses to a test that is red already, but it can't make one green.
- **It can fail for the right reason:** without the gap, the pixel inside the line is the fill, and the ratio falls below the limit. The broken copies in the handoff are aimed at that. Their output is still to come.
- Without the folder for evidence, `theDeleteConfirmationIsPictured` does nothing and passes. It only takes pictures. `QSKIP` would say so more clearly (not blocking).

**Compile errors:** none found for GCC or MSVC, in the program or in the tests. As the last section shows, only the runs settle that.

## The last head, `0cb74c7a43ed138be3e0a9cc39fa5ec76f5d29a5`: nothing blocks in the code, one run is still missing

Reviewed: `git diff 0c6b0473 0cb74c7a`, one commit in `ui/RestartReport.qml` and `tests/restart_report_ui_tests.cpp`. `KEPT-FILES-CLEAR-REVIEW-SIGHT.md` (at `f525441b`) reviews the change itself. In the batch it touches nothing that another packet changed: it stays inside the list of that window, and adds no text and no C++ outside the test.

The runs, read in their logs:

| Run | Result |
|---|---|
| Linux, `0c6b0473` | 51 of 52 programs green. Red: `restart_report_ui`, one row of `itFitsASmallWindowWithLargeText` (200 %, large targets and longer texts) |
| Windows, `0c6b0473` | 6 of 7 green, `contrast_ui` in 41 s. Red: the same row at the same check |
| Linux, `0cb74c7a` | `restart_report_ui` and `kept_files_clear_ui` green, so the row that was red passes with the fix |
| Windows, `0fe98563` | 49 of 52 green. The three red ones (`kept_files_clear`, `kept_files_clear_ui`, `contrast_ui`) are green at `0c6b0473` |

So the joined program compiles with GCC and MSVC, which the earlier sections left open.

**Still missing:** the review of the last commit says that its verdict needs a second run, with the fix taken out, that is red in `aButtonComesIntoSightWithTheFocus` and in the row "a button" of `aResultLeavesTheFocusInSight`. That run has no output yet. The `fresh-review` status waits for it.

**Not verified:** the last commit on Windows, which the full gate covers, and the other runs with broken copies that the handoffs still list as open.

## The head to be merged, `1a5af462bb469ce872560462f4ab422398e15191`: APPROVED

- It is `0cb74c7a` and a merge of `main` (`bc77769a`), without a conflict or an edit by hand. Only `docs/` and `AGENTS.md` differ from `0cb74c7a`, so what was read and run there counts here.
- The missing run is settled. `KEPT-FILES-CLEAR-REVIEW-SIGHT.md` (`5605a1d4`) approves `0cb74c7a` after the runs. The older row of `itFitsASmallWindowWithLargeText` was red before the fix and is green with it, on Linux and on Windows. U26 is red in the row "a button" of `aResultLeavesTheFocusInSight`, as it should be.
- **One new test doesn't prove what it names:** `aButtonComesIntoSightWithTheFocus` stays green when the step that it is meant for is taken out (U25). That doesn't block: the program is right by reading and no file is at risk. The test is to be repaired in pull request 172.
- Windows at `0cb74c7a`: `restart_report` and `restart_report_ui` are green, with the new tests. The other programs ran at `0c6b0473` or earlier, see above. The full gate runs everything on this head.

## The smaller decoder, `93df14d05667754c60a33841c2916baa59aa917e`

One commit on `1a5af462`, for the one red test of GitHub's Linux run, `theDecoderStaysSmall`. Since C1B the decoder links `asset_group.cpp`, and two functions tied that file to the services. Read: `git diff 1a5af462 93df14d0`.

- **Moved, not changed.** A script compared `compareToSnapshot()`, `isWindowsReservedStem()` and `MutationService::isValidFileName()` with their old text: identical. Each is defined once in `src`, and none is left in its old file.
- **Nothing else ties the decoder to a service.** Outside itself, `asset_group.cpp` now calls only `readTarget()` (`file_operations.cpp`), `isRawExtension()` (`raw_preview.cpp`), `isValidFileName()` (the new file) and inline helpers. `sidecar_server.hpp` calls only `asset_group.cpp`, `xmp_engine.cpp`, its own protocol header and inline helpers. None of these files uses a service, the journal or the performance trace. The text that the test looks for is only in `perf_trace.cpp`.
- **Build.** Both new files are in `glancelot_platform`, the library that had the functions before, and no target compiles the old files from a list of its own. `asset_group.cpp` uses nothing that only `copy_safety.hpp` brought in, so I expect MSVC to take it. A build has to confirm that.
- The test itself is unchanged; only its comment is new.

**Right by reading, nothing blocking.** The targeted run on this commit had no output yet when this was written, so `theDecoderStaysSmall` still has to be seen green. No status on this commit: `fresh-review` goes on the head that merges it into the batch.

## The merged head, `aaa371637b0e3904141e9b58246c4e07f2d649b2`

The merge of `93df14d0` into `1a5af462`, and nothing else: its tree is the same as the tree of `93df14d0`, so the section above holds for it.

- The targeted Linux run on `93df14d0` passed, 9 of 9. `diagnostics`, the test program with `theDecoderStaysSmall`, is one of them, and so are `mutation`, `copy_move`, `copy_safety`, `asset_group` and `sidecar_write`.
- GitHub's run at `1a5af462` (53177755735) was red only for `theDecoderStaysSmall`: Linux 126 of 127, Windows 128 of 129.
- This head has not been built on Windows yet. The full gate does that.

**APPROVED.** `fresh-review` is posted on this head.
