# D4 review, second round: the fixes

| | |
| --- | --- |
| Pull request | 203, base `lead/integrate-27` |
| First review | [D4-REVIEW.md](D4-REVIEW.md), of `d9694ef5` |
| Reviewed | `07124aa7`, only the commits `c3d4dddb`, `10ec9832` and `07124aa7` |
| Verdict | **APPROVED**, once the rows below are as they should be |
| How | By reading. Nothing was built or run. There was no compile log for this head yet, so the verdict needs one |

## The three blocking points are answered

1. `theRealDisplaySystemAllowsAReferenceWindow` is back, word for word as it was.
2. `aPhotoMatchesTheReference` allows 5 for random colours and still 2 for the patch, the greys and the chosen colours. The comment says why. Fault a is still caught in the greys, and f1 while waiting for the table.
3. "almost sRGB" is now the curve of sRGB as a table of 256 places. Qt 6.8.3 doesn't take a table of that length for sRGB, and the test checks that first. Worked out with Qt's steps, every place of the table is within 1, so the comparison is reached and finds "sRGB". Fault b leaves a table there and the row goes red.

## The addition: no answer keeps the last one

Right in these cases:

- **No profile, a profile that was taken away, a file that can't be read:** these are answers (`NoProfile`, `Unusable`) and replace the last one.
- **A first answer that never comes:** "being read" isn't kept as an answer. "The system doesn't say" replaces it, with its sentence and without a table. A question that never returns leaves things as they were, as before.
- **A monitor that goes:** `refresh()` forgets every display that isn't there. An answer that is still on its way for it is dropped.
- **HDR switched on:** Windows' yes is an answer and takes the table away. If Windows is silent just then, the old table stays until the next look that gets an answer, so "up to five seconds" in the handoff and the runbook is the usual case and not a limit. The other way round is safe: after "Windows converts", silence means no conversion.

`noAnswerChangesNothing` can fail for its reason. Only one question is out at a time, so its second question proves that the first answer was taken in. With fault q the state is `Unsaid` at the first comparison. The last part fails if an answer outlives its display. No fixed sleep, no deadline under 10 s.

## Not blocking

1. **Another monitor under the same name keeps the colours of the one before, for as long as Windows is silent** (`src/render/monitor_colour.hpp`, `answered` and `refresh`). What is known hangs on the system's name, such as `\\.\DISPLAY1`. Qt 6.8.3 matches screens by that name alone as well, so a change of monitor under one name sends neither `screenAdded` nor `screenRemoved`, and nothing is forgotten.
   - With two ordinary monitors, Windows answers at the next look and all is well within five seconds, as before this change.
   - In a **remote desktop session** the silence lasts: Microsoft documents that `QueryDisplayConfig` always refuses there. If the remote display gets the name of the local one, and Qt doesn't see the moment in between, photos keep the local monitor's table for the whole session, and Settings names that profile. Before this change they went to sRGB. Whether Windows gives the same name there wasn't checked.
   - Small way out: in `windows_colour::ask`, a remote session (`GetSystemMetrics(SM_REMOTESESSION)`) gets an answer that counts, for example `NoProfile`. Or keep the monitor's handle or model with the answer and forget it when that changes. At least add a step to the runbook: connect from another computer while a photo is shown, and read the sentence in Capabilities.
   - The handoff's "It changes only with a new answer, or when the monitor goes" should say "when its name goes".
2. **While a session is disconnected,** Windows shows one stand-in display, and Qt keeps the old screens with handles that may no longer count. Then the name is empty, the answers are forgotten and the window goes to sRGB. After the return they are asked for again. If that first answer is silence, the photo is in sRGB until the next look. Nobody sees the first part; check 6 of the runbook covers an ordinary lock.

The documents match the code: the contract's rows for `colour.output.*` and `display.<id>.icc`, and the new line about silence.

## Rows that must be right for this verdict

Head `07124aa7`.

- **Linux, `d4-07124aa7-plain.log`:** the app and every program that compiles the canvas build. Green: `output_colour`, `output_colour_app`, `output_colour_displays`, `capability`, `capability_ui`, `monitor_output`, `monitor_customization`, `monitor_customization_ui`, `render_reuse`, `render_reuse_app`, `reference_pin`, `reference_pin_native`, `compare_panes`, `compare_panes_ui`, `view_quality`, `view_quality_ui`, `photo_canvas`, `viewport`, `translation_coverage_ui`, `resource_ledger`.
  In `output_colour`, look for `noAnswerChangesNothing`, all three rows of `aPhotoMatchesTheReference` and `withoutAProfileNothingChanges(almost sRGB)`; in `capability`, for `theRealDisplaySystemAllowsAReferenceWindow`.
- **Linux, `d4-07124aa7-faults.log`:** green are `d4_control_canvas`, `_app`, `_displays`, `_capability`, `_output`. Red are `d4_fault_a`, `b`, `c`, `d`, `e`, `f1`, `f2`, `f3`, `g`, `h1`, `h2`, `i`, `j`, `k`, `l`, `m`, `n`, `o`, `p`, `q`, `s`, each in the check it names:
  - `a` in the greys (the known colours) or the patch, not in the random colours;
  - `b` at the comparison of the state with "sRGB", not at the two checks of the profile before it;
  - `q` at the first comparison with `Matched` after the silence.
- **Windows, `win-d4`:** the same plain rows and faults, with the app built. `output_colour_app`, `render_reuse_app`, `reference_pin_native`, `compare_panes_ui`, `d4_control_app`, `d4_fault_f2`, `h2` and `s` on the desktop, and not skipped.

## Unverified

Compiling on both systems and every test result. What Windows answers behind a lock screen, with a sleeping display and in a remote session.
