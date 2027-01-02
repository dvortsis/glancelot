# D4 review: remote desktop session, and the test of the app's own windows

| | |
| --- | --- |
| Pull request | 203, base `lead/integrate-27` |
| Earlier reviews | `D4-REVIEW.md` and `D4-REVIEW-R2.md` on `claude/review-d4`, `TESTS-JAN2-REVIEW.md` on `claude/review-tests-jan2` |
| Reviewed | `6acf690b..8cee33cc` |
| Verdict | **APPROVED**, once the rows below are as they should be |
| How | By reading. Nothing was built or run for it. `55377d66` has compiled on Linux (`d4-55377d66-plain`). The two changed lines of the test in `8cee33cc`, and the line for Windows, haven't been compiled yet |

Nothing blocking was found.

## Does the profile come back after the session?

Yes, in each of the three ways. All of them end in `refresh()`, which asks about every display that is there.

| Way | What happens |
| --- | --- |
| The screens change | `screenAdded` and `screenRemoved` ask at once. A display with a new name is unknown, so its window asks about it itself. One that keeps its name is asked again |
| The app becomes active | It asks at once |
| Neither | The timer that is already running asks every five seconds while a window can be seen. It never stops once the first display is known |

"No profile" is an answer, so it replaces the local monitor's table when the session begins. It is also replaced itself: after the session, the real answer differs, and the table comes back from the kept ones. If Windows is silent at the first look after the return, sRGB stays until the next look that gets an answer. So five seconds is the usual case and not a limit.

**Windows isn't asked more often.** There is no new timer and no new trigger. During the session a look is one cheap call, and the questions about displays and profiles are left out.

## The sentence

- **After the session** it is right: it names the profile again.
- **During the session** its second half is right, and that is what matters: photos are shown in sRGB. The first half, "This monitor has no colour profile", isn't known. The person's own monitor may well have one. See point 1 below.

## The line for Windows

`GetSystemMetrics` and `SM_REMOTESESSION` come from `windows.h`, which is included, and the library is linked already. The types fit: a yes or no, and a function without arguments that gives a `MonitorAnswer`. `askSystem` and `answerIn` are declared before they are used, and `ask` is still one function with one form, so the pointer to it stays clear. Calling it on the thread that asks is allowed.

## The tests

**`aRemoteSessionShowsSrgb`** can fail for its reason. In the session the made-up system says nothing, so without the rule the old answer stays and the first wait is red (fault `r`). It checks the pixels in both states, and that the same table comes back. It was green in `d4-55377d66-plain`. It doesn't play the three ways separately; `aNewProfileIsNoticed` covers the timer.

**`everyWindowWithAPhoto`**, fault by fault:

| Fault | Still seen? |
| --- | --- |
| `f2` | Yes, at the first wait for a picture. Nothing before it has changed |
| `h2` | Yes, at the wait for the photo without conversion. The three pictures are at least 8 of 255 apart and the comparison allows 2 |
| `f3` | Yes. It is a test in `monitor_output`, which this change doesn't touch |
| `s` | Yes, and now for its own reason. Opening the photo again takes `imageReady` back at once, in the same step that changes the colours. So the new wait can't end before the photo has been read, and its decode is counted by then. Without the fault the wait is over at once |

**The presentation** can work now. The test registers the window as `app/main.cpp` and three other tests do. The photo is one colour and covers the middle of the screen, and nothing of the presentation lies over it at the start.

**The panes of a comparison** can work too. The photos are chosen and compared in the way of `compare_panes_ui`, a pinned reference window doesn't stand in the way, and both photos have one colour each. Allowing 1 of 255 in the count of matching panes is right, because a pane may hold a smaller copy. The second photo is far outside of that.

This is by reading. Neither part has ever run.

## Not blocking

1. **Let the sentence say what is known.** The one for "the system doesn't say" fits a remote session exactly: "The system doesn't tell Glancelot this monitor's colour profile, so photos are shown in sRGB." A state of its own, which counts as an answer and has that sentence, would do it without a new text to translate. Check 7 of the runbook and the handoff then change too.
2. **The branch lacks the later commits of `lead/integrate-27`.** In `d4-55377d66-plain`, six programs besides `output_colour_app` are red: `sidecar_default_ui`, `culling_question_ui`, `mark_filter_ui`, `cloud_files_ui`, `incomplete_photo_ui`, `display_names_ui`. The same six were red in `b27-5952c9a4-all`, five of them at the same line and `cloud_files_ui` in the same test, and the corrections came after `8771bf9d`, which is the last that this branch has. So they aren't of this packet. They have to be green once the base is merged in. `culling_question_ui` also needs MARKS-PORTIONS.
3. When that is merged, `tests/canvas_stage.hpp` should include `desktop_session.hpp` and drop its own `hasDesktop()`, as the earlier review says. A program with both headers doesn't compile.

## Rows that must be right for this verdict

| Run | Has to show |
| --- | --- |
| Linux, `d4-8cee33cc-app-faults` | It compiles. **Green: `output_colour_app`, `d4_control_app`, `d4_control_output`.** If a control is red, its faults prove nothing. Red: `d4_fault_f2` at the first picture, `d4_fault_h2` at the photo without conversion, `d4_fault_s` in the block "Another profile" at the new wait or at a count, `d4_fault_f3` in `testOutputProfileTransitionsAreBoundedAndLatestWins` |
| Linux, `d4-55377d66-fault-remote` | Green: `d4_control_canvas`. Red: `d4_fault_r` in `aRemoteSessionShowsSrgb` at the wait for "no profile", `d4_fault_q` in `noAnswerChangesNothing`. `q` may be red in the new test as well |
| Linux, `d4-55377d66-plain` | Done. It compiles, and `output_colour`, `output_colour_displays`, `render_reuse`, `render_reuse_app`, `compare_panes_ui` and `view_quality_ui` are green. `output_colour_app` is red where the presentation had no window, which `8cee33cc` corrects |
| Windows, of `8cee33cc` | The app compiles. Green: `output_colour`, `output_colour_displays`, the capability and monitor tests of `D4-REVIEW-R2.md`, all controls. Red: every fault, `r` included. On the desktop, and not skipped: `output_colour_app`, `d4_control_app`, `d4_fault_f2`, `h2`, `s` |

If these tests run from a session over Remote Desktop, nothing changes for them: they put their own displays in the place of the system's answer.

## Unverified

- That `SM_REMOTESESSION` changes for a program that is already running when its session goes to another computer and comes back. Microsoft's pages recommend the call and name RemoteFX as the exception, but don't say this. **Check 7 of the runbook is the only proof.** It should also be tried the other way round: start Glancelot in the remote session, then sign in at the PC.
- The presentation and the comparison in `everyWindowWithAPhoto`, and everything for Windows.
