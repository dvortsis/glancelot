# Review, round 2: marks that wait are written down after a moment (MARKS-AT-FORCED-EXIT, second part)

- **Pull request:** 206, `claude/marks-waiting`
- **Reviewed:** only the fixes after `da0d1db6`: `git diff 6a95282a 46908744` (mechanical) and `git diff 46908744 57eb2c50cb0a07301d16e020ae927a5c32166b44`. Round 1 is `MARKS-WAITING-REVIEW.md` on `claude/review-marks-waiting` (`7c3537d7`).
- **How:** by reading, with a fresh context. Nothing was built or run for this review.
- **Verdict:** CHANGES REQUIRED at `57eb2c50`. The fix is confirmed: APPROVED at `83e16388`, see the last section.

## Blocking

1. `src/app/culling_controller.cpp:1432`, `keepWaiting()`: the rest before a save that a sidecar waits for has no upper limit. The other rest has one (`kKeepMostMs`). A change of one line, and a test with its fault. The lead has the details. The fix is mechanical.

## Not blocking

1. `aLargeSaveDoesntHoldTheNextMarkUp` has one try for its limit of 3.5 s. `aNewMarkIsWrittenDownInTime` has three, for a slow machine. Give this one the same.
2. `theFileKnowsThatAnEarlierMarkEnded` doesn't check any more that the file goes at the end. That is right for the new row with the RAW file, but the row with the same photo should still check it. The handoff says that no assertion of an earlier test was changed.
3. The handoff still has the older numbers for the cost of a save. This is known and comes with the next push.

## Round 1

- Blocking point 1, `hold()`: done. A timer that is set for later is started again, and one that is due within a second isn't, so quick keys can't push it back.
- Points 1 to 3: done. Each command knows its last mark, the cost is measured for 50,000 marks too, and the hook counts after its call.

## Looked at without a finding

- The line stays in the order of the keys: what the file doesn't have yet stops the line at its front, and nothing passes it.
- Whoever waits for the file always has a timer. It starts again only after a good save, and for ten seconds at most when the front of the line doesn't move. A refused save and the end of the app let everything go on.
- A later key after the beginning of a save is a new command. With more than 1,000 waiting photos it stays one, so the line can't fill up with repetitions.
- No division by zero in the estimate of the next save, and no overflow with 100,000 marks and the longest times.
- A key costs no walk through all waiting marks. That walk runs about once a second at most, and the copy once for each save.
- Each of the faults 17 to 23 changes the line that its test is about, and its test can be red by a comparison.
- No fixed sleep without its reason, and no deadline under 10 s. Files outside the grant: none.

## Runs that were read

- Linux, `6167303b`: 16 of 16 programs green.
- Linux, `57eb2c50`: built. 15 of 16 green, `marks_waiting` among them. `culling_question_ui` was red in `theQuestionInALargeFolder`, by its limit of 120 s while it read the folder. That test gives no marks, and the same test was red in runs of the base (`5952c9a4`) and of batch 26 (`536ea72e`).
- Linux, `57eb2c50` with faults: `marks_waiting_fault_1` to `_23` red, each by a comparison in the function and the rows that the handoff names, and `marks_waiting_control` green.

## Unverified

There was no run on Windows. These must be read on the fixed head, on both systems:

- **Green:** `marks_waiting`, `kept_marks`, `kept_marks_ui`, `culling_controller`, `culling_ui`, `culling_large_ui`, `culling_pairs_ui`, `mark_filter`, `mark_filter_ui`, `restart_report`, `restart_report_ui`, `path_writes`, `sidecar_write`, `window_slots`, `batch27_join`, and `marks_waiting_control` in the fault run.
- **Green, or red only in `theQuestionInALargeFolder` by its time limit, as on the base:** `culling_question_ui`.
- **Red, by a comparison and not by the limit of 300 s:** `marks_waiting_fault_1` to `marks_waiting_fault_23`, and one for the new test.
- `aQuickDriveNeedsNoFile` with "this machine can't tell" proves nothing, in the plain run and as fault 1.

## The fix, confirmed

- **Reviewed:** `git diff d53a8a3f 7d48e103`, by the same reviewer, because the fix is mechanical. `83e163885bf0b0319a39bb536212c37fcc7c2454` adds only the handoff to it. The merge `d53a8a3f` was not part of this; it changes none of this packet's program code or tests.
- **Verdict:** APPROVED at `83e163885bf0b0319a39bb536212c37fcc7c2454`, as soon as the rows below have been read. By reading; this head wasn't compiled yet.
- The blocking point is done. The rest before a save that a sidecar waits for is now five seconds at most, which leaves time within the ten seconds that the sidecar waits.
- The new row holds one save for 12.5 s, longer than any sidecar waits, and compares what the file had when the sidecar's write began. With fault 24 it is red for that reason.
- Points 1 and 2 that didn't block are done: three tries, and the row with the same photo checks again that the file goes. Point 3 is done in the handoff.

These rows count, on Linux (`marks-waiting-83e16388`, plain and with faults) and on Windows:

- **Green:** the programs named under "Unverified", and `marks_waiting_control`, which now runs the whole program with the patch and without a fault.
- **Green, or red only in `theQuestionInALargeFolder` by its time limit:** `culling_question_ui`.
- **Red, by a comparison and not by the limit of 300 s:** `marks_waiting_fault_1` to `marks_waiting_fault_24`. Fault 24 must be red in the row "a file that took very long once" and only there; fault 21 in both rows with a file that takes long.
- `marks_waiting` took 123 s on Linux before the new row, and its limit is 300 s. If it or the control ends by that limit on Windows, that says nothing about the program code, but it isn't green.
