# D4 handoff: photos in each monitor's own colours

| | |
| --- | --- |
| Branch | `claude/d4-monitor-colour`, draft PR 203 with base `lead/integrate-27` |
| Base | `545f5959778a1f0e730e7ce7c7091550af72494d` of `lead/integrate-27`; its later tips `5952c9a4` and `8771bf9d` are merged in without a conflict |
| Code | `dd058019a3f305e6cc677ef7c26d3c8f9a606772`; only documents follow |
| Status | Both reviews answered; the answer to a remote desktop session is new since then. The other faults have run on Linux (see the end). The state for a remote desktop session is newer than those runs. Queued for it: `output_colour`, `capability` and the faults q and r. The lead adds the results. A Windows plan is ready |

On Windows, a photo is shown in the colours of the monitor it is on, by that monitor's ICC profile: in the main window, a comparison, the reference window, panels in windows of their own and a presentation. Before, only the presentation tried to, and it mostly found no profile.

## How it works

- **One way for every window** (`src/render/monitor_colour.hpp`). `MonitorColours`, one for the program, asks the system about each display and keeps the tables. `WindowColours`, one for each window with a canvas, decides which display counts. A canvas takes its window's table by itself. The presentation window lost its own machinery.
- **Only the photo.** The shader changes the photo's colour before it is laid over the backdrop.
- **Scaling comes first, then the table,** once for each pixel on screen. So the photo is scaled exactly as on an sRGB monitor, in every mode, its smaller levels never hold a monitor's colours, and another monitor costs no upload of the photo.
- **Cost.** No extra pass and no extra texture per photo. Without a table the shader skips the branch and the result is the same to the bit. With one it makes two reads of a 1089 × 33 texture, 144 KB for each canvas.
- **Nothing blocks.** Profiles are read and tables made on a thread of their own, one at a time. Until the answer is there, the old table stays.
- **Between two monitors.** Qt gives a window to the monitor that has most of it. The colours change once, 150 ms after the window has stopped moving.
- **A new profile** is noticed when the app becomes active, when a monitor comes or goes, and every five seconds while a window can be seen. The same answer changes nothing.
- **Kept tables:** eight, by the profile's content, in normal memory. They outlive a lost graphics card.
- **The system converts already** (HDR, wide colour, automatic colour management): Glancelot doesn't. If Windows has never said, it doesn't either, and says so.
- **No answer for a moment** (a lock screen, a question of Windows, a sleeping display): the last answer under that name stays. It changes only with a new answer, or when its name goes. Another monitor that gets the same name keeps the colours of the one before until Windows answers, which it normally does at the next look.
- **A remote desktop session:** Windows doesn't know the monitor that the person sits at, and may say nothing there at all. So such a session has a state of its own (`MonitorState::Remote`), photos are shown in sRGB, and the sentence is "The system doesn't tell Glancelot this monitor's colour profile, so photos are shown in sRGB." It is the sentence for a system that says nothing, so there is no new text to translate. Unlike silence, this state ends the colours from before the session. Once the session is back at the PC, the next look gives the real answer.
- **Profiles that can't be used** (broken, over 4 MiB, not for an RGB display, on a network drive): sRGB, and one sentence in Settings > Capabilities and in the display settings. Nothing on the canvas.
- Copied and exported photos and sidecars come from the decoded photo and never have a monitor's colours.

The table's 33 places each way are close together in the dark (the square of even steps; the shader takes the root). Worked out by arithmetic, even steps would be off by up to 4.8 of 255 in dark tones for a plain gamma of 2.2, and by 6.6 for 2.4. Now the patch, every grey and the chosen colours are within 1, and nearly all colours within 1. A few nearly black or very saturated ones are off by up to 4 in one channel with a plain gamma (about 180 of 60,000 in a sample with many dark colours). That comes from Qt, which turns linear light into a display's values with 4080 even steps; less than half a step becomes 0. Nobody can see it next to black.

## Files against the grant

Granted: `src/render/image_canvas.cpp`, `src/app/display_manager.cpp`, `tests/output_colour_tests.cpp`, `cmake/OutputColourTests.cmake`, one line in `CMakeLists.txt`.

| Also changed | Why |
| --- | --- |
| `src/render/output_color.hpp`, `src/render/monitor_colour.hpp` (new) | The table, and the one way for every window. Headers only, because 55 programs compile the canvas from source |
| `src/render/image_canvas.hpp`, `src/render/image.frag` | The canvas follows its window; the places of the table |
| `src/render/presentation_window.*` | Its own way is gone |
| `src/app/capability_service.*`, `ui/MonitorSettings.qml`, `translations/glancelot_en_XA.ts` | The sentence for each monitor |
| `tests/capability_tests.cpp`, `tests/monitor_output_tests.cpp`, `tests/render_reuse_tests.cpp`, `tests/canvas_stage.hpp`, `tests/generated_displays.hpp` | Adapted to the one way. The stage of `render_reuse_tests` moved into a header that both programs use |
| `docs/SUPPORTED-CAPABILITIES.md`, `docs/runbooks/*` | What is supported; a draft for F5B |
| `docs/contracts/CAPABILITY.md` | Granted by the lead after the review |

## Tests

`output_colour` draws the canvas, `output_colour_app` the app's own windows with the real decoder, `output_colour_displays` moves a window between two generated screens. Every display is generated.

On Windows `output_colour_app` needs the desktop and is skipped elsewhere, like those of `render_reuse_app`.

**Results:** none yet. Nothing was built or run when this was written. Must be green on Linux: the three above, `capability`, `capability_ui`, `monitor_output`, `monitor_customization`, `monitor_customization_ui`, `render_reuse`, `render_reuse_app`, `reference_pin`, `reference_pin_native`, `compare_panes`, `compare_panes_ui`, `view_quality`, `view_quality_ui`, `photo_canvas`, `viewport`, `translation_coverage_ui`, `resource_ledger` and every other program that compiles the canvas.

**Fail-before:** a patch builds the faults in, one for each environment value. Each `d4_control_*` must be green and each `d4_fault_*` red:

| Fault | What is taken back | Test |
| --- | --- | --- |
| a | Even steps in the table | `aPhotoMatchesTheReference` |
| b | A profile that is almost sRGB gets a table | `withoutAProfileNothingChanges` |
| c | No limits for a profile | `onlyRgbDisplaysGetATable` |
| d | The table goes while the next is read | `aWindowTakesTheColoursOfTheMonitorItStopsOn` |
| e | No wait until the window stops | the same |
| f1, f2, f3 | The canvas doesn't follow its window | `aPhotoMatchesTheReference`, `everyWindowWithAPhoto`, `monitor_output` |
| g | Converted although the system does it | `withoutAProfileNothingChanges` |
| h1, h2 | A broken profile keeps the old table | `withoutAProfileNothingChanges`, `everyWindowWithAPhoto` |
| i | A table of its own is overwritten | `aTableOfItsOwnStays` |
| j, l | Tables without limit; never the same one again | `onlySoManyTablesAreKept` |
| k | Nobody looks for a new profile | `aNewProfileIsNoticed` |
| m | No table after a lost card | `aLostCardKeepsTheColours` |
| n | The backdrop is changed too | `scalingStaysAsItIs` |
| o, p | The page or the display settings aren't told | `whatAMonitorDoesWithColours` |
| q | No answer counts as an answer | `noAnswerChangesNothing` |
| r | A remote session is asked like any other, and the system says nothing | `aRemoteSessionShowsSrgb` |
| s | A new profile decodes the photo again | `everyWindowWithAPhoto` |

Failure and cancellation cases: broken, cut-off, oversized, grey and scanner profiles; an answer that is late; no answer after an earlier one; a monitor that goes while it is asked about; a lost card, also with a new profile in between.

## Decisions taken

1. **Two reads of a flat texture instead of one of a 3D texture.** The shader is also written for GLSL versions without 3D textures. The table existed already.
2. **Advanced colour in Windows always means no conversion,** as the brief says. Alternative: use the profile that Windows hands out there.
3. **The screen sentence belongs to the chosen monitor** in the display settings. The line about the open presentation's colours is gone, since it said the same for one monitor.
4. **`setOutputColorLut` stays** as an override: a canvas that was given a table no longer follows its monitor.
5. **A profile within 1 of 255 of sRGB counts as sRGB,** because such a table changes nothing that can be seen. Few monitors get there: most profiles have a plain gamma of 2.2 and need a table, which costs two texture reads for each pixel.
6. **The tolerance of the test** is 2 of 255 for the patch, the greys and the chosen colours, and 5 for random colours: the 4 above, and 1 for how coarsely a card reads between places.
7. **Profiles on network drives aren't read,** because a silent server would hold the thread.
8. **Not counted in the texture budgets:** 144 KB for each canvas. The presentation keeps its reserve.

## Limits

- A monitor with *fewer* colours than sRGB can be off by about 12 to 20 of 255 at a few very saturated colours, because the table can't follow a sharp edge between its places. Worked out by arithmetic. A larger table would help; it isn't worth it for 1.0.
- The first frames may have other colours for some milliseconds, until the monitor's profile is read: sRGB in the first window, and in a presentation or a panel that opens on a monitor nobody has asked about, those of the monitor it was made on.
- After HDR or automatic colour management is switched on, colours can be converted twice for up to five seconds, until Glancelot looks again.
- Every five seconds, while a window can be seen, each profile is read and hashed again on the thread of its own. Comparing path, size and time first would save that. For later.
- The begin and the end of a remote desktop session are noticed with the next look: at once if the screens change or the app becomes active, otherwise within five seconds while a window can be seen. Listening for the system's own message (`WM_WTSSESSION_CHANGE`) would save those seconds and needs a registration for each window, so it was left out.
- A remote session with RemoteFX vGPU, which Microsoft has retired, [reports itself as a local one](https://learn.microsoft.com/en-us/windows/win32/termserv/detecting-the-terminal-services-environment). There the last known colours can stay.
- Linux: Qt 6.8 doesn't give the profile, and there is no new dependency. The pages say so.
- Thumbnails stay in sRGB. **For 1.1:** thumbnails in the monitor's colours, and profiles on Linux (X11 `_ICC_PROFILE`, colord).

## Unverified

- The Windows lines in `monitor_colour.hpp`. Linux doesn't compile them, and no test asks a real display.
- Everything on a real monitor: [runbook](../runbooks/monitor-colours.md).
- Speed on a real graphics card.

## Answers of the lead

1. "Use legacy display ICC color management", a setting of Windows for each program, is ignored in 1.0.
2. `docs/contracts/CAPABILITY.md` was granted for this packet and is up to date.
3. `platformMonitorCode()` in `src/app/display_manager.cpp` compares `QScreen::name()`, the name of the model in Qt 6.8, with the system's device name, so it probably never matches. It stays as it is, because it takes part in stored display ids; a row for 1.1.
4. When the system gives no answer for a moment, the last one stays.

No open questions.

## After the review

[D4-REVIEW.md](https://github.com/dvortsis/glancelot/blob/claude/review-d4/docs/verification/D4-REVIEW.md) asked for changes in the tests:

- `theRealDisplaySystemAllowsAReferenceWindow` is back in `tests/capability_tests.cpp`. It had been removed by mistake, together with the old search for profiles (`theSearchForProfilesEnds`, whose code is gone).
- `aPhotoMatchesTheReference` allows 5 for random colours only. Worked out again with Qt's steps: 4 at most, in both rows with a plain gamma.
- "almost sRGB" is now the curve of sRGB as a table of 256 places. Qt doesn't take it for sRGB, which the test checks first, so the comparison within 1 of 255 is reached.

The second review approved it and named one more case, a remote desktop session. `windows_colour::ask` now checks for one (`GetSystemMetrics(SM_REMOTESESSION)`) before it asks for a profile. The rule itself, `answerIn`, is the same code on both systems, so its test and fault `r` run on Linux too. What only Windows compiles is the one line that calls it. Check 7 of the runbook tries a real session, begun at the PC and begun remotely.

`application-interface-design` was used for the sentence in the display settings.

## First run on the Windows desktop (`07124aa7`)

`reference_pin_native`, `compare_panes_ui` and `render_reuse_app` were green. `output_colour_app` and its control were red at the first change of the profile, a mistake of the test: for the colour of its photo the two made-up displays differ by at most 2 of 255, which is what the comparison allows, so the wait for the second one ended with the first still shown. The first display is Adobe RGB now (8 of 255 away), and the test checks these distances. Faults f2, h2 and s prove something only with this change.

## First run of the faults on Linux (`6acf690b`)

All 21 faults were red and four of the five controls green. `d4_control_app` was red: the presentation opened without a window, a mistake of the test. `display_manager.cpp` is in a library, whose variables get their first values after those of the program. So the window that `presentation_window.cpp` registers at the start is forgotten again, and every program has to call `registerPresentationWindowFactory()`, as `app/main.cpp` does. This test does it now. The rest of it, the presentation and the two panes of a comparison, had never run.

Fault s was red too, but only later, when the reference window got no photo. The count of decodes was compared before the photo was read again. The test waits for the photo first now, and s is red at the count (`8cee33cc`). In the same run `output_colour_app` and `d4_control_app` were green, so the presentation and the comparison work in the test, and f2, f3 and h2 were red.
