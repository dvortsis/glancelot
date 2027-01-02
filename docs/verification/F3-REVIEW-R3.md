# F3 review, round 3: the information panel in a low window

**Verdict: CHANGES REQUIRED,** by reading, for one wait in a test (B1). The app's own change is right and needs nothing before the merge.

The head isn't compiled yet: when this was written, every log of `d35269e5` was still empty. No verdict on this code counts before that.

| | |
| --- | --- |
| Pull request | 24, `claude/f3-gps-handoff` |
| Reviewed | `git diff 2a32bede d35269e5`; head `d35269e58780e0456c2ca29eee35c2474b353a11` |
| Before | `F3-REVIEW-R2.md` on `claude/review-f3-r2` |
| Method | Read only, by a fresh reviewer, with the logs and pictures of `2a32bede`. Nothing was built or run |
| Files | The four files of the packet, all in its grant. `pr_guard` finds nothing. No conflict in a trial merge with `lead/integrate-27` or `claude/text`, which also changes `ui/MetadataHud.qml` |

## Blocking

**B1. The wait for the end of the comparison is in the wrong test, so `nothingIsCutOff(1180x780-100)` will probably stay red.**

The handoff says that `CompareFlow.qml` gives the photo the focus by `Qt.callLater`, and that this comes after the next test's first Tab. That can't be it. After the comparison test, `cleanup()` waits until `justOpened` is over (`tests/map_link_ui_tests.cpp:216`). The click on "Open in browser" has just started that timer, so events run there for most of a double-click's time, and the call is done long before the next test.

What fits the log of the `diag` run:

1. `init()` runs `view-preview` before each test. `setContentMode()` in `ui/Main.qml:158` then always queues `Qt.callLater(focusContent)`, also when the photo is shown already.
2. In this row nothing after that lets events run. `a tower.jpg` is still open, so `open()` returns at once. The size and the text size are the same, and every wait is true at its first look.
3. So the first events run within the first Tab. The log shows the focus on "Show on map" and right after it on the photo, both in "tab 0", and the window's first frame after that. Four more Tabs end at the fourth star.

The other rows change the size, and `diag` itself had to load the photo, so there the call was done before. The new wait in `thePanelsOwnWindowInAComparison` changes none of this.

What to do: wait in `init()`, after `view-preview`, until the queued call has run. For example, take the focus from the photo first, run the command, and wait until the photo has the focus. The cause and the lesson in the handoff change with it: a test that runs a command waits for the focus that the command gives. The wait in the comparison test does no harm, but its comment is wrong.

`theTwoViewsInALowPanel` can meet the same thing, because it begins with the same photo open and doesn't wait for its window size. One line as in `nothingIsCutOff`, waiting until the window has 540x360, settles it, and makes sure that the test really looks at the low panel.

## The questions

**Does the layout stay as it is where there is room? Yes.**

- Header, view buttons and overview have the same order, distances and widths as before. In a comparison the line about the photo now stands above the view buttons in both views.
- No loop: the height of the page comes only from the panel, and its content doesn't change it. The bar stands in the margin, so it takes no width when it comes.
- No jumping between two states: there is one arrangement and one limit. At the limit the list is exactly as high as its least height, so nothing moves when the page begins to scroll. When all fits again, the page goes back to its top.
- The same holds for a change of the text size and for the filmstrip, which only change the panel's height or the content's.

**Keyboard.** The order is page (only in an overview that scrolls), "Overview", "All details", then the overview's buttons or the list. Each one is brought into sight, in the lowest panel too: there the page is 81 px, a button 42. The focus ring of a button is drawn inside it, so the page doesn't cut it off. In "All details" the list is shown as a whole when it gets the focus, and it keeps its line and its place, because it is the same list as before and only its height differs.

**Right to left.** Nothing in the change depends on a side.

**Are the three test fixes honest?**

| Fix | Result |
| --- | --- |
| Wheel with a time | Yes. It now goes the way of a real mouse. In the `diag` run the same wheel did nothing without a time and scrolled with one, in every row. A person's wheel always has a time |
| `press()` waits for the button's place | Yes. Before the first frame the button was elsewhere (`diag`: 692,96, then 840,100). Nobody can click before that frame |
| The end of a comparison | It hides nothing, but it is not the cause (B1) |

**Could a person lose a focus that they have just set?** Not in practice. Both calls run in the next turn of the event loop, before a person's next key. The photo gets the focus because the person asked for the photo, or ended the comparison. A panel in its own window keeps the keys, because the photo's window isn't brought to the front. This change doesn't touch either place.

## Not blocking

1. **A screen reader hears the wrong name.** `ui/MetadataHud.qml:172`: the page is now there in "All details" too, and is still called "Overview". So the list of all details lies in a pane with the name of the other view. `root.showAll ? qsTr("All details") : qsTr("Overview")` is enough. Worth doing together with B1.
2. **A click on a line in "All details" does scroll the page,** against the comment at line 190. A line is a plain `Item`, and that has no `focusReason` in QML, so the check for the mouse never holds for it. It happens after the release, so the click isn't lost. Either say so in the comment, or leave the page alone while the list got the focus by the mouse.
3. **After a click on "All details" in the lowest panel nothing of the list is in sight,** only the marker moves and the bar is there. At 540x360 and 200 percent with the filmstrip the list begins at 96 in a page of 81. With the keys it comes into sight by itself. Before this change that panel showed nothing at all, so this is no step back.
4. **Icons of the list can be drawn outside the page** by the software renderer. `within()` in `ui/MetadataInspector.qml` looks only at the list, and the list can now lie partly outside the page. The overview has `PageIcon` for that. It concerns the tests and their pictures; on a graphics card the page cuts them off.
5. The wheel test has little room with the filmstrip at 540x360: half a notch moves 36 px, and the whole button shows over about 39 px. If that row fails on one system only, look there first.

## Runs that must be seen

On the head with B1 fixed, on Linux (`two`, `plain`) and Windows (`win-f3`):

**Green**

- `map_link_ui`, the whole program, not single rows: `nothingIsCutOff(1180x780-100)` only says something directly after the comparison test. Also "560x400-200", "540x360-200", "540x360-200-rtl", which failed at the wheel; the new "560x400-200-filmstrip" and "540x360-200-filmstrip-rtl"; `theTwoViewsInALowPanel`, `theKeysScrollTheOverview`, `thePanelsOwnWindowInAComparison`
- `metadata_inspector_ui`: `theSameLineInTheNextPhoto`, `theScrollPositionOutlastsAPhotoWithoutTheLine`, `aHighLineIsReadToItsEnd`, which failed at `begin()`; `thePointer`, `theSwitchBetweenTheViews` and every row of `nothingIsCutOff`
- `info_pane_ui`, `capability_ui`, `contrast_ui`, `compare_panes_ui`, `monitor_customization_ui`, `render_reuse`, `translation_coverage_ui`, `input_ui`: they use the panel

**Red,** and nothing else

| Run | Rows |
| --- | --- |
| `faults` | As listed in `F3-REVIEW-R2.md`, with seven rows of `nothingIsCutOff` in place of five: all with 200 percent |
| `faults2` | As listed there, with six rows of `nothingIsCutOff` in place of four: all with 200 percent at 560x400 and 540x360. Also `theTwoViewsInALowPanel` |
| `faults3` | `nothingIsCutOff`, only the two rows with the filmstrip; `theTwoViewsInALowPanel`; `theKeysScrollTheOverview`; `theSwitch` at the reset; `persisted_format`: `aResetTakesNearestAway` |

`faults3` is aimed right. In the old panel the page is 0 px high with the filmstrip at 540x360, and about 25 px at 560x400, which is less than a button. The patches apply to `d35269e5`.

## Pictures that the lead must look at

The pictures that exist are of `2a32bede`. From the new `shots` run:

| Picture | What to look for |
| --- | --- |
| `7-filmstrip-540x360-200-show-on-map`, and with `-a-overview-button`, `-b-copy`, `-c-all-button`, `-d-all-list`; the same five at 560x400 | The control with the ring is whole. In `-d` at least one line of the list can be read. No stray arrow outside the page (note 4) |
| `1-panel-1180x780-100-*`, `7-filmstrip-1180x780-100-show-on-map` | As before, without a bar |
| `2-panel-page-focus-*` | The ring is now around the view buttons too, and doesn't touch the header |
| `2-panel-top-*`, `2-panel-end-*` | At the end the view buttons have scrolled away under the header, and nothing is drawn over it |
| `5-own-window-360x280-200` | One button can be seen |
| `7-filmstrip-folders-540x360-200-show-on-map` | Three panels. Left as it is for 1.0 |

## Unverified

Every run and every new picture, "All details" in a low panel from right to left (neither a test nor a picture has it), a screen reader, a touch screen, and the exact pixels.
