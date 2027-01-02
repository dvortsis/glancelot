# D4 handoff: photos in each monitor's own colours

| | |
| --- | --- |
| Branch | `claude/d4-monitor-colour`, draft PR 203 with base `lead/integrate-27` |
| Base | `545f5959778a1f0e730e7ce7c7091550af72494d` of `lead/integrate-27`; its later tip `5952c9a4` is merged in without a conflict, because some of its tests didn't build before |
| Code | `c686f77e756fadefb8a0c3052ca596bf50cd190c`; only documents follow |
| Status | Written, not yet compiled. One Linux run and one run with faults are queued; the lead adds their results. A Windows plan is ready |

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
- **The system converts already** (HDR, wide colour, automatic colour management): Glancelot doesn't. If Windows can't say, it doesn't either, and says so.
- **Profiles that can't be used** (broken, over 4 MiB, not for an RGB display, on a network drive): sRGB, and one sentence in Settings > Capabilities and in the display settings. Nothing on the canvas.
- Copied and exported photos and sidecars come from the decoded photo and never have a monitor's colours.

The table's 33 places each way are close together in the dark (the square of even steps; the shader takes the root). Worked out by arithmetic, even steps would be off by up to 4.8 of 255 in dark tones for a plain gamma of 2.2, and by 6.6 for 2.4. Now it is about 1.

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
| s | A new profile decodes the photo again | `everyWindowWithAPhoto` |

Failure and cancellation cases: broken, cut-off, oversized, grey and scanner profiles; an answer that is late; a monitor that goes while it is asked about; a lost card, also with a new profile in between.

## Decisions taken

1. **Two reads of a flat texture instead of one of a 3D texture.** The shader is also written for GLSL versions without 3D textures. The table existed already.
2. **Advanced colour in Windows always means no conversion,** as the brief says. Alternative: use the profile that Windows hands out there.
3. **The screen sentence belongs to the chosen monitor** in the display settings. The line about the open presentation's colours is gone, since it said the same for one monitor.
4. **`setOutputColorLut` stays** as an override: a canvas that was given a table no longer follows its monitor.
5. **A profile within 1 of 255 of sRGB counts as sRGB,** so most normal monitors cost nothing.
6. **Profiles on network drives aren't read,** because a silent server would hold the thread.
7. **Not counted in the texture budgets:** 144 KB for each canvas. The presentation keeps its reserve.

## Limits

- A monitor with *fewer* colours than sRGB can be off by about 12 to 20 of 255 at a few very saturated colours, because the table can't follow a sharp edge between its places. Worked out by arithmetic. A larger table would help; it isn't worth it for 1.0.
- The first frame on a monitor may be in sRGB for some milliseconds, until its profile is read.
- Linux: Qt 6.8 doesn't give the profile, and there is no new dependency. The pages say so.
- Thumbnails stay in sRGB. **For 1.1:** thumbnails in the monitor's colours, and profiles on Linux (X11 `_ICC_PROFILE`, colord).

## Unverified

- The Windows lines in `monitor_colour.hpp`. Linux doesn't compile them, and no test asks a real display.
- Everything on a real monitor: [runbook](../runbooks/monitor-colours.md).
- Speed on a real graphics card.

## Open questions for the lead

1. Windows has a compatibility setting for each program, "Use legacy display ICC color management". With it, an app on an advanced-colour display gets a profile to use. Glancelot doesn't look at it. Fine for 1.0?
2. `docs/contracts/CAPABILITY.md` (frozen) still says for `colour.output.main` 'Unsupported "no monitor transform on the main canvas" until D4', names `output_color::build` and `output_color::systemProfile`, and "the existing single output-colour worker permit". Proposed: both `colour.output.*` and `display.<id>.icc` come from `MonitorColours` in `src/render/monitor_colour.hpp`. Supported: matched, sRGB or done by the system. Unknown: being read. Unsupported: the rest, with its sentence.
3. `platformMonitorCode()` in `src/app/display_manager.cpp` compares `QScreen::name()`, the name of the model in Qt 6.8, with the system's device name. It probably never matches. Not changed here, because it takes part in stored display ids.

`application-interface-design` was used for the sentence in the display settings.
