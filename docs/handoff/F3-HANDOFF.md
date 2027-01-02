# F3 handoff: show a photo's location on a map

| | |
| --- | --- |
| Branch | `claude/f3-gps-handoff`, PR 24, base `lead/integrate-27` |
| Exact base | `3d44b86c`, merged in `6b9fb498`. Nothing was rebased |
| To see only this part | `git diff 3d44b86c HEAD`. What changed after the review of `d35269e5`: `git diff d35269e5 HEAD`; after the runs of `06e73b9b`: `git diff 06e73b9b HEAD` |
| Requirement | F072, META-03 |
| State | The findings of `docs/verification/F3-REVIEW-R3.md` (`claude/review-f3-r3`) are worked in. `06e73b9b` compiles on Linux. `metadata_inspector_ui` was green there, `map_link_ui` had three red tests, see "After the runs of `06e73b9b`". This head is neither compiled nor run: testing is paused, and nothing is queued, see "Tests" |

## What a person notices

- The information panel shows the position, and below it two buttons: "Show on map" and "Copy coordinates". In a narrow panel or with large text they stand below each other, and a long text takes a second line.
- Where the overview doesn't fit, as with large text in a small window, it scrolls as a whole, and a bar beside it says that there is more. With the Tab key each button comes into sight, and after a click on "All details" the list does. The list of tags keeps a few lines there; before, it had no room at all.
- "Show on map" opens OpenStreetMap in the default browser. Before the first time a question names the website, the photo and the coordinates. Cancel has the focus, opens nothing and isn't remembered. After "Open in browser" the app doesn't ask again.
- "Copy coordinates" copies degrees such as `48.858370, 2.294481`, with a point in every language. Nothing leaves the computer.
- Both are commands without a key: "Show location on map" and "Copy location coordinates". The menu of the photo has the first one when the photo has a position.
- When it doesn't work, the command list says why: no location, an incomplete one, 0, 0, still being read, or not read (such as a photo that is only online, which isn't downloaded for this).
- Settings > Viewing has "Ask before a map opens". "Reset viewing" turns the question on again.

## After the review

| Point | What was done |
| --- | --- |
| B1 | `ui/MetadataHud.qml`: everything below the header is in one `Flickable`. Its content is as high as the panel where it fits, so nothing changes there. Otherwise it scrolls with the wheel, by touch, with its own keys (one more stop for the Tab key, only then and only in the overview) and to the control that gets the focus |
| Note 1 | `openAddress()` refuses everything but https with a host, before it asks anybody |
| Note 2 | `MapLink::reload()`: after a reset or an import, an agreement that still waits for the settings file is dropped. A waiting wish to be asked again isn't |
| Note 3 | The same place doesn't open again within the system's double-click time. Another photo does |
| Note 4 | Two more fault runs, and `aResetTakesNearestAway` first checks that the key is in the file |
| Note 5 | U+2066 and U+2069 around the coordinates in the question, the notice and the tip. Not in the clipboard |
| Note 6 | `MetadataModel::copyGps()` is gone, with its two lines in the tests |

## After the runs of `2a32bede`

The pictures showed one fault of the app. The red tests had their causes in the tests; the run `diag` on `2a32bede` logged each step.

| What | Cause | What was done |
| --- | --- | --- |
| With the filmstrip, as the app starts, nothing of the overview was left at 540x360 and 200 percent | The app: the two view buttons stood above the page and took all the room | They scroll along with the page, and so does the list of all details as a whole, which keeps some lines. The page is never lower than a button. Two rows in `nothingIsCutOff`, `theTwoViewsInALowPanel` |
| `nothingIsCutOff` at `wheelTo`, three rows | The test: its wheel events had no time, and a `Flickable` drops a second event of the same time. With a time, as from a mouse, every row scrolled | `QTest::wheelEvent` |
| `nothingIsCutOff(1180x780-100)` at `tabTo` | First taken for the end of the comparison in the test before it. That was wrong, see B1 below | See B1 |
| `metadata_inspector_ui`, three tests at `begin()` | The test: it clicked "All details" before the panel's first frame. Until then the page lay over the button, and where it scrolls it took the click | `press()` waits until the button stays in its place |

## After the third review

The run `two` of `d35269e5` was red in five places. The causes of B1 were in the tests. For B2 that is shown for one of the three tests, see below the table.

| Point | Cause | What was done |
| --- | --- | --- |
| B1: `nothingIsCutOff(1180x780-100)`, `thePanelsOwnWindowInAComparison` | `init()` runs "Photo only". That command gives the photo the focus by `Qt.callLater`, also when the photo is shown already. In this row no event ran before the first Tab, so the focus moved from "Show on map" to the photo in the middle of the test. The wait that was added to the comparison can't come true: the keys go back to the panel's own window | `init()` takes the focus from the photo, runs the command and waits until the photo has it. The comparison test waits only for its end |
| B2: `aLongListIsSortedAndSaysWhereItEnds`, `thePointer`, `theScrollPositionOutlastsAPhotoWithoutTheLine` | `begin()` went on before the list had its height. Without one it keeps and finds no line. Shown for the third test, for the other two by reading only | `begin()` waits until the list has a height and stays in its place for two frames |
| Note 1 | For a screen reader the page was called "Overview" in both views | It has the name of the view that is shown. The text was translated already |
| Note 2 | The comment about a click was wrong for a line of the list | The comment says what happens |
| Note 3 | After a click on "All details" in the lowest panel, the list stayed below the edge | It comes into sight after the release, and the wheel leads back to the buttons |
| Tests | `theTwoViewsInALowPanel` didn't wait for its window size, and nobody looked at "All details" from right to left | It waits for the size and for the list's height, and has a row for each direction, as has the new `aClickShowsTheListInALowPanel` |

Left as it is: an arrow of the list that the software renderer may draw outside the page (note 4).

B2, measured on `06e73b9b` (the runs `frames` and `frames-old`, 120 turns each with the new and the old panel): the list gets its height after about 14 ms in both, always before the first frame ends. So the new panel doesn't give it later. In the lowest panel the new one rests one frame later, because the page goes to the list. The run `proof`, with the old panel and without the new wait in `begin()`, was red only in `theScrollPositionOutlastsAPhotoWithoutTheLine`: there the test is the cause. `aLongListIsSortedAndSaysWhereItEnds` and `thePointer` were green in it, and the keys of the first one, sent while the list had no height, were never lost in `frames` and `frames-old`. So their cause isn't shown. With the new wait all three were green in the run `two` of `06e73b9b`.

## After the runs of `06e73b9b`

`map_link_ui` was red in three tests in the run `two`, and in four in the run `probe`, which had a first try at the fix, a new test and the page's numbers in it. The same test was green in one run and red in the other. The reason is the same in all of them that are explained: the view that has just been chosen gets its height only with the next frame. The page is 606 px high with the overview and 177 with the list, in a panel of 81.

| Red | Fault in | What happened | What was done |
| --- | --- | --- | --- |
| `theTwoViewsInALowPanel(left to right)`: "Copy coordinates" has the focus and isn't in sight | The app | The button got the focus while the page was still 177 high, so it was scrolled only as far as that allowed, to 96. Then the page grew to 606, and nobody looked again. The run `back2` played it 16 times: out of sight 8 of 8 times without the new line, in sight 8 of 8 times with it | The page also looks again when its content gets another height (`onContentHeightChanged` in `ui/MetadataHud.qml`). New test `theFocusStaysInSight` |
| `aClickShowsTheListInALowPanel`, both rows: the wheel doesn't lead back | The test | The list was in sight, but the page still had the height of the overview when the wheel came ("96 of 525" in `probe`, and 96 is the end once it is at rest). Then it became shorter and stood exactly at its new end. A `Flickable` that is at or past its end when its content gets another height stops there, so the wheel was lost. That last step is from knowledge of Qt, not from a log. At rest, in `back2`, each wheel up scrolled until the page was at its beginning | `listShown()` and `wheelTo()` wait until the page is the same in three frames |
| `aButtonComesIntoSightWhileThePageGrows`, both rows, only in `probe` | The test | It took the height of the page "with the list" before the page had become shorter, so it compared 606 with 606 | The test was never in the branch. `theFocusStaysInSight` takes its place. It gives the focus and lets everything run that waits, but no frame, and checks that the page is still short |
| `nothingIsCutOff(560x400-200)`, only in `probe`: the wheel moves nothing | **Not explained** | The page stood at 0 of 525 and stayed there for 15 seconds. Probably a wheel lost in the same way, because the page got another height in that moment, but the log can't show it: the list of tags is as high as the page, so the two numbers change together. By reading, it wasn't the bars (the panel keeps its height while they hide), nor a tip (it would be elsewhere) | `wheelTo()` waits for rest first. If the page gets another height during a wheel, it turns again. If not, and nothing moves, it fails as before, and now prints each turn with the place, both heights and whether the page moves |

What a person may still meet: a wheel that turns in the very moment in which the page gets another height is lost. The next one scrolls. Left as it is.

Lessons for the list of red runs:

- Send a wheel with `QTest::wheelEvent`, and only to a page that is at rest: height, content and place the same in three frames. A `Flickable` that gets another height ends the scrolling that has just begun.
- "In sight" isn't "at rest". A view that has just been chosen can be in its place while the page around it still has the old height.
- What scrolls to the focus does so again when its content gets another height, not only when the focus or the window changes.
- Click only what has stayed in its place for two frames. A test that runs a command waits for the focus that the command gives. A list that has lines may still have no height, so wait for both before you send it keys.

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
| `include/glancelot/metadata_model.hpp`, `src/app/metadata_model.cpp`, `tests/metadata_tests.cpp`, `tests/metadata_inspector_tests.cpp` | `copyGps()` is removed, as the lead's list of fixes allows. A shared header |

## Decisions taken

- OpenStreetMap only. An address of one's own isn't asked for by the requirement, and its checks were a third of the code.
- The answer isn't exported or imported. Whoever imports a file hasn't agreed to anything. Alternative: a preference like the others.
- The commands belong to the photo on the canvas (scope `canvas`), not to the whole workspace: in the grid nobody sees the photo that they would take.
- 0, 0 counts as no position, because cameras write it when they don't know. The panel says so instead of showing the buttons.
- The panel goes on showing degrees, minutes and seconds. The tip of "Copy coordinates" shows what is copied.
- `MapLink` is a QML singleton like `AboutLinks`. Programs without it, such as most test programs, have no map and no switch.
- All below the header scrolls, the two view buttons too. In the lowest panel, with the filmstrip, about 80 px are left under the header, and the two buttons alone need more. Alternative: only the card, which would have had no height left.
- In "All details" the page is no stop for the Tab key: its list has its own keys.
- During a comparison, the line that says which photo the details are of scrolls with the overview. Above it, it took most of the room in a small window of its own.
- A button that gets the focus by a click isn't scrolled: it would move away under the pointer before the release. A line of the list takes the focus after the release, and then the list comes into sight.
- After a click on "All details" the page goes to the list, and in the lowest panel the two buttons are then above the edge. The bar beside the page, the wheel and the Tab key lead back. By key the button stays in sight, because it has the focus. Alternative: leave the page where it is. Then only the mark on the button changes, and the click seems to do nothing.
- A button that has the focus by key comes back into sight when the page or the panel gets another height, also when the wheel has moved it away before.
- While the next photo is read, the page is short and goes back to its beginning. Each photo starts with its camera and exposure.
- The blocks inside the `Flickable` keep their indentation, as in the top bar in `ui/Main.qml`, so that the change stays small and PR 193 still merges.
- If the browser doesn't open, the answer is kept all the same, and the notice points to the coordinates.

UI skills read: application-interface-design, responsive-layout, layout-spacing, component-geometry.

## Tests

`tests/map_link_ui_tests.cpp` (CTest `map_link_ui`), one window for all tests, a fake opener instead of a browser. `persisted_format` has the new key.

Nothing of this head has run, and nothing is queued: testing is paused. The lead has the commands.

- `two` (`map_link_ui` and `metadata_inspector_ui`, both whole) and `plain` (everything else that compiles a changed file): all green.
- `faults`, `faults2`, `faults3`: red as below, and nothing else.
- `shots`: pictures, among them "All details" in a low panel from right to left, and after a click (names with `-rtl-` and `-e-all-clicked`).

Seen to fail before the change: the five tests of B1 and B2 in the run `two` of `d35269e5`; `theTwoViewsInALowPanel` in the run `two` of `06e73b9b`, and its steps 8 of 8 times in `back2`. Not yet seen: `theFocusStaysInSight`, which `faults` has to show.

These must be red:

| Run | Test | What was taken back |
| --- | --- | --- |
| `faults` | `aPosition`, the rows with coordinates and the two "zero" rows | The point in every language, 0, 0 |
| | `nothingOpensBeforeTheAnswer` | The answer counts only when it is given |
| | `theAnswerIsAboutThePhotoThatWasAsked` | The question closes with the photo |
| | `aBrowserThatDoesNotOpen`, `anotherWindowChangesTheAnswer`, `theAnswerStaysOnThisComputer` | The warning, the new look at the settings, the key that isn't exported |
| | `copyingSendsNothing` | The point in German |
| | `withoutAPositionItSaysWhy`, `whileTheDetailsAreRead`, `aPhotoWhoseDetailsAreNotRead` | The reasons in `ui/Main.qml` |
| | `theMenuHasItForAPhotoWithAPosition`, `inTheGridNoPhotoIsMeant` | The row, the scope |
| | `thePanel`, `thePanelsOwnWindowInAComparison` | The focus goes back to the button, the name in the question. The second one must fail at the name in the question. At the line before, where the button has to be in sight, it says nothing about the name |
| | `nothingIsCutOff`, the seven rows with 200 percent | The second line of the texts |
| | `theSwitch` | The reset |
| | `persisted_format`: `everySettingIsInTheFile`, `thePreferencesAreRead`, `aResetTakesNearestAway` | The key in the file |
| | `compare_panes_ui`: `everyCommandHasItsPlace` | The list in `CompareFlow.qml` |
| | `translation_coverage_ui` | One translation |
| | `aClickShowsTheListInALowPanel`, both rows | The list comes into sight after the click |
| | `theFocusStaysInSight`, both rows | The page looks again when it or its content gets another height |
| | `metadata_inspector_ui`: `theSwitchBetweenTheViews` | The page's name in "All details" |
| `faults2` | `nothingIsCutOff`, the six rows with 200 percent at 560x400 and 540x360; `theKeysScrollTheOverview`; `theTwoViewsInALowPanel`, `theFocusStaysInSight` and `aClickShowsTheListInALowPanel`, both rows; `thePanelsOwnWindowInAComparison` | The panel as it was at `dc618a1b` (B1). The other rows are green |
| | `whileTheDetailsAreRead`, `aPhotoWhoseDetailsAreNotRead` | Only the two checks in `problem` of `ui/MapFlow.qml` |
| | `theSwitch`, at its last line | The switch that goes back when it can't be saved |
| | `theOpenerTakesOnlyHttps`, `aResetEndsTheAgreementThatWaits`, `aDoubleClickOpensOneTab`, `theTwoNumbersKeepTheirOrder` | Notes 1, 2, 3 and 5 |
| `faults3` | `nothingIsCutOff`, the two rows with the filmstrip; `theTwoViewsInALowPanel`, `theFocusStaysInSight` and `aClickShowsTheListInALowPanel`, both rows; `theKeysScrollTheOverview` | The panel as it was at `2a32bede`, with the view buttons above the page. The other rows are green |
| | `persisted_format`: `aResetTakesNearestAway`; `theSwitch`, at the reset | Only the two resets, with the key still in the file |

Failure cases covered: a browser that doesn't open, settings that can't be written, a photo that changes while the question is open, details that are late or missing, damaged or incomplete positions.

## Unverified

- This head: not compiled, no test run, on neither system.
- Why `aLongListIsSortedAndSaysWhereItEnds` and `thePointer` were red on `d35269e5`: the cause is from reading only.
- Why the wheel moved nothing in `nothingIsCutOff(560x400-200)` of the run `probe`, see above.
- A real browser, on Windows and on Linux. In the container there may be none; the notice then says so.
- How the panel and the question look. The run `shots` is to make the pictures that the review asks for; it hasn't run on this panel.
- The panel's own window at its smallest size, 360x280, with 200 percent: by reckoning there is now just room for one button. The test looks at 360x400. There are pictures of both.
- The folder panel open beside the filmstrip at 540x360 and 200 percent: three panels in the smallest window. Left as it is for 1.0, as the lead decided.
- A screen reader.

## Known conflicts

Other open pull requests touch `translations/glancelot_en_XA.ts`, the include lines of `CMakeLists.txt`, `ui/SettingsDialog.qml` and `ui/Main.qml`. The changes here are separate blocks. PR 193 (`claude/text`) changes single lines of `ui/MetadataHud.qml` and `src/app/metadata_model.cpp`, next to this one's. A new command in another packet and the last line of `notNow` in `ui/CompareFlow.qml` meet.

## Open questions for the lead

None.
