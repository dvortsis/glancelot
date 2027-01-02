# F3 handoff: show a photo's location on a map

| | |
| --- | --- |
| Branch | `claude/f3-gps-handoff`, PR 24, base `lead/integrate-27` |
| Exact base | `5952c9a4`, merged in `eb07af97` (first `545f5959` in `d7f77792`). Nothing was rebased |
| To see only this part | `git diff 5952c9a4 HEAD` |
| Requirement | F072, META-03 |
| State | Written anew on today's code. Not compiled and not run yet: the runs are queued, see "Tests" |

## What a person notices

- The information panel shows the position, and below it two buttons: "Show on map" and "Copy coordinates". In a narrow panel or with large text they stand below each other, and a long text takes a second line.
- "Show on map" opens OpenStreetMap in the default browser. Before the first time a question names the website, the photo and the coordinates. Cancel has the focus, opens nothing and isn't remembered. After "Open in browser" the app doesn't ask again.
- "Copy coordinates" copies degrees such as `48.858370, 2.294481`, with a point in every language. Nothing leaves the computer.
- Both are commands without a key: "Show location on map" and "Copy location coordinates". The menu of the photo has the first one when the photo has a position.
- When it doesn't work, the command list says why: no location, an incomplete one, 0, 0, still being read, or not read (such as a photo that is only online, which isn't downloaded for this).
- Settings > Viewing has "Ask before a map opens". "Reset viewing" turns the question on again.

## How it works

- `src/app/map_link.*` (`MapLink` in QML) takes the position from the metadata record of today's parser and does nothing of its own with the file. So every format that the parser reads counts, RAW included. The three lines that the packet had in `metadata_parser.cpp` are gone.
- The address is fixed in the code, https, and takes two numbers. Nothing else of the photo goes into it.
- `src/app/open_address.hpp` is the one way a web address leaves the app. The About page uses it too.
- `ui/MapFlow.qml` owns the commands, the question and the reasons. The panel's buttons call it. It compares the path of the details with the path of the open photo, so the position of an earlier photo is never taken. If the photo changes while the question is open, the question closes and says so.
- In a comparison the commands are off. The panel, which then can only be in a window of its own, is about the photo that was open before and says so. Its buttons act on that photo, and the question names it.

Gone: the address template of one's own with its checks and its settings page, `GpsMapActions.qml`, `GpsMapSettings.qml`, `gps_map_handoff.*`.

## Files outside the packet's own

| File | Why |
| --- | --- |
| `CMakeLists.txt` | One include line, granted |
| `cmake/PersistedFormatTests.cmake`, `tests/persisted_format_tests.cpp`, `tests/fixtures/persisted/1.0/settings.json` | The new key `mapWithoutAsking` |
| `src/app/settings_keys.hpp`, `src/app/settings_file.cpp` | The key, and its reset |
| `src/app/about_links.*` | Uses the shared way to open an address |
| `src/app/command_registry.cpp` | F3's own block |
| `ui/Main.qml` | The flow's line, `modalOpen`, why the two commands are blocked, one menu row, `place` of the panel |
| `ui/CompareFlow.qml`, `ui/MetadataHud.qml`, `ui/SettingsDialog.qml` | The list of commands in a comparison, the buttons, the switch |
| `translations/glancelot_en_XA.ts` | The new texts, by hand with `pseudolocalize.py`'s function; the old ones are out |
| `docs/SUPPORTED-CAPABILITIES.md` | One line |

## Decisions taken

- OpenStreetMap only. An address of one's own isn't asked for by the requirement, and its checks were a third of the code.
- The answer isn't exported or imported. Whoever imports a file hasn't agreed to anything. Alternative: a preference like the others.
- The commands belong to the photo on the canvas (scope `canvas`), not to the whole workspace: in the grid nobody sees the photo that they would take.
- 0, 0 counts as no position, because cameras write it when they don't know. The panel says so instead of showing the buttons.
- The panel goes on showing degrees, minutes and seconds. The tip of "Copy coordinates" shows what is copied.
- `MapLink` is a QML singleton like `AboutLinks`. Programs without it, such as most test programs, have no map and no switch.
- If the browser doesn't open, the answer is kept all the same, and the notice points to the coordinates.

UI skills read: application-interface-design, layout-spacing, component-geometry.

## Tests

`tests/map_link_ui_tests.cpp` (CTest `map_link_ui`), one window for all tests, a fake opener instead of a browser. `persisted_format` has the new key.

Queued on the Linux machine, results not known here: a normal run with everything that compiles a changed file, and a run with faults. All tests of the normal run must be green. Read the logs before the review counts.

The fault run takes the parts back in one patch. These must be red:

| Test | What was taken back |
| --- | --- |
| `aPosition`, the rows with coordinates and the two "zero" rows | The point in every language, 0, 0 |
| `nothingOpensBeforeTheAnswer` | The answer counts only when it is given |
| `theAnswerIsAboutThePhotoThatWasAsked` | The question closes with the photo |
| `aBrowserThatDoesNotOpen`, `anotherWindowChangesTheAnswer`, `theAnswerStaysOnThisComputer` | The warning, the new look at the settings, the key that isn't exported |
| `copyingSendsNothing` | The point in German |
| `withoutAPositionItSaysWhy`, `whileTheDetailsAreRead`, `aPhotoWhoseDetailsAreNotRead` | The reasons, and the comparison of the paths |
| `theMenuHasItForAPhotoWithAPosition`, `inTheGridNoPhotoIsMeant` | The row, the scope |
| `thePanel`, `thePanelsOwnWindowInAComparison` | The focus goes back to the button, the name in the question |
| `nothingIsCutOff`, at least the rows with 200 percent at 560x400 | The second line of the texts |
| `theSwitch` | The reset, and the switch that goes back when it can't be saved |
| `persisted_format`: `everySettingIsInTheFile`, `thePreferencesAreRead` | The key in the file |
| `compare_panes_ui`: `everyCommandHasItsPlace` | The list in `CompareFlow.qml` |
| `translation_coverage_ui` | One translation |

Failure cases covered: a browser that doesn't open, settings that can't be written, a photo that changes while the question is open, details that are late or missing, damaged or incomplete positions.

## Unverified

- A real browser, on Windows and on Linux. In the container there may be none; the notice then says so.
- How the panel and the question look. No picture has been made.
- A screen reader.

## Known conflicts

Other open pull requests touch `translations/glancelot_en_XA.ts`, the include lines of `CMakeLists.txt`, `ui/SettingsDialog.qml` and `ui/Main.qml`. The changes here are separate blocks. A new command in another packet and the last line of `notNow` in `ui/CompareFlow.qml` meet.

## Open questions for the lead

None.
