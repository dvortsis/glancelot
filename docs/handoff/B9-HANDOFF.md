# B9 handoff: the tabs of before a crash come back in the app (F057)

- **Branch:** `claude/b9-restore-ui`, PR [#27](https://github.com/dvortsis/glancelot/pull/27), a draft. The tip is the head of the PR.
- **Base:** `caf9d0af`, the head of `lead/integrate-24`. The November version of this packet was cut from `15a8fe83`. It is replaced, not extended.
- **Runs:** none has finished. This code has not been compiled yet. `03f682e0ecfa34707de350bd95f8ece6edbaa4bb` is queued on the Linux machine as `b9-03f682e0-compile` and, with faults, as `b9-03f682e0-faults`. Nothing after that commit changes code.

## What a person sees

| After a crash | What happens |
| --- | --- |
| Glancelot starts without a photo to open | As before: the tabs come back by themselves. |
| It starts with a photo or a folder, for example by a double click | That opens and stays. Once it is there, a notice says "Glancelot closed unexpectedly while 3 tabs were open." with the button Restore. With one tab it names the folder. |
| Restore, or the command "Restore tabs after an interruption" | The tabs come beside what is open, and the one that was active shows. Each other tab opens when somebody switches to it. |
| There are more than eight | The one that was active always comes. The notice then says how many have no room, and the same button brings them once a tab is closed. |
| The notice is closed | Nothing is given up. The command works for as long as the window is open. |
| Safe mode, or `--reset-settings` | A notice says that folders, tabs and settings are left out, and where they are. |

The notice never takes the keyboard. Tab reaches it, and after Restore the keys are back at the photo.

## What was taken out, because it is solved now

| November's version | Today |
| --- | --- |
| A banner of its own, 189 lines | The one notice of the app (`ui/DeleteFlow.qml`), which already handles small windows, large text, right-to-left, the screen reader and the order of Tab |
| A "restoring" state with Cancel, which could also close the tab of the photo that was opened | E4: "Opening NAME… Press Esc to cancel." |
| A check whether each folder is there, on the shared thread pool, where a dead share could hold it up | E4: a tab whose folder is gone says so and offers Retry |
| A file that remembers a dismissed offer | Not needed: the first saved place of the new session replaces the old tabs |
| A search through the arguments and the settings folder for a reset | `app/main.cpp` passes the name of the file on |
| Ctrl+Shift+R | No default key, as for "Show files kept after an interruption". The command list and a custom shortcut reach it. |

## How it works

- `src/app/restore_offer.*` holds the tabs that the engine reports as left by a crash, and says when they may be offered: something was opened on purpose, and the view is at rest. It asks no drive.
- `addTabs()` in `viewer_controller.cpp` puts them beside the open ones and then uses `activateTab()`, so a restore is a switch to another tab and nothing else. It returns what has no room.
- `ui/WorkspaceRestore.qml` has the words and the command.
- A notice can now be one that can wait (`canWait` in `DeleteFlow.qml`). Every other notice that stays goes before it, and it isn't shown where it would cover the buttons of a failed photo, the empty state or the grid's message (`noticeTop`). It comes when there is room. All other notices behave as before.

## Photos and ratings

- Marks that wait to be saved are in the sidecar service and don't depend on a tab. A test holds the write, restores, and then finds the rating in the file.
- What was opened keeps its tab and its photo. A photo that is opened while a restored tab is on its way wins.
- Nothing here writes or deletes a file besides the settings that hold the window's place.

## Does the tab list block other work?

No. The whole restore needed one function of 25 lines beside `activateTab()`, and no change to how tabs are kept, saved or switched. So TAB-LIST-EXTRACT can stay in 1.1. What argues for it later is only the size of `viewer_controller.cpp`.

## Tests

Fail-before is one patch with a fault for each test. It is applied in the run `b9-03f682e0-faults`.

| Test | Must be red with the faults, because |
| --- | --- |
| `restore_offer` `theTabsComeBesideWhatWasOpened` | the offer doesn't wait for the photo |
| `thereIsNothingToOffer`, all rows but "the first start" | each condition is taken out |
| `aDamagedRecordIsNotOffered` | the read-only record is passed on |
| `halfARecordOffersOnePlace` | the folder isn't taken from the photo |
| `aFolderThatIsGoneKeepsItsTab` | such tabs are left out |
| `whatHasNoRoomIsKept` | no place is kept for the active tab |
| `anEmptyWindowTakesTheTabs` | the empty tab stays |
| `aPhotoThatIsOpenedMeanwhileWins` | the restore comes a second time, late |
| `aResetNamesTheFile` | the whole path is passed on |
| `restore_ui` `itAsksAndTheKeyboardAnswers`, `whatMattersMoreGoesFirst` | the notice takes the keyboard |
| `afterClosingTheCommandStillRestores` | closing restores |
| `itSaysWhatHasNoRoom` | the notice doesn't come back for what has no room |
| `itEndsAComparisonAsAnyTabDoes` | a switch of tabs leaves the comparison open |
| `aMarkThatWaitsIsStillSaved` | the restore takes the stars off |
| `itLiesOverNothing`, the small rows; `itWaitsUntilThereIsRoom` | the notice doesn't look what it covers |
| `aStartWithoutTheSettingsSaysSo` | safe mode says nothing |

"The first start" is a control and stays green. Without the faults, the whole run must be green: `restore_offer`, `restore_ui`, and the tests of recovery, tabs, commands, notices, kept files, comparing, culling, the grid and translations.

`itLiesOverNothing` covers 1180x780 and 540x360, each at 100 % and 200 % text, left-to-right, right-to-left, dark and high contrast, over a photo, a photo that can't be opened, an empty folder and the grid of an empty folder.

## Files

`git diff --name-only caf9d0af` names 18 files and this document. Outside the packet's own files: `ui/Main.qml` (the instance, `noticeTop`, the reason when the command can't run), `ui/DeleteFlow.qml` (`canWait`), `ui/PhotoGrid.qml` (`stateEnd`), `ui/CompareFlow.qml` (the command works while comparing), `app/main.cpp` (the name of the file after a reset), `include/glancelot/viewer_controller.hpp` (`workspaceRestore()`, granted in November), one line in `CMakeLists.txt`, and `docs/SUPPORTED-CAPABILITIES.md`. The empty state, the rating bar and the metadata inspector are untouched.

## Decisions taken

- **The notice, not a banner.** One place for messages, and no second surface that can cover something.
- **The offer comes after the photo.** Somebody who double-clicked a photo wants that first.
- **Tabs are added, never replaced.** What is open may be why the app was started.
- **Every tab is brought, also one whose folder is gone.** A drive that is unplugged now may be back in a minute.
- **The words are "tabs", not "workspace".** The app already uses "workspace" for layouts of panes.
- **Not in the sheet of shortcuts.** The command has no key, and there is something to restore only after a crash.

## Limits

- Somebody who ignores the offer and closes the window loses it, because the engine keeps one saved place for each window, and the new one has replaced it. Keeping more would change the engine's record.
- Not checked on Windows, with a screen reader, or after a real crash on a real drive. The plan for the Windows machine covers the tests only.
- The ui-design-skills: `application-interface-design` was read in part, after the first version of the QML. The result follows its rules for messages that don't block.

## Open questions for the lead

None that block.
