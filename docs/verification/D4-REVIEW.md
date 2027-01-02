# D4 review: photos in each monitor's own colours

| | |
| --- | --- |
| Pull request | 203, base `lead/integrate-27` |
| Base | `5952c9a4` |
| Reviewed | `d9694ef5` (code `c686f77e`) |
| Verdict | **CHANGES REQUIRED**: three points, all in the tests. Nothing blocking was found in the app's code |
| How | By reading, and by working out the colours in a small script. Nothing was built or run. There was no compile log for this head yet, so the verdict needs one |

## Blocking

1. **A test of another packet is gone.** `theRealDisplaySystemAllowsAReferenceWindow` was removed from `tests/capability_tests.cpp` in `daa98a60`, together with the old search for profiles. It was the only test of `CapabilityService::currentWindowFacts()` (several windows, whether windows can be placed, a container). That function is unchanged and in use, and the handoff doesn't mention the removal. Put the test back.

2. **`aPhotoMatchesTheReference` will very likely be red for "a plain gamma of 2.2" and "Adobe RGB".** `output_colour_tests.cpp` allows 3 of 255 for the random colours. Qt 6.8.3 turns linear light into a display's values with a table of 4080 even steps, also for 16-bit input. Light below half a step becomes 0, where the reference with a gamma of 2.2 says 4. Example: sRGB (19, 0, 0) on the P3 display with 2.2 should have blue 4 and gets 0. Worked out with Qt's steps, 40 to 65 of the 60,000 pixels are off by 4, for every seed tried. Greys and the chosen colours stay within 1, and "Display P3" within 1.
   Nobody can see this: one channel, next to black. Either allow 5 for the random colours (4, and one for how a card reads between places) and say why, or make the table without Qt's steps. Keep 2 for the patch, the greys and the chosen colours. The handoff's "Now it is about 1" needs the same correction.

3. **The row "almost sRGB" doesn't test what it names, and fault b can't turn it red.** Qt takes primaries that differ by less than 1/2048 for those of sRGB when it reads the profile. Those of the row differ by at most 0.00031. So the profile *is* sRGB for Qt, and `makeAtlas` returns at its second line, before the comparison with 1 of 255 and before the fault. The comparison has no test. Use a profile that Qt doesn't recognise, for example the primaries of sRGB with the sRGB curve as a table of 256 values.

## Not blocking

- **"Most normal monitors cost nothing" isn't so** (handoff, decision 5). Primaries that are off by 0.0001 already give steps of 2 of 255 near the edge of the colour range, and most monitors' profiles have a plain gamma of 2.2. They get a table. That is right for the picture and costs two texture reads for each pixel, so only the sentence is wrong.
- **First frame.** A window that opens on a monitor that hasn't been asked about keeps the table of the monitor it was made on, not sRGB, until the answer is there. This can only be a presentation or a panel, for some milliseconds. Correct the sentence under "Limits".
- **Every five seconds** each profile is read and hashed again, up to 4 MiB for each monitor, on the thread of its own and only while a window can be seen. Comparing path, size and time first would save that. For later.
- **When Windows gives no answer for a moment,** the photo loses its table and goes to sRGB, then back. `QueryDisplayConfig` is documented to refuse a program that can't reach the current desktop. So this may happen behind a lock screen or a question of Windows, and a sleeping display is no longer among the active ones. Keeping the last answer while the display is still there would be calmer. Not checked on a real PC.
- After HDR or automatic colour management is switched on, colours can be converted twice for up to five seconds. Acceptable; the runbook should say so in check 5, as check 4 does.
- `docs/contracts/CAPABILITY.md` also says that `ui/MonitorSettings.qml` keeps showing `outputColorStatus`. That line is gone now. Add it to open question 2.

## The known limit for monitors with fewer colours than sRGB

Worked out for 150,000 random colours and 150,000 colours as photos have them, as the difference a person sees (ΔE 2000; below about 1 is invisible, 2 is visible side by side):

| Monitor, gamma 2.2 | Largest step | Largest ΔE | 99.9 % of photo colours below | With a table of 65 places |
| --- | --- | --- | --- | --- |
| Close to sRGB | 12 to 13 of 255 | 2.5 | 1.6 | 1.7 |
| Simple laptop (45 % NTSC) | 24 of 255 | 1.9 | 1.4 | 1.3 |
| Display P3, where nothing is cut off | 4 of 255 | 3.0 | 1.9 | 2.0 |

The large steps are in the darkest channel of a very saturated colour, where a step of 20 is hardly any light. What is left is the rounding to 8 bits, which a monitor with more colours has as well. A larger table, even steps, or clipping after the table don't make it better for the eye. Without any table the mean difference on the laptop is 2.9. **A photographer won't see the limit. Leave it.**

## Checked and found right

- **The table:** the places and the root in the shader match, the two reads stay inside their tile at every edge, white and black are exact places, and blue's last tile is clamped. Transparent pixels are divided by their alpha before the table and multiplied after it. The backdrop is added later. Scaling comes first in every mode, and the smaller levels never see the table.
- **Without a profile** the shader's branch isn't taken, and nothing else in the drawing changed.
- **No second conversion:** both of Windows' flags count (HDR, and wide colour or automatic colour management), for each monitor by its own name. No answer means no conversion.
- **Nothing waits:** questions, reading, hashing and the table are on one thread. The render thread only takes a finished image while the interface thread is held, as before. A question that never ends leaves the old table in place, and closing the app waits 200 ms at most.
- **Between monitors:** the 150 ms start again with each move, and coming back cancels them. Names are asked again when a monitor comes or goes.
- **A lost graphics card:** the table is an image in normal memory that each new renderer uploads. Eight are kept, by content.
- **Every window with a photo** uses `ImageCanvas`, and each canvas follows the window it is in.
- **Windows-only lines:** read against the Windows SDK 10.0.26100 and the headers of Qt 6.8.3; no compile error found. The device context is released on every path, the profile's path isn't limited to 260 characters, and network drives are left out.
- **The sentences** are short and true, are the same in both places, and are plain text labels that a screen reader reads.
- The other faults are aimed at the right lines. No fixed sleeps and no deadline under 10 s.

## Rows that must be right for the next verdict

**On the reviewed head `d9694ef5`, in the runs that are waiting now:**

- Point 2 predicts red for `output_colour` and `d4_control_canvas`, only in `aPhotoMatchesTheReference`, rows "a plain gamma of 2.2" and "Adobe RGB", with 4 as the number. If they are green, point 2 falls, apart from the sentence in the handoff. Any other red row is new.
- `d4_fault_a` and `d4_fault_f1` run that same test. On this head they count only if they fail earlier: `a` in the check of the greys or the patch, `f1` while waiting for the table.
- Point 3 predicts green for `d4_fault_b`, which is wrong for a fault. If it is red in its own check, point 3 falls.
- Point 1 stays either way.

**On the corrected head:**

- Linux, plain: the app and every program that compiles the canvas build. Green: `output_colour`, `output_colour_app`, `output_colour_displays`, `capability`, `capability_ui`, `monitor_output`, `monitor_customization`, `monitor_customization_ui`, `render_reuse`, `render_reuse_app`, `reference_pin`, `reference_pin_native`, `compare_panes`, `compare_panes_ui`, `view_quality`, `view_quality_ui`, `photo_canvas`, `viewport`, `translation_coverage_ui`, `resource_ledger`.
- Linux, faults: green are `d4_control_canvas`, `_app`, `_displays`, `_capability`, `_output`. Red are `d4_fault_a`, `b`, `c`, `d`, `e`, `f1`, `f2`, `f3`, `g`, `h1`, `h2`, `i`, `j`, `k`, `l`, `m`, `n`, `o`, `p`, `s`, each in the check it names.
- Windows: the same plain rows, with the app built. `output_colour_app`, `render_reuse_app`, `reference_pin_native`, `compare_panes_ui`, `d4_control_app`, `d4_fault_f2`, `h2` and `s` on the desktop, and not skipped.

## Unverified

Everything that needs a build: compiling on both systems, every test result, and points 2 and 3 above, which were worked out from Qt's source and headers. Real monitors, real profiles, HDR and speed on a graphics card are for the runbook.
