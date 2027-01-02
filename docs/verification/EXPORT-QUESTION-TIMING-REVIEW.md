# EXPORT-QUESTION-TIMING review: PR 142

**Verdict: APPROVED** at `7ab75024b90366d97219cfc24af07616bfc49746` (round 2), from reading. Nothing has been compiled or run yet, so the targeted runs and the fail-before output are still needed.

## Round 2: the fix

- **Reviewed:** `git diff df45e2058bf4dfc51fb04d705016739454369d2c 7ab75024b90366d97219cfc24af07616bfc49746`, and the merge of `main` before it. Only the include lines in `CMakeLists.txt` were joined by hand, and all are kept.
- **How:** by reading, together with the Qt 6.8.3 source for how a dialog closes at Escape and how each system marks a repeated key. I built and ran nothing.

| Round 1 | Now |
| --- | --- |
| **B-1** a late Escape closes the result unseen | Fixed. The dialog's frame passes Escape to the guard before the dialog would close, whatever has the focus. This holds after an end, a failure and a cancel. At the question, Escape still keeps the file at once |
| Repeats of a held Escape | Fixed, also when the first repeat comes after the moment |
| **N-1** no handoff | Added. The actual output is still to follow |
| **N-2** conflict with `main` | Solved |

**Can anyone get stuck in a dialog? No.**

- The guard ignores a new press only during the first moment. After that, it ignores only what the system marks as a repeat. Any new press clears its memory, and so does closing the dialog. It never waits for a release.
- Only the export dialog has an `escapeAction`, on `main` and on the open branches I checked. So the change reaches no other dialog today.
- Once the export has ended, the close button in the title row works with the mouse at any time, and the other buttons do after the first moment.

**What if the release was never seen,** because the window was switched while Escape was down?

- **Windows:** Qt forgets the keys that are down when the app becomes inactive. The next press is a new one and works.
- **Linux with X11:** Qt keeps its repeat mark until it sees a release. So the next Escape can count as a repeat and be ignored **once**. Its release clears the mark, and the one after it works.

**Tests:** the new rows press Escape on the button or field that has the focus and on a control without a guard of its own. The held Escape is tested for the cancel, with an early and a late first repeat, and for the answer to the question. The keys now go through the same path as a keyboard's, shortcuts included. Each row can fail for the reason it names.

**For the batch's fresh reviewer.** These lines of `ui/UiDialog.qml` are more than mechanical:

- 87-91: when the memory of a stale key is set and cleared
- 98-102: the Escape shortcut sets it before it calls `escapeAction`
- 199: the frame passes every key that reaches it to the guard
- 207-217: the guard itself

**Note, not blocking:** R2-1. The single lost Escape on X11, above. Enter and Space on the buttons have had the same limit since `DIALOG-FRAME`.

## Round 1

**Verdict of round 1: CHANGES REQUIRED** at `4e9964bce01cb1cccbb98f235bcbd53268269932`. One blocking finding: a late Escape still closes the result unseen.

- **Reviewed:** `git diff d3abeefe07cc42a3851c252973946f5dd9123d32 4e9964bce01cb1cccbb98f235bcbd53268269932`, 8 files.
- **How:** by reading. I built and ran nothing. The packet's own test runs are still waiting, so there is no output to check.

## Blocking

**B-1. Escape isn't guarded when an export ends, fails or is cancelled.**

While an export runs, Escape is the key for "Cancel export" (`ui/ExportDialog.qml:204-205`). When it ends, `escapeAction` becomes null, so `closePolicy` turns into `CloseOnEscape` (`ui/UiDialog.qml:52`) and the next Escape closes the dialog. The new key guard only takes Return, Enter and Space (`ui/UiDialog.qml:207`).

What the user sees:

1. They answer Replace, change their mind and press Escape to cancel. The export finished a moment before.
2. The dialog closes at once. "Export finished" was never read.
3. They believe that the export was cancelled and the old file kept. It has been replaced.

After a failure, the same press hides the error. If Escape is held, its repeats can close the dialog over "Export cancelled. Nothing was written."

The row says that a key press meant for the button before has no effect, and that this also holds when an export ends, fails or is cancelled. The pull request guards Done against a late click for this very reason. "Escape is the safe answer at any time" (`tests/export_question_ui_tests.cpp:308`) is true for the question only, and the question is all that this test covers.

Proposal:

- Ignore Escape in the first moment after an end, a failure or a cancel, and ignore the repeats of a held Escape after it.
- Leave Escape as it is for the question, where it keeps the file.
- Keep taking the key while it is ignored. With `NoAutoClose` alone, nothing in the dialog handles it.
- Add Escape rows to `aPressWhenTheExportEndsDoesNothing` for "ends", "fails" and "cancelled", each with a held key. They fail on this head.

## Notes, not blocking

- **N-1. The handoff is missing.** The branch has no `docs/handoff/EXPORT-QUESTION-TIMING-HANDOFF.md`. It is needed before the merge, with the fail-before output of the new tests.
- **N-2. `CMakeLists.txt` conflicts with `main`** and with PR 143, in the list of includes. Keep every line.
- **N-3. After an ignored click, a second one can be ignored too** if it comes within the double-click time of the first, also just after the moment. That is the intended rule for a double-click. A third click counts from the first, so steady clicking gets through.

## What I checked

| Question | Result |
| --- | --- |
| Mouse and touch | The area in front of the buttons takes the press and keeps it until it is let go of, also when that is after the moment |
| Enter, Enter of the number pad, Space | The buttons and the path field pass their keys to the guard first. It takes the press, so a button never goes down, and the later release does nothing |
| A held key | The guard remembers the key and ignores its repeats after the moment. The next press of its own counts |
| Other keys | Tab, arrows and letters work during the moment |
| Screen readers and switch devices | A press action goes to the button that it names and doesn't pass the guard, so it is neither lost nor misdirected. One that sends a click or a key is guarded like any other, and the moment is shorter than the announcement |
| An intended press that is lost | Possible within the first half second, or the user's double-click time if longer, and without a sign. I accept that: the text has hardly been read by then, and the next press works |
| Focus | Unchanged: Keep the file, Done, Cancel, or the path field after an error. An ignored press doesn't move it |
| Time | A QML timer, so the wall clock doesn't matter. It starts when the work ends, and ignored presses don't restart it. It stops when the dialog closes |
| Another dialog with `working` | `TransferFlow.qml` has a property of that name on its root. No binding on a `UiDialog` there uses it, so nothing is shadowed, also on the three open branches that change the file |
| What else could be under the pointer | The result makes the dialog smaller and an error changes its height by a few pixels, so no other control comes up where "Cancel export" was |
| The tests | They would fail on the base for the reason they name. The moment is made 60 s long while a test presses, and each test checks that it was still running. No fixed sleeps; deadlines are 10 s |
| The two changed test files | They only wait for the moment to pass. Their own checks are as strong as before |
| Files | Inside the grant and the lead's addition of December 31, 2026. `pr_guard.py` reports no error |

I found no compile error by reading.

## Unverified

- Everything that needs a run: the new test, the two changed ones and `command_routing`, on Linux and Windows.
- A real touch screen, a real screen reader and a real switch device.
