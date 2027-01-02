# KEYBOARD-PAN handoff: move a zoomed photo with the keyboard

- Branch `claude/keyboard-pan`, draft PR 210 on `lead/integrate-27`. Code tip: `226dbe6b`. What comes after it changes only this file.
- Exact base: `a1ee5ab72ee445241acde54e75f4bd30debbc145` (`lead/integrate-27` when the branch was cut). That branch has moved on since; a trial merge with it has no conflict.
- **The code tip hasn't been compiled or run yet.** All runs are paused. The commit before it, `08d7b822`, was: on Linux it compiled, and 22 of the 23 programs of the plain run were green. `keyboard_pan_ui` had 2 red tests of 35, see "The first run". No fault run has been read, so the faults below are what is expected and not what was seen.

## What a person notices

- **Shift and an arrow** show a tenth more of a zoomed photo on that side: in the photo view, in the preview beside the grid when it has the keyboard, and in the selected pane of a comparison. Linked photos follow, as they do for the mouse.
- **A held key** goes on evenly and stops when it is let go. A short press always goes its whole tenth. With reduced motion every step is a jump.
- The edge of the photo stops at the edge of the view.
- **With a photo that fits**, nothing moves and a notice says "Zoom in to move the photo". The command list dims the four commands and shows that reason.
- **With a photo that fits one way only**, the notice names that way: "The photo fits from side to side. Zoom in to move it left or right." or "The photo fits from top to bottom. Zoom in to move it up or down."
- **With linked photos of different sizes**, a selected photo that can't move while another one can says "This photo can't move that way. Select a larger one to move them all."
- **A playing animation stays where it was put.** Until now every new picture of it went back to the whole picture, upright, so an animation could be neither zoomed nor moved while it played. That is so on `main` too.
- "Pan left", "Pan right", "Pan up" and "Pan down" are in the command list and on the F1 sheet, and their keys can be changed.

## After the review

`docs/verification/KEYBOARD-PAN-REVIEW.md` on `claude/review-keyboard-pan`, CHANGES REQUIRED at `ac7b1249`.

| Finding | What was done |
| --- | --- |
| B1, one bracket too many | `65a98b8f`. The rest of the file was read for the same kind of mistake; no other was found |
| N1, a held key with reduced motion | `13994105`. A held key jumps every 75 ms at most. Separate presses all count |
| N2 | Stays for the 1.1 row REFERENCE-PAN |
| N3 and N4, the sentence | `13994105`. Three more sentences, above |
| N5, three missing tests | `13994105`: `inAWindowOfItsOwn`, `losingTheKeyboardEndsAHeldKey`, `aShortcutFromBeforeTheUpdateWins` |
| Suspected: an animation goes back to "fit" | True by reading the code. `08d7b822`, a commit of its own that can be taken out alone |

**The animation.** `ui/Main.qml` gave the canvas the bare picture, which has no photo's name, so the canvas took each one for a new photo. Now `ImageCanvas::frameOf()` gives it the name of its photo, and the canvas keeps the view as it does for a better tier of the same photo. Another photo, or a picture of another size, still starts a new view. The fault run is to show the old behaviour: it has the old binding.

| Place | What was found |
| --- | --- |
| Loupe | It ended with the next picture. It stays now |
| Preview beside the grid, and in a window of its own | The same canvas and binding, so the same fix. Both are rows of the test |
| Comparison | The panes show still photos and were never affected. Coming back, the restored view was lost with the next picture. It stays now |

## The first run

Linux, `08d7b822`, plain. Both causes were found by reading the log and the code; the next run has to confirm them.

| Red | Cause | Fix in `226dbe6b` |
| --- | --- | --- |
| `aTextFieldKeepsThem`: 0 characters selected instead of 2 | **The test.** The folder panel gives its list the keys a moment after it opens. The test had put them into the address field before that, so Shift and the arrow went to the list | It waits until the list has had them. The address field itself is unchanged |
| `inAWindowOfItsOwn`: the photo stayed where it was | **The app.** In a window of its own, a notice such as "Zoom in to move the photo" is a line below the photo. When it comes or goes, the photo's view gets another height, and the step took that for another command and ended | A new size doesn't end a step. `ImageCanvas::resizing()` tells it. `aViewOfAnotherSizeLeavesTheStep` is a new test for it |

## The keys

Shift+Left, Shift+Right, Shift+Up and Shift+Down, in the scope `canvas`.

| Who else could want them | What was found |
| --- | --- |
| Other commands | None has Shift and an arrow. A person's own shortcut on one of them wins over the new default |
| The grid, which extends its selection | The scope `canvas` is off while the grid has the keyboard |
| The folder tree and its address field | A region of its own; keys are also off while text is edited, and a text field claims them itself |
| The divider and the grips of Arrange panes | They already claim every arrow |
| The filmstrip | Doesn't use them |
| The slider of an animation | Would have lost them, so it now claims Shift+Left and Shift+Right |

## How it works

- `ui/KeyboardPan.qml` moves the canvas with its own `panBy()`. A step is paid out over 150 ms, or 75 ms while the key repeats. A repeat sets what is still to go to one step and never adds to it, so there is no queue.
- Anything else that changes the view ends the rest of the step: another command, the mouse, another photo.
- `ImageCanvas::panLimit` and `panWithin()` are new. They only read. `panBy()` is unchanged.

## Files

| File | Why |
| --- | --- |
| `src/app/command_registry.cpp`, `cmake/KeyboardPanTests.cmake`, one line in `CMakeLists.txt`, `tests/keyboard_pan_ui_tests.cpp`, `ui/KeyboardPan.qml`, `ui/Main.qml`, `ui/ShortcutCheatSheet.qml`, `translations/glancelot_en_XA.ts`, `docs/SUPPORTED-CAPABILITIES.md` | Named in the brief, or lists of commands and keys |
| `src/render/image_canvas.hpp`, `.cpp` | The canvas had no limit for panning. The limit belongs where the zoom and the size are known |
| `ui/CompareFlow.qml` | Its list of what each command does in a comparison needs the four. `shownCanvases()` gives the sentence about linked photos its answer |
| `tests/animation_place_ui_tests.cpp`, `tests/photo_canvas_tests.cpp` | The animation, in the whole window and for the canvas alone |
| `ui/HeldStep.qml` | It follows `keyInput` only while it has a command itself, because another key can be held now |
| `ui/AnimationBar.qml` | The slider keeps its keys |
| `tests/shortcuts_help_tests.cpp` | 73 rows instead of 69 |
| `tests/grid_ui_tests.cpp` | One test gives Shift+Right to another command, so it frees the key first |
| `tests/failed_open_ui_tests.cpp` | After a failed open the new key is off like the others |

## Runs

| Run | Tests | Expected |
| --- | --- | --- |
| Linux, `plain` | `keyboard_pan_ui`, `keyboard_pan_scaled_ui`, `command_routing`, `command_list_ui`, `input_ui`, `input_layout_ui`, `keys_ui`, `compare_panes_ui`, `translation_coverage_ui`, `window_start_ui`, `shortcuts_help`, `failed_open_ui`, `folder_grid`, `animation_place_ui`, `viewport`, `photo_canvas`, `animation`, `animation_stream`, `animation_visibility_ui`, `render_reuse`, `render_reuse_app`, `view_quality`, `view_quality_ui` | All green |
| Linux, `faults` | `keyboard_pan_ui`, `keyboard_pan_scaled_ui`, `animation_place_ui`, `photo_canvas`, `shortcuts_help`, `failed_open_ui` | All six red, as in the next table |
| Windows, `plain` and `faults` | The same | The same. The last line of the Windows list |

`keyboard_pan_scaled_ui` is the same program with its two measuring tests on a display at 200 % scale. Its start checks that the scale is on. The other tests zoom to 200 % on a display at 100 %.

The patch sets one fault for each test of `keyboard_pan_ui`, by the test's name, so they can't hide each other. Every test must be red there, in every row; only `initTestCase` and `cleanupTestCase` stay green.

| Test | Fault |
| --- | --- |
| `withoutAPhotoTheListSaysSo` | No reason without a photo |
| `aPressShowsATenthMore` (6 rows) | An eleventh instead of a tenth |
| `unlinkedOnlyTheSelectedPhotoMoves` | The step links the photos |
| `theEdgeOfThePhotoStopsAtTheEdgeOfTheView` (3 rows) | No limit |
| `aShortcutFromBeforeTheUpdateWins` | The new default keeps its key beside the person's own |
| `aViewOfAnotherSizeLeavesTheStep` | A new size ends the step |
| `aPhotoThatFitsOnlyOneWaySaysSo` (2 rows) | The general sentence |
| `theSmallerOfTwoLinkedPhotosNamesTheLarger` | The sentence for one photo |
| `aHeldKeyJumpsNoFasterThanItMoves` | Every repeat jumps |
| `losingTheKeyboardEndsAHeldKey` | The change of window isn't noticed |
| `inAWindowOfItsOwn` | Nothing moves there |
| `aPhotoThatFitsStaysAndSaysWhy` (3 rows) | No reason, so no notice |
| `theListOfCommandsSaysWhenItWorks` | The reason stays after zooming in |
| `aHeldKeyGoesOnUntilItIsLetGo` | The release doesn't end the step |
| `repeatsMakeNoQueue` | A repeat adds a step |
| `quickPressesAllCount` | A new press drops the rest of the one before |
| `lettingGoOfShiftFirstChangesNoPhoto` | The leftover of the key counts as a press |
| `withReducedMotionEachStepIsAJumpAndTheMapFollows` | The step is animated |
| `anotherCommandEndsTheStep` | The step goes on |
| `theGridKeepsThemForItsSelection` (2 rows) | The grid doesn't extend its selection |
| `aTextFieldKeepsThem` | The field drops the key. Text fields are protected three ways, so the fault is in the field and not in the shortcut |
| `aSliderKeepsThem` | The slider doesn't claim the key |
| `anotherKeyTakesOver` | The old key still works |
| `keyboard_pan_scaled_ui`: `aPressShowsATenthMore` (6 rows) | The step counts the display's own pixels, so it is twice as long |
| `keyboard_pan_scaled_ui`: `theEdgeOfThePhotoStopsAtTheEdgeOfTheView` (3 rows) | The limit counts the display's own pixels |
| `animation_place_ui`: `aPlayingAnimationStaysWhereItWasPut` (3 rows) and `aComparisonGivesItBackAsItWas` | The old binding. `theNextPhotoStartsItsOwnView` is the other side and may stay green |
| `photo_canvas`: `theNextPictureKeepsTheViewAndShowsAtOnce`, `aPictureOfAnotherPhotoOrSizeStartsANewView`, `aMessageStaysUntilAPhotoComes` | The picture has the same name for every photo, and the photo's revision |
| `shortcuts_help` | One of the four rows is missing |
| `failed_open_ui` | The four aren't on the list of commands that need a photo |

## Failures and interruptions covered

No photo, a photo that fits, a photo that the mouse dragged past its edge, a failed open, a release that never comes, Shift let go before the arrow, another command in the middle of a step.

## Decisions taken

- **The direction is the view's**, as with a scroll bar: "Pan right" shows more of the right side. It isn't mirrored for right-to-left languages, because a photo isn't.
- **The limit is for the keyboard only.** The mouse can still drag a photo out of view. A photo that lies past its edge comes back by whole steps and never jumps.
- **The key speaks on a photo that fits.** Silence would look like a broken key.
- **The key stays taken on a photo that fits**, so nothing else gets it and the photo doesn't change.
- **A tap let go early still goes its tenth**; only a key that has repeated stops at once.

- **A multi-page file** goes the same way as an animation: the next page keeps the view if it is as large as the one before, and starts a new one otherwise. That suits comparing pages; the alternative was to go back to the whole page each time.
- **A message that a picture can't be shown** stays while an animation plays, and goes with the next photo. It would blink otherwise.

## Open questions for the lead

- Should the mouse get the same limit? `panWithin()` would do it, but it changes what people are used to.

## Known conflicts

Trial merges show one each: `ui/Main.qml` with PR 205, the include lines of `CMakeLists.txt` with PR 204, and the end of `translations/glancelot_en_XA.ts` with PR 203.

## Unverified

- Everything until the runs above are read.
- How the movement feels, and the keyboard repeat of real hardware.
- `motion-ui` of the ui-design-skills was read in full; `application-interface-design` was only searched for the parts on keys and disabled commands. No screen was looked at.
