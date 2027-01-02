# B2-SLIM-B3 (b1) review, third round: Cancel while counting, and closing during a check

**Verdict: APPROVED**

| | |
| --- | --- |
| PR, branch | 128, `claude/b2-slim-b3-flows`, head `23853b44` |
| Reviewed | In `git diff 49897d5d d3d8c89a`, the two fixes that aren't mechanical (points 3 and 6 of `B2-SLIM-B3-FLOWS-REVIEW-R2.md`): `copy_move_service.cpp:2042-2046`, and in `TransferFlow.qml` `stillChecking`, `offerAgain`, `stopAndClose`, `onActiveChanged`, `onTransferPlanReady` and `onBatchFinished`, with their tests |
| Not reviewed | The rest of the PR, which the second round covers, and PR 125, which the branch contains. PR 125's head `9d4f6212` has a test that can't pass; see "9d4f6212" in `B2-SLIM-B3-REVIEW-R4.md` |
| How | By reading only. Nothing was built or run |

## What was asked

| Question | Answer |
| --- | --- |
| Can a transfer run that the person cancelled? | No. `cancelled` is set back only when a batch starts, on the thread of the UI, and the new check reads it on that thread too. So a Cancel pressed before the check counts, and the batch ends without being offered. If the record could be made, the batch stops before its first item |
| Can a message get lost? | No message about something that was changed. See notes 1 and 2 for two cases where nothing is said |
| Can a cut be spent or kept wrongly? | No. It is marked again only when nothing was transferred and nothing was reported, and only when nothing newer was cut or copied. A folder that was moved in part always reports "Incomplete", so its cut is spent |
| Can the window become impossible to close? | No. "Close anyway" is there while only a check is waited for, also when the drive doesn't answer, and 5 seconds after "Stop and close" |

When a paste starts behind the question, the question becomes the one about a copy or move, and the window stays open afterwards. When the paste has to ask first, the question goes and the dialog opens. After "Stop and close", no paste starts while the window is stopping.

The rare case of the second round (the trash fails after "Stop and close", and the paste then runs with its Cancel on screen) was accepted by the lead.

## Notes, not blocking

1. **"Stop and close" also drops a paste that is still being checked.** If the window then stays, because the trash failed, nothing says that the paste didn't run. Nothing was changed, and what was cut or copied is still there to paste.
2. **"Already in this folder" can go with the window,** when a check that the window waited for ends that way. There was nothing to do.
3. **A paste that is being checked while nothing else runs doesn't hold the window.** The handoff says so.

## Tests

By reading, `cancelWhileCountingIsAnAnswerToo` (3 rows), `closingWaitsForAPasteThatIsBeingChecked` (2 rows) and `stopAndCloseLeavesAnOpenDialogAlone` can each fail, and each should pass on this code. They have no fixed sleep and use only folders that they made.

## Unverified

The compiler, all tests, Windows, and the prepared faults of the handoff.
