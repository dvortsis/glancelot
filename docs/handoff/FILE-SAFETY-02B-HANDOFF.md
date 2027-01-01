# FILE-SAFETY-02 handoff, part b: planning a deletion, exported settings, odd names and two more kinds of link

- **Branch:** `claude/file-safety-02b`, PR [dvortsis/glancelot#170](https://github.com/dvortsis/glancelot/pull/170) (draft), against `claude/shown-file-identity` (PR 162)
- **Exact base:** `82a87760bd1a8b0fdc31c4ee0954e288e204d7f4` (the tip of `claude/shown-file-identity`)
- **Code tip:** `8692399f169b331d2a6be4aba95bb94d141439f9`. Later commits change only this document unless they say otherwise
- **State:** neither compiled nor tested yet. One Linux run and one Linux fault run are queued on the code tip, and the Windows runs are planned. See "Tests"

## What a person sees

- Planning a deletion of very many files takes time in proportion to their number, and a stop is heard at every step.
- An exported settings file holds the preferences only. An import takes in preferences only and leaves the open windows, their recovery records and the favourites of this computer alone. Under the button it says "Settings imported." or how many entries were left out, as in "Settings imported. 3 entries in the file aren't preferences, so they were left out."
- A file that an earlier version exported can still be imported.
- **Favourites no longer travel with the settings.** They are folders of one computer.
- An export onto the settings file itself, or onto its last good copy, is refused: "This is the file that holds your settings. Choose another name or another folder for the export."
- A new folder whose path would have 260 characters or more is refused on Windows with "This name makes the path too long. Choose a shorter one." If no name would fit, it says "The path is too long to add a folder here. Shorten the name of a folder above it, then try again."

## How it works

- `planDeletion` has one pass over what was asked for and one over what is left. Duplicates, by name or by file number, and items in a folder that goes too are found by lookup. `src/core/plan_probe.hpp` lets a test answer for the disk and count the steps.
- `buildPlan` and `buildTransferPlan` also hear a stop while they sort out the sidecars that stay.
- `src/app/settings_keys.hpp` is the one list of the top-level settings, each marked as a preference or not. An export and an import take away what isn't marked as one, and also what the version doesn't know. `schema` is the version of the file and isn't counted.
- `tests/settings_keys_scan.py` looks through `src` and `app` for every top-level key that is read or written, and fails for one that isn't listed, for a listed one that nothing uses, and for a key that it can't read from the text. Two places are excepted with a reason. `portable_settings` runs it. That test also holds the list against the keys that a restored backup may change.
- `tagLeadsElsewhere` names the tags of DFS (`0x8000000A`), DFSR (`0x80000012`) and NFS (`0x80000014`). They lack the bit for links. On Windows the numbers are checked against the system's own names when compiling.
- `PhotoGrid.qml`: whether a tile is in view goes by a point at 40 % of its height, which lies in the picture also in the smallest tile with the largest text (N5 of the review of SHOWN-FILE-IDENTITY).

## Files changed

```text
$ git diff --name-only 82a87760..8692399f
cmake/FileSafety02Tests.cmake
src/app/copy_move_service.cpp
src/app/file_operation_service.cpp
src/app/mutation_service.cpp
src/app/settings_file.cpp
src/app/settings_keys.hpp
src/app/viewer_controller.cpp
src/core/file_operations.cpp
src/core/link_policy.hpp
src/core/plan_probe.hpp
tests/dialog_frame_ui_tests.cpp
tests/file_safety_02_tests.cpp
tests/file_safety_02b_tests.cpp
tests/long_paths_tests.cpp
tests/portable_settings_tests.cpp
tests/settings_keys_scan.py
tests/ui_settings_tests.cpp
translations/glancelot_en_XA.ts
ui/PhotoGrid.qml
ui/SettingsDialog.qml
```

Outside the row's grant:

| File | Why |
|---|---|
| `src/app/settings_keys.hpp` | New: the list |
| `src/core/plan_probe.hpp` | New: the generated probe that the row asks for |
| `src/app/viewer_controller.cpp` | Thin: `importSettings` takes the count and says it |
| `src/app/mutation_service.cpp` | The check of a new folder's path, beside the one for a rename |
| `ui/SettingsDialog.qml` | Shows the viewer's message after an import instead of one of its own. The file dialog has an `objectName` for the test |
| `ui/PhotoGrid.qml` | N5, as asked by the lead |
| `translations/glancelot_en_XA.ts` | Five new texts, one removed |

## Tests

No run has ended yet. Nothing was built or tested on the PC. The source scan and `pr_guard.py` were run there as checks of the text:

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
| `portable_settings`, `openWindowsStayWhatTheyAre` | Two windows are open. One exports, and then imports that file and a file as earlier versions made it. Recovery records, places and favourites stay, and both windows save their next place |
| `everyPreferenceGoesAlongAndNothingElse` | Every listed key, and one that nobody knows, through an export and two imports |
| `whatABackupRestoresIsListed`, `everySettingInTheSourcesIsListed`, `theLookThroughTheSourcesFindsThem` | The list is complete, and the scan finds each way to write a key |
| `theSettingsFileIsNoPlaceForAnExport` | The file by three names and its last good copy |
| `ui_settings`, `importSettingsValidationAndMerging` (changed) | An unknown key of the file isn't taken over, and one that was here stays |
| `dialog_frame_ui`, `anImportSaysWhatItLeftOut` (new) | The message is in Settings |
| `long_paths`, `newFolderWithALongPath` (new, Windows) | 259 characters are made, 260 are refused, both messages |
| `file_safety_02`, `whichMarksAreLinks` (three rows more) | The tags of DFS, DFSR and NFS |

**Fail-before.** 36 faults are built in and switched on one at a time, 32 on both systems and 4 on Windows only. Each has to make its test fail, and six runs without a fault have to pass. They reach every new or changed test except the two on names that Windows keeps for itself. Those two describe what the system and the app do today. No code changed for them, so there is no fault for them.

**Recycle Bin.** It is used by `theNeighbourStays` only where `GLANCELOT_TRASH_SMOKE` is set, as in `file_operation_service`. Elsewhere the test moves the file aside itself, and the log says which it was.

## Decisions taken

- **Steps are counted, not seconds.** A time limit would depend on the machine. The time for 100,000 paths is in the log.
- **A folder that repeats another one still counts as a folder that goes.** When one folder is mounted at two places and both are selected, what is in the second goes with the first, and is no target of its own. Before, such an item stayed in the plan and was found missing later.
- **The list allows, it doesn't forbid.** A setting that nobody listed stays here. The other way round, a forgotten one would travel.
- **Favourites aren't preferences,** because they are paths of this computer. The alternative, adding those of the file to the list, would bring folders that don't exist there.
- **Layouts and display preferences travel, also those kept for each window.** `layouts` and `monitorCustomization` have an entry for each window number, and the second one names displays. They say how windows look, not where they are or what is open, and existing tests carry them through an export. The places, recovery records and open folders of the windows don't travel.
- **The export never replaces the settings file.** Before, such an export changed nothing. Now it would have removed the places of the windows.
- **No rule for reserved names.** Whether "nul.jpg" is a file or a device depends on the version of Windows. The app asks the system each time, so a rule by text would refuse files that work.
- **DFS and NFS: a link.** What these marks stand for is on another computer, so it is treated like every other link: listed, and left where it is. The price is that such a folder can't be copied as a whole.
- **Three texts instead of a plural form,** because the repository has no plural forms in its translations yet.

## Joins with other branches

Read from the sources of all open pull requests on January 1. Whoever joins second adds the key to `src/app/settings_keys.hpp`. Until then `portable_settings` fails and names it.

| Pull request | Key | Listed here |
|---|---|---|
| 144 `claude/a7a` | `hiddenItems` | No. To add as a preference |
| 134 `claude/c2a` | `cullingAdvance` | No. To add as a preference |
| 165 `claude/b8a-associations`, 164 `claude/b8a-single-instance` | `openInNewWindow` | No. To add as a preference |
| 24 `claude/f3-gps-handoff` | `mapHandoff` | No. Which map service gets coordinates: better not a preference here, so that a file from elsewhere can't choose it |
| 150 `claude/background-preset-keep` | `backdrop` | Yes |
| 141 `claude/view-05-07`, 163 `claude/d3-render-reuse` | `nearest` | Yes |
| 158 `claude/d2-capability`, 147 `claude/e5-req` | None new | |

Textual conflicts of this branch, most of which the base has too: with 166 `claude/cloud-files` in `file_operations.cpp`, `PhotoGrid.qml`, the translations and others, with 163 in the translations and others, and with 24. `link_policy.hpp` merges with 166 without a conflict. After that join, run `file_safety_02` again.

## Not verified

- Everything in "Tests" until the runs have ended.
- The neighbour test with the Recycle Bin itself. It is the shell that could mix up the two names, so the Windows run of `file_safety_02b` needs `GLANCELOT_TRASH_SMOKE=1` once.
- DFS and NFS on a real server. The tests check the rule by number, and no folder with such a mark was made.
- The stop while sidecars are sorted out (`buildPlan`, `buildTransferPlan`) is covered by reading only.
- The smallest tile with the largest text has no test of its own for the new point.
- A DFS folder on a server is shown as a link in the list, as before.

## Open questions for the lead

1. The row's text says "a 300-character path lists and trashes". As decided, it should say: "a 300-character path lists; delete, move, rename and a new folder there are refused with a message that names the cause".
2. Favourites no longer travel with exported settings. Is that right for 1.0? If not, an import could add them instead of replacing the list.
3. `layouts` and `monitorCustomization` still travel. Is that what "window slots never leave" means? If not, only `layoutPresets` would stay a preference.
