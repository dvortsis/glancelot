# C2A-C3-JOIN handoff

- Branch `lead/integrate-24`, draft PR #182, on `lead/integrate-23` at `fa266d4ae24ca005d54405d4ccb0834b80e02284`. It has the merges of `claude/c3` (`2a9a9d82`) and `claude/c3-view` (`0a0ca5b5`), then the join: `c2aeaa69`, `b0ca3052`, `6ebd6f6b` and `6860f4c9`. **Code tip: `6860f4c9a7cae6e004de19179a867a24b4c0e8c3`**; what comes after it is documents only.
- Files: `git diff --name-only 0a0ca5b5..6860f4c9`. The lead's grant for this batch covers all files of the joined packets. Outside C2A and C3 these were needed for the join: `src/app/fs_monitor.hpp`, `src/app/fs_revision.hpp` (the looks as they were), `src/app/capability_service.cpp` and `ui/MetadataHud.qml` (they spoke of the wrong photo). No file in `include/glancelot` has changed.
- **No test of the joined head has run yet.** See "Runs".
- The ui-design-skills were read before the view was changed: application-interface-design, layout, geometry, iconography, typography, responsive layout.

## What a person sees

- While photos are compared, 1 to 5, 0, P, X, U and the colour keys mark the selected photo and no other. With "go on after a mark" switched on, the comparison stays as it is.
- Each pane shows its photo's stars, pick and label beside the name, selected or not, and also when the photo is from another folder. A screen reader hears them with the name of the photo. The bar above the photos says for a moment what a key did.
- In a narrow pane the zoom and "Scaled" go before the marks do. Below 120 pixels (times the text size) only the name stays.
- A RAW file's pane says "RAW preview", because it shows the preview inside the file.
- Delete, rename, cut, copy and export refuse another file that has got the name of the photo since the pane read it, as they do for a photo that is open alone.
- The messages about the open photo stay away while others are compared, and come back afterwards.
- A folder that was asked for and can't be reached is said in a notice, and the comparison stays.
- The information panel in its own window still shows the photo that was open before. It now says so and names it. Following the selected photo is COMPARE-INFO-WINDOW (1.1).

## How it works

- `CullingController::Viewer` has one more hook, `together`: the photos on screen while photos are compared. Their sidecars and the ratings inside them are read when they come on screen, and again each time for photos in a folder that nobody watches. They are kept when the folder behind them changes. `shown` is the selected pane's photo.
- `CompareController::seen()` tells which file each pane was read from. `ViewerController::seenFiles()` asks it first.
- `compare_follow` gets the folder's looks as they were (`fs_watch::asItWas()`), not as the viewer was told of them, and uses the rules in `fs_watch::follow`. Its own copies are gone. `Snapshot::numbersLast` answers for the worker whether a drive's file numbers last.

## Decisions taken

1. **A folder that was asked for before ends the comparison when it arrives.** Until then no pane changes, the window says what it waits for, and Esc cancels that first. The person asked for the folder, and to forget it silently would be worse. The alternative, to keep the comparison and drop the folder, is one line in `viewer_controller.cpp`.
2. A RAW preview is named. Before, only a scaled picture was, and a preview can have all the pixels of its own and still be less than the photo.
3. The information panel names its photo instead of following the comparison. Following needs the details of a photo that isn't open, which is a row of its own.
4. "Colours of this photo" goes from the page of what is supported while photos are compared. It would be one of several, or none of them.
5. On a drive that makes up its file numbers, a photo that was both edited and renamed between two looks counts as gone. Before, the comparison followed it by its number alone. It is the rule that the viewer has for the open photo.
6. The monitor's worker asks at each look whether the folder's numbers last. It is one question to the system for the whole folder, on the worker. Before, it was asked only when numbers had changed.

## Tests

| Test | What it checks | Fault that it must find (`b24_fault_*`) |
|---|---|---|
| `culling_ui`: `aKeyInAComparisonMarksTheSelectedPhoto` | The keys mark the selected photo only, also with going on after a mark | `shown`, `follow`, `advance` |
| `culling_ui`: `everyPaneShowsItsMarks` | Marks from a sidecar and from inside a photo, from another folder | `others` |
| `culling_ui`: `theMarksFitThePanes` | Two sizes, text at 100 and 200 %, left to right and right to left | `room` |
| `culling_controller`: `photosSideBySideHaveTheirMarks` | Read when they come on screen, read again when they come back, kept when the folder changes | `again`, `left` |
| `culling_controller`: `comparingEndsTheSearch` | A search for the next unreviewed photo finds nothing more | `search` |
| `compare_panes_ui`: `fileCommandsKnowWhichFileIsShown`, `fileCommandsLeaveAnotherFileAlone` | The record of each pane; delete, rename, paste after a cut, and export with another file under the name | `seen`, `another` |
| `compare_panes`: `theNumbersAsTheyWereTellOfAnExchange` | Two photos change places on a drive that makes up its numbers | `told` |
| `compare_follow`: two rows "renamed and saved" | Such a number proves nothing once the contents differ | `proof` |
| `shown_file_identity`: `theLookAsItWasComesAlong` | The monitor hands over both looks | `really` |
| `capability_ui`: `comparedPhotosSayWhatTheyShow` | "RAW preview", and no "colours of this photo" | `raw`, `colour` |
| `compare_panes_ui`: `keysInTheInfoPanelsWindowMeanTheComparison` | The panel names its photo | `about` |
| `recovery_ux`: `aComparisonWaitsForNothing` | A folder that is waited for: it arrives, fails, is cancelled | `reach` (fails) |
| `recovery_ux`: `nothingIsSaidOfTheOpenPhotoBesideOthers` | The open photo's messages stay away and come back | `failed`, `changed` |

These check what already worked when the packets were joined, so they have no fault: `hiddenFilesComeAndGoBehindIt` (the switch for hidden files), `aHeldKeyShowsActualSize` (Z in a pane), `aHandedPhotoEndsAComparison` (a photo from the file manager), and `aComparisonWaitsForNothing` for a folder that arrives or is cancelled.

`theMarksMeanTheSelectedPhoto` takes the place of `starsWaitUntilTheyMeanTheSelectedPhoto`, which guarded the time before the join.

## Runs

- Joined Linux run at `6860f4c9`: in line.
- Fault run at `6860f4c9`: in line.
- Windows: nothing has been compiled or run.

## Unverified

- Everything above, until the runs are there.
- How the marks look in a pane on a real screen.
- The pane of a photo on a real drive that makes up its file numbers. The tests use a scripted one.

## Open questions for the lead

- Decision 1, if "a move that arrives must not change a pane" was meant to keep the comparison also when the folder is there.
