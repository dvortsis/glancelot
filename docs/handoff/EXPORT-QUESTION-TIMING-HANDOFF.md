# EXPORT-QUESTION-TIMING handoff

Written for: the lead and the fresh-context reviewer. Implementer: a Claude Code (Opus) subagent. It did not review this packet.

| | |
| --- | --- |
| Branch / PR | `claude/export-question-timing`, PR 142 (draft) |
| Base | cut from `d3abeefe07cc42a3851c252973946f5dd9123d32`; `main` at `f4e12ffd` is merged in |
| Diff | `git diff origin/main...claude/export-question-timing` |
| Reviewed | `4e9964bc`, CHANGES REQUIRED (`docs/verification/EXPORT-QUESTION-TIMING-REVIEW.md` on `claude/review-export-contrast`) |
| State | Nothing has been compiled or run yet. The targeted Linux runs are waiting, see "Tests" |

## What the person notices

When an export ends, other buttons come up by themselves where "Cancel export" was. A press meant for "Cancel export" now does nothing for the first half second, or for this person's double-click time if that is longer. So it can't replace a file, close the result unseen, hide an error or start a second export. After that, everything works as usual.

## How it works

- `ui/UiDialog.qml` has a new property `working`. When it turns false, the first moment begins. No other dialog sets it.
- **Mouse and touch:** the area in front of the footer's buttons takes the press, as it does for the second half of a double-click.
- **Enter and Space:** the buttons and the path field pass their keys to one guard first.
- **Escape:** the dialog's frame passes it to the same guard, whatever has the focus. At the question, Escape isn't guarded: it keeps the file at once, and it ends the moment.
- **A held key:** a key that went down before the end or in the moment stays without effect until it is pressed anew, also if its first repeat comes after the moment.

## After the review

| Finding | Change | Test |
| --- | --- | --- |
| B-1: a late Escape closes the result unseen | Escape is guarded after an end, a failure and a cancel, with its repeats. At the question it stays free | `aPressWhenTheExportEndsDoesNothing`, rows with Escape, each held past the moment; `aHeldEscapeDoesOneThing` |
| N-1: no handoff | This document | |
| N-2: conflict with `main` | Merged. Only the include lines in `CMakeLists.txt` conflicted, and both are kept | |
| N-3: a second click can be ignored too | Not changed; it is the rule for a double-click | `theRestOfADoubleClickDoesNothing` |

## Tests

`export_question_ui` (new, one window; a scripted export that the test holds back, so no file is written):

- `aPressForTheButtonBeforeDoesNothing`, `whatIsHeldPastTheMomentDoesNothing`, `theRestOfADoubleClickDoesNothing`: the question.
- `aPressWhenTheExportEndsDoesNothing`: ends, fails and cancelled, with mouse, touch, Enter, Space and Escape.
- `aHeldEscapeDoesOneThing`: an Escape held from the cancel or from the answer.
- `escapeKeepsTheFileAtOnce`, `theMomentIsShortAndLeavesTheOtherKeysAlone`.

While a test presses inside the moment, the moment lasts 60 seconds, so a slow computer can't run past it.

Actual output, with the fail-before evidence: to follow from the runs.

| Broken copy | What is broken |
| --- | --- |
| `base` | both files as on `main` |
| `noquestion`, `onlyquestion` | no moment for the question; none for the end, a failure or a cancel |
| `nofield`, `nokeys`, `nopointer`, `nospace` | no guard for the path field, the buttons' keys, mouse and touch, Space |
| `noescapeguard`, `noframe` | Escape isn't guarded; it is guarded only on the buttons and the path field |
| `noheld`, `latestale`, `nostaleescape` | repeats count after the moment; the first repeat after the moment counts; the repeats of an Escape that answered the question count |
| `norest`, `noescape`, `short` | the second half of a double-click counts; the answer Escape doesn't end the moment; the moment is too short |

All are expected to fail.

## Grant check

`git diff --name-only origin/main...claude/export-question-timing`:

- In the grant: `CMakeLists.txt` (one line), `cmake/ExportQuestionTests.cmake`, `docs/WORK-QUEUE.yaml` (own row), `docs/handoff/EXPORT-QUESTION-TIMING-HANDOFF.md`, `tests/export_question_ui_tests.cpp`, `ui/ExportDialog.qml`, `ui/UiDialog.qml`.
- Added by the lead on December 31, 2026, for waits only: `tests/export_ui_tests.cpp`, `tests/dialog_frame_ui_tests.cpp`. They pressed a button right after an export ended, and now wait for the moment to pass. Their checks are unchanged.

## Decisions taken

| Decision | Alternatives |
| --- | --- |
| A timer that starts when the work ends | Time stamps of the events, as for the double-click: key events carry none in QML, and a stamp says nothing about a single late press |
| Half a second, or the person's double-click time | A longer time feels like a lag; a shorter one misses a click that was on its way |
| The buttons stay enabled and look the same | Disabled buttons flash, and lose the focus |
| An ignored press doesn't start the time again | Steady clicking would never get through |
| The guard is in the dialog's frame, and a dialog turns it on | A guard in the export dialog only |
| After `escapeAction`, the repeats of that Escape don't close the dialog either. This holds for every dialog that has an `escapeAction` | Only for the export dialog: one held key would then do two things in the others |

## Unverified

- Everything that needs a run, on Linux and Windows.
- A real touch screen, a real screen reader and a real switch device. By reading, a screen reader's press action goes to the button it names and isn't held back.

## Open questions for the lead

None.
