# Review: marks that wait are written down after a moment (MARKS-AT-FORCED-EXIT, second part)

- **Pull request:** 206, `claude/marks-waiting`
- **Reviewed:** `git diff d7e6949156dfcaaf54f82d639bb47c9680eb2235 da0d1db6ac42675564ec4ec9662917ce4bf0883f`. It was read at `128ef2e6`; `da0d1db6` changes one line of a test and no program code. That line now looks for the word with its quotation marks, because the temporary folder's name has the word too. It is right, and the test can still fail for its reason (fault 16). The branch doesn't have `5d9762aa` of `lead/integrate-27` yet. A trial merge has no conflict, and neither has one with `claude/marks-portions`.
- **How:** by reading, with a fresh context. Nothing was built or run for this review. The Linux run of `128ef2e6` built the program code, and its log was read.
- **Verdict:** CHANGES REQUIRED

## Blocking

1. `src/app/culling_controller.cpp:996`, `hold()`: when the timer for the file is started. A change of one line, and a test with its fault. The lead has the details.

## Not blocking

1. `fileBeforeWriting()` and `handOver()`: a mark should wait for the file to have that mark, and not for a goal that moves with later keys. Best done in the same round. The lead has the details.
2. `whatOneSaveCosts` stops at 2,000 marks, and the line takes 100,000. After a command for more than 1,000 photos, each further key asks for a save of the whole file while that line is open. Measure 50,000 too, with the time on the interface thread.
3. `tests/marks_waiting_tests.cpp`, `Rig`: the hook counts `began` before it calls `atWrite`. `theFileHasTheLastMark` waits for the count and then reads what `atWrite` has set, so it can read the one before. Count after the call.
4. `git diff` against the newer base shows changes in `app/startup_intent.cpp`, `tests/own_plugins_tests.cpp` and `tests/recovery_ux_ui_tests.cpp`. They belong to the base, not to this packet.

## Looked at without a finding

- The interface thread only copies the lines. `SeenFiles::find()` may be called on any thread, so sorting and encoding may run on the file's thread.
- One save at a time, also with the saves at the end of the app, which still wait for at most three seconds together.
- A file without the new word is read and offered as before. The word is an addition, as `docs/RELEASING.md` asks.
- Each window has its own file and lock. What is removed at a start has a name that `QSaveFile` makes, and its lock is free.
- Marks that can share a sidecar stay together until all of them are saved.
- A look at the sidecars that takes long doesn't hide the offer, and an old answer doesn't replace a newer one.
- Every wait in the tests has a deadline of 30 s. The two fixed waits are the time between keys and are marked. The second copy is ended through its own process object.
- Each of the 16 faults changes the line that its test is about.
- Files outside the grant: none.

## Runs that were read

Linux, `128ef2e6`, 16 programs: 13 green. `marks_waiting` was red only in `theFileSaysThatMarksWereWaiting`, which `da0d1db6` repairs. `mark_filter_ui` (`aSidecarThatGoesTakesItsRejectionAlong`) and `culling_question_ui` (`theQuestionInALargeFolder`) were red in the same tests in the run of the base at `5952c9a4`. A hundred marks on a slow drive needed 5 saves. 2,000 marks cost 0.65 ms on the interface thread and 69 ms elsewhere.

## Unverified

The log of the fault run of `da0d1db6` was still empty when this was written, so none of its rows is confirmed here. Windows entirely. These must be read on the fixed head, on both systems:

- **Green:** `marks_waiting`, `kept_marks`, `kept_marks_ui`, `culling_controller`, `culling_ui`, `culling_large_ui`, `culling_pairs_ui`, `mark_filter`, `restart_report`, `restart_report_ui`, `path_writes`, `sidecar_write`, `window_slots`, `batch27_join`, and `marks_waiting_control` in the fault run.
- **Green, or red only in the test named above as on the base:** `mark_filter_ui`, `culling_question_ui`.
- **Red, by a comparison and not by the time limit:** `marks_waiting_fault_1` to `marks_waiting_fault_16`, and one for the new test.
- `aQuickDriveNeedsNoFile` with "this machine can't tell" proves nothing, in the plain run and as fault 1.
