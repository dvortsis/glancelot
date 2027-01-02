# FILE-SAFETY-02 handoff, part b: planning a deletion, exported settings, odd names and two more kinds of link

- **Branch:** `claude/file-safety-02b`, PR [dvortsis/glancelot#170](https://github.com/dvortsis/glancelot/pull/170) (draft), against `claude/shown-file-identity` (PR 162)
- **Exact base:** `82a87760bd1a8b0fdc31c4ee0954e288e204d7f4` (the tip of `claude/shown-file-identity`)
- **Code tip:** `e4fff8af331c09b529fa3a197f11d61040d83934`. Later commits change only this document unless they say otherwise
- **State:** not tested yet. `83f0bfd8` was built on Linux without errors. `0ea54b04` and `2b0572e8` were approved by reading. The review by reading of `2bddcf64` asked for one change, in a Windows test. `e4fff8af` makes it and answers three notes. It is neither built nor reviewed yet. A Linux build, a Linux test run and a Linux fault run are queued on the code tip, and the Windows runs are planned. See "Tests"

## What a person sees

- Planning a deletion of very many files takes time in proportion to their number, and a stop is heard at every step.
- An exported settings file holds the preferences only. An import takes in preferences only and leaves the open windows, their recovery records, the favorites and the display settings of this computer alone. Under the button it says "Settings imported. Favorites, open tabs and display settings stay as they are on this computer." Between the two sentences it says what else there is to know: how many entries were left out, whether layouts or settings in the file couldn't be read, as in "The pane layouts in the file couldn't be read, so yours stayed.", and "Imported pane layouts apply from the next window on."
- Layout presets of the file join those that are here. The same name with the same content is one preset. With other content, the one from the file comes in as "Trip (2)". An import that fails changes nothing.
- The panes of an open window stay where they are during an import. The layout of the file counts for the next window, and windows that the file has no layout for keep theirs. Text size and the other preferences of the viewer apply at once. An imported theme shows after a restart, because the theme is read only when Glancelot starts. Both are as before.
- A file that an earlier version exported can still be imported.
- From an imported file only what this version can read is taken over. A layout of another version, and a setting whose value has the wrong type, leave the person's own as it is. A layout here that a newer version made stays too.
- On Windows, a copy or a move to a path of 260 characters or more is refused, because Glancelot couldn't delete, move or rename it there. The confirmation names a file or folder whose own path would be too long, and a photo and its sidecars stay together, also a sidecar that two photos share. A folder with something in it whose path would be too long is refused as a whole when its turn comes, before anything of it is written.
- When Glancelot can't tell whether a folder is a link, a move leaves it where it is and says so. It can be renamed to its new place in one step, as a link can, because that doesn't touch what is in it.
- When a folder is replaced or its drive goes away while its files are moved one by one, the rest of it stays. The results name the folder and don't say that the rest is still where it was. When a part had been moved already, they say "Not everything in this folder was moved, because the folder was replaced or couldn't be checked. Check both folders before you delete anything." A folder that is gone is said to no longer exist.
- **Favorites and display settings no longer travel with the settings.** They are folders and displays of one computer.
- An export onto the settings file itself, or onto its last good copy, is refused: "This is the file that holds your settings. Choose another name or another folder for the export."
- A new folder whose path would have 260 characters or more is refused on Windows with "This name makes the path too long. Choose a shorter one." If no name would fit, it says "The path is too long to add a folder here. Shorten the name of a folder above it, then try again."

## How it works

- `planDeletion` has one pass over what was asked for and one over what is left. Duplicates, by name or by file number, and items in a folder that goes too are found by lookup. `src/core/plan_probe.hpp` lets a test answer for the disk and count the steps.
- `buildPlan` and `buildTransferPlan` also hear a stop while they sort out the sidecars that stay.
- `src/app/settings_keys.hpp` is the one list of the top-level settings, each marked as a preference or not. An export and an import take away what isn't marked as one, and also what the version doesn't know. `schema` is the version of the file and isn't counted.
- `tests/settings_keys_scan.py` looks through `src` and `app` for every top-level key that is read or written, and fails for one that isn't listed, for a listed one that nothing uses, for a key that it can't read from the text, and for an edit that it can't read. It follows an edit with a name in the same file, but not a settings object that is handed on to another function. Two places are excepted with a reason. `portable_settings` runs it. That test also holds the list against the keys that a restored backup may change.
- The list also says which type each preference has, and compiling fails for a preference without one. An import reads at most one byte more than settings can have, and one that is refused goes through `updateSettingsUnless`, which writes nothing, the last good copy included.
- `src/app/layout_preset_names.hpp` has the rules for the names of layout presets and for the version of a layout, which `PaneLayout` uses too, and `mergePresets`. The merge happens inside the one locked write of the import.
- `ViewerController::configurationReloaded` still tells of an import. `settings_detail::importAnnounced` is set meanwhile, so that `MonitorCustomization::reloadPreferences` leaves the panes as they are and only renews the list of presets.
- `tagLeadsElsewhere` names the tags of DFS (`0x8000000A`), DFSR (`0x80000012`) and NFS (`0x80000014`). They lack the bit for links. On Windows the numbers are checked against the system's own names when compiling. `whereItLeads` tells these three from other links, and says when a folder can't be looked up.
- A move asks `whereItLeads` before it goes into a folder. Once it knows what is in it, and then right before each thing in it, it takes one fresh look: the folder must still be the one that was listed (`conditionOf`), and no link. Otherwise this folder stops, and its new folder goes again if nothing is in it. A pause ends before that look.
- `buildTransferPlan` chooses the names before it is settled which sidecars stay. When a photo can't go, because its name is too long there or no number is free, the sidecars that may belong to it stay too, and the names are chosen once more without them.
- `whyTooLong` in `copy_move_service.cpp` checks each target right after its name is chosen, and again when a taken name gets a number. The walk that counts the files also finds the longest path in each item.
- `PhotoGrid.qml`: whether a tile is in view goes by a point at 40 % of its height, which lies in the picture also in the smallest tile with the largest text (N5 of the review of SHOWN-FILE-IDENTITY).

## Files changed

```text
$ git diff --name-only 82a87760..e4fff8af
cmake/FileSafety02Tests.cmake
docs/handoff/FILE-SAFETY-02B-HANDOFF.md
src/app/copy_move_service.cpp
src/app/copy_safety.hpp
src/app/file_operation_service.cpp
src/app/layout_preset_names.hpp
src/app/monitor_customization.cpp
src/app/mutation_service.cpp
src/app/pane_layout.cpp
src/app/settings_file.cpp
src/app/settings_keys.hpp
src/app/viewer_controller.cpp
src/core/file_operations.cpp
src/core/link_policy.hpp
src/core/plan_probe.hpp
tests/asset_group_tests.cpp
tests/asset_group_ui_tests.cpp
tests/dialog_frame_ui_tests.cpp
tests/file_safety_02_tests.cpp
tests/file_safety_02b_tests.cpp
tests/long_paths_tests.cpp
tests/monitor_customization_tests.cpp
tests/monitor_customization_ui_tests.cpp
tests/portable_settings_tests.cpp
tests/settings_keys_scan.py
tests/ui_settings_tests.cpp
translations/glancelot_en_XA.ts
ui/PhotoGrid.qml
ui/SettingsDialog.qml
ui/TransferFlow.qml
```

Outside the row's grant:

| File | Why |
|---|---|
| `src/app/settings_keys.hpp` | New: the list |
| `src/app/layout_preset_names.hpp` | New: the names of presets, and the merge |
| `src/app/pane_layout.cpp` | Three rules for names and two for the version moved to that header, nothing else |
| `src/app/monitor_customization.cpp` | One line: an import leaves the panes as they are |
| `tests/monitor_customization_tests.cpp`, `tests/monitor_customization_ui_tests.cpp` | Two tests expected display settings to travel. One new test |
| `src/core/plan_probe.hpp` | New: the generated probe that the row asks for |
| `src/app/viewer_controller.cpp` | Thin: `importSettings` takes what the import found, says it, and marks the signal as one of an import |
| `src/app/mutation_service.cpp` | The check of a new folder's path, beside the one for a rename |
| `ui/SettingsDialog.qml` | Shows the viewer's message after an import instead of one of its own. The file dialog has an `objectName` for the test |
| `ui/PhotoGrid.qml` | N5, as asked by the lead |
| `translations/glancelot_en_XA.ts` | The new texts |
| `src/app/copy_safety.hpp`, `ui/TransferFlow.qml` | Two points for faults and a limit that tests can set. Three texts for what a copy or a move refuses, one for a move that stopped at a folder, and which results leave open where the rest is |
| `tests/asset_group_tests.cpp`, `tests/asset_group_ui_tests.cpp` | Three new tests and eight rows. `longPathsMoveAndCountAsTaken` raises the limit, because such a target is refused now |

## Tests

No run has ended yet. Nothing was built or tested on the PC. The source scan and `pr_guard.py` were run there as checks of the text. The scan's own `--selftest`, which reads only text inside the script, was also run there once by mistake, before its last change, and passed. What counts is the run on the gate machines:

```text
$ python tests/settings_keys_scan.py
22 keys found, 22 listed, 0 problems
$ python scripts/ci/pr_guard.py --base origin/claude/shown-file-identity --head-ref claude/file-safety-02b --pr 170
pr_guard: code=True, 0 error(s)
```

| Test | What it shows |
|---|---|
| `file_safety_02b`, `theWorkGrowsWithTheNumberOfFiles` | 100,000 made-up paths in six arrangements: twice the files are at most 2.1 times the steps, and each path is asked for once. The time is written to the log, without a limit |
| `aStopIsHeardInEveryPart` | At five places in two arrangements, at most four steps follow a stop, and the plan is empty |
| `theSameItemsGoAsBefore` | 4,000 random small selections give what comparing each item with all the others gave |
| `whatIsInAFolderUnderItsOtherName` | The one intended difference, see "Decisions taken" |
| `theNeighbourStays` (Windows) | "a.jpg" goes, and "a.jpg.", "a.jpg " and "a.jpg . ." stay with their contents. The odd one is refused with the reason, also in a plan made in another way |
| `aNameThatWindowsKeepsForItself`, `deletingANameThatWindowsKeepsForItself` (Windows) | "nul.jpg", "aux.jpg" and "con.jpg" arrive whole or stay whole, and what didn't arrive counts as failed |
| `portable_settings`, `openWindowsStayWhatTheyAre` | Two windows are open. One exports, and then imports that file and a file as earlier versions made it. Recovery records, places and favorites stay, and both windows save their next place |
| `everyPreferenceGoesAlongAndNothingElse` | Every listed key, and one that nobody knows, through an export and two imports |
| `presetsJoinThoseThatAreHere` | Twelve cases, each imported twice: only here, only in the file, same name with the same and with other content, capitals, a number that is taken, names of built-in and display presets, a long name, and more than 12 together |
| `layoutsOfOtherWindowsStay` | Nine cases: a layout in the file replaces the one with the same window number and leaves the others. One that is no layout, has another version or has none changes nothing, and a newer one here stays. Each with its message |
| `aValueOfAnotherTypeStaysOut`, `anImportSaysThatAValueCouldntBeRead` (new) | Each preference with three values of the wrong type: it stays, the rest of the file comes in, and the message says so |
| `aFileThatIsTooLargeIsntReadToItsEnd` (new) | Less than 2 MB of a made-up file of 8 MB is asked for |
| `anImportThatFailsChangesNothing` | Five cases: presets in the file or here that can't be read, far too many, too large together, and settings in use. The settings file and its last good copy, which differ here, keep every byte |
| `monitor_customization_ui`, `anImportLeavesThePanesOfAnOpenWindow` (new) | The panes stay, the next window has the layout of the file, its preset can be chosen at once, and a reset still changes the panes |
| `monitor_customization`, `nestedUnknownFieldsSurviveEditsAndAnImport`, and `monitor_customization_ui`, `actualImportAndResetReloadCoordinatorPreferences` (changed) | Display settings stay through an import, also of a file that has some |
| `whatABackupRestoresIsListed`, `everySettingInTheSourcesIsListed`, `theLookThroughTheSourcesFindsThem` | The list is complete, and the scan finds each way to write a key |
| `theSettingsFileIsNoPlaceForAnExport` | The file by three names and its last good copy |
| `ui_settings`, `importSettingsValidationAndMerging` (changed) | An unknown key of the file isn't taken over, and one that was here stays |
| `dialog_frame_ui`, `anImportSaysWhatItLeftOut` (new) | The message is in Settings |
| `file_safety_02`, `aTargetPathThatWouldBeTooLong` (new) | Twelve cases, each one character too long and just short enough: a file, a folder with something deep in it, and both with a number, also when the name is taken only while it runs. The test sets the limit, so it says the same on both systems |
| `asset_group`, `aTargetPathThatWouldBeTooLongIsRefused` (new) | The confirmation names it, and a photo stays with its sidecar |
| `aSidecarStaysWithAPhotoThatCantGo` (new) | `IMG.CR2`, `IMG.tiff` and `IMG.xmp`, and only `IMG.tiff` can't go, for its length or for want of a number. In a move the sidecar stays with it, and `IMG.CR2` keeps its name. A copy takes both |
| `long_paths`, `copyingToALongPath` (new, Windows) | The system's own limit: 259 characters arrive, 260 are refused |
| `copyingWithALongTemporaryName` (new, Windows) | `a.png` in a folder of 250 characters, copied and moved as to another drive. Its temporary name has more than 260. A third case closes the copy before it gets its name, as on a drive that can't rename an open file. The file arrives and nothing is left beside it |
| `file_safety_02`, `aFolderThatCantBeLookedAtAgain` (new) | A folder whose drive is gone once it is listed, or that couldn't be looked at before, is called unreadable, not changed |
| `asset_group_ui`, five rows of `whatCouldNotBeCheckedIsSaid`, and `aFolderInsideThatStoppedIsNamed` (new) | The cause and what to check are said. The line about files that are still where they were is left out, and a folder inside the moved one is named |
| `file_safety_02`, `aFolderThatMayBeALink`, `aFolderThatIsReplacedMeanwhile`, `aFolderThatAServerMarked` (new), `whatCantBeLookedUp` (new, Windows) | A move leaves a folder that can't be told from a link, or that a link replaced, and what is behind the link stays. The eight cases of the second test replace the folder before and while it is listed, before its new folder is made and between two files, by a link, another folder or nothing. One that a server marked is copied when it was picked, and never moved |
| `long_paths`, `newFolderWithALongPath` (new, Windows) | 259 characters are made, 260 are refused, both messages |
| `file_safety_02`, `whichMarksAreLinks` (three rows more) | The tags of DFS, DFSR and NFS |

**Fail-before.** 107 faults are built in and switched on one at a time, 93 on both systems, 9 on Windows only and 5 on Linux only. Each has to make its test fail, and ten runs without a fault have to pass, two of them on Windows only. They reach every new or changed test except those in `asset_group_ui` and the two tests on names that Windows keeps for itself. A fault can't be switched on in QML. Three of the rows there compare texts that weren't there before. The five others and `aFolderInsideThatStoppedIsNamed` fail without the change in `TransferFlow.qml`, by reading: the line was shown for every such result, and the inner folder wasn't named. The two tests describe what the system and the app do today. No code changed for them, so there is no fault for them.

**Recycle Bin.** It is used by `theNeighbourStays` only where `GLANCELOT_TRASH_SMOKE` is set, as in `file_operation_service`. Elsewhere the test moves the file aside itself, and the log says which it was.

## Decisions taken

- **Steps are counted, not seconds.** A time limit would depend on the machine. The time for 100,000 paths is in the log.
- **A folder that repeats another one still counts as a folder that goes.** When one folder is mounted at two places and both are selected, what is in the second goes with the first, and is no target of its own. Before, such an item stayed in the plan and was found missing later.
- **The list allows, it doesn't forbid.** A setting that nobody listed stays here. The other way round, a forgotten one would travel.
- **Favorites aren't preferences,** because they are paths of this computer. The alternative, adding those of the file to the list, would bring folders that don't exist there.
- **Layouts travel, display settings don't** (the lead's decision). `layouts` is how a person arranged the panes, and `monitorCustomization` names displays. A layout in the file replaces the one with the same window number, and the others stay.
- **An import leaves open panes alone** (the lead's decision). Before, the window that imported took the layout at once. The signal is still sent, because other parts read their preferences again on it.
- **Layouts of another version stay out.** They would show as unreadable in the next window, in place of one that works. A newer layout that is here stays without a message, as when a pane is moved.
- **Settings with a value of the wrong type get one sentence of their own,** and don't count as entries that aren't preferences. Values of the right type that make no sense fall back to the default when they are read, as before.
- **A target path that is too long is refused, not shortened.** What an Overwrite replaces has such a path already, so that goes on. No confirmation offers an Overwrite yet.
- **What is in a folder is measured when its turn comes, not in the confirmation,** which doesn't read folders.
- **A folder with a DFS or NFS mark that was picked itself can be copied** (the lead's decision), because that only reads. It is never moved, not even by renaming it. One inside another folder is left where it is, as before.
- **A folder that can't be told from a link counts as one in a move** (the lead's decision). A copy goes on, because it only reads.
- **One sentence for every cause that stops a move at a folder** (the lead's decision): replaced, gone, a link now, or not to be checked. What to do is the same each time. The lead named four causes. A folder that is gone partway is a fifth and gets the same sentence, or it would be the only one without advice.
- **UI skills.** `application-interface-design`, `typography-ui` and `design-review` were applied to the new text and to the lines around it. The text is kept as a whole sentence, because it is advice on how not to lose files. It gives the cause first and then what to do. It wraps in the existing style, and no color, spacing or type changes. This is a review of the source, and nobody has seen the dialog on a screen.
- **A drive that gives a file another number while it is in use** would stop a move of a folder there. That is the careful side: nothing is removed.
- **Names of presets:** names that differ only in capitals are one name, because the list shows only one of them. A name of a built-in or a display preset gets a number too. A long name is shortened so that the number fits in 40 characters.
- **More than 12 presets can come together.** Nothing is lost, and saving another one is refused until some are deleted. A file with more than 1,000 is refused, to keep the work short.
- **Presets here that can't be read stop the import,** as they stop saving a preset. Replacing them would lose them.
- **The export never replaces the settings file.** Before, such an export changed nothing. Now it would have removed the places of the windows.
- **No rule for reserved names.** Whether "nul.jpg" is a file or a device depends on the version of Windows. The app asks the system each time, so a rule by text would refuse files that work.
- **DFS and NFS: a link.** What these marks stand for is on another computer, so it is treated like every other link: listed, and left where it is. The price is under "Limits".
- **Three texts instead of a plural form,** because the repository has no plural forms in its translations yet.

## Joins with other branches

Read from the sources of all open pull requests on January 1. Whoever joins second adds the key to `src/app/settings_keys.hpp`, with its type. Until then `portable_settings` fails and names it. The new scan reads the edits of all of these branches.

| Pull request | Key | Listed here |
|---|---|---|
| 144 `claude/a7a` | `hiddenItems` | No. To add as a preference, `QJsonValue::Bool` |
| 134 `claude/c2a` | `cullingAdvance` | No. To add as a preference, `QJsonValue::Bool` |
| 165 `claude/b8a-associations`, 164 `claude/b8a-single-instance` | `openInNewWindow` | No. To add as a preference, `QJsonValue::Bool` |
| 24 `claude/f3-gps-handoff` | `mapHandoff` | No. Which map service gets coordinates: better not a preference here, so that a file from elsewhere can't choose it |
| 150 `claude/background-preset-keep` | `backdrop` | Yes |
| 141 `claude/view-05-07`, 163 `claude/d3-render-reuse` | `nearest` | Yes |
| 158 `claude/d2-capability`, 147 `claude/e5-req` | None new | |

Textual conflicts of this branch, most of which the base has too: with 166 `claude/cloud-files` in `file_operations.cpp`, `PhotoGrid.qml`, the translations and others, with 163 in the translations and others, and with 24. `link_policy.hpp` merges with 166 without a conflict. After that join, run `file_safety_02` again.

Three open pull requests listen to `configurationReloaded` and still hear of an import: 150 (`canvas_backdrop.hpp`), and 164 and 165 (`file_opening.cpp`). After joining 150, run `portable_settings` and `monitor_customization_ui` again.

## Limits

- Some company networks show folders from several servers as one tree (DFS), and some folders point to a Unix server (NFS). Glancelot treats such a folder as a link. It should open and browse as before, which was not tried on a real server. When it lies inside a folder that is copied or moved, it is left where it is and named in the result. To copy its photos, pick the folder itself and copy it, or open it and copy them from there. A folder around it that is moved in one step takes the mark along.
- An import doesn't arrange the panes of a window that is open. It shows in the next window.
- The scan of the settings skips a call that has `std::function<` between its brackets, and doesn't follow a second name that is a reference. No edit in the sources does either (N-3 of the second review).
- When a move stops at a folder, the files in it that were already recorded for the operation journal are closed there as cancelled, without the reason (L-3 of the last review). The end of a batch has one reason for everything that is still open, and that would be wrong for the files of other folders. It would take a loop at the folder, not one argument.
- When another folder has taken the place of one before anything of it was moved, the results still say that what wasn't transferred is where it was. The result can't be told from that of a changed file.
- A folder that can't be read to its end is moved in one step without knowing every path in it.

## Not verified

- Everything in "Tests" until the runs have ended.
- The neighbour test with the Recycle Bin itself. It is the shell that could mix up the two names, so the Windows run of `file_safety_02b` needs `GLANCELOT_TRASH_SMOKE=1` once.
- DFS and NFS on a real server. The tests check the rule by number and by a fault that stands for the mark, and no folder with such a mark was made.
- The stop while sidecars are sorted out (`buildPlan`, `buildTransferPlan`) is covered by reading only.
- The limit of 260 characters is the one of Windows. The Linux runs check the rule with a limit of the test, and only the Windows run shows the real one.
- That a pause ends before the look at the folder is covered by reading only.
- The results dialog with the new text on a screen.
- The smallest tile with the largest text has no test of its own for the new point.
- A DFS folder on a server is shown as a link in the list, as before.

## Open questions for the lead

None. The earlier three are answered: see the row's text below, and "Favorites aren't preferences" and "Layouts travel" under "Decisions taken".

The row in the queue should say: "a 300-character path lists; delete, move, rename and a new folder there are refused with a message that names the cause".
