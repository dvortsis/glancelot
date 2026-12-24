# DIAG-OPEN-FOLDER handoff: open the folder with the log and crash files (PR 96)

| | |
| --- | --- |
| Branch | `claude/diag-open-folder`, not stacked |
| Base | `98fa2dcccabc80116ae14548e2b4ce872b60bd51` (`main`) |
| First commit, which the hosted results below ran on | `036e6c63` |
| Later commits | The test, one moved line in `CMakeLists.txt` and this document. No change to shipped code |

## What it does

The command **Open diagnostics folder** has no default shortcut. It is in the command list (Settings, Controls) and in a new "Help" card of the shortcut sheet.

| Folder | What the user gets |
| --- | --- |
| Holds a log or crash file | The file manager opens it |
| Missing, empty, or only empty lock files | "Nothing has been recorded. Glancelot writes a log only after a warning or a crash." The folder isn't created |
| Can't be listed, or no file manager starts | "Glancelot couldn't open the folder with the log and crash files. You can open it yourself:" and the path, which can be selected and copied |

The Docker version has neither a file manager nor `xdg-open`, so with something recorded its users get the last row, with `/config/diagnostics`.

The path comes from the app's running diagnostics session (`glancelot::diagnostics::folder()`), not from the variable for the decoder. Looking and opening run on a worker. The opener is the existing `PlatformIntegration::revealInFileManager()`, which starts the file manager directly, without a shell.

## Files

| File | Grant |
| --- | --- |
| `src/app/command_registry.cpp` | Own block |
| `ui/ShortcutCheatSheet.qml` | The component that owns Help |
| `src/app/diagnostics.{hpp,cpp}`, new `src/app/diagnostics_folder.{hpp,cpp}` | Service call beside the diagnostics code |
| `tests/diagnostics_folder_ui_tests.cpp`, `cmake/DiagnosticsFolderTests.cmake`, one line in `CMakeLists.txt` | Test, its cmake file and the include. The cmake file also adds the service to the app |
| `translations/glancelot_en_XA.ts` | Four new texts |
| `docs/DIAGNOSTICS.md` | One paragraph of two sentences, the second about Docker |

## Results

Windows, this PC, offscreen, with the final test:

```
1/1 Test #72: diagnostics_folder_ui ............   Passed   20.53 sec
Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 20428ms
```

An earlier local run of `036e6c63` failed one check, `height < 300`: the test read the height of the message before its first layout. The test now waits for it.

Hosted run 51502219511 on `036e6c63`:

- Windows `viewer`: 83 of 83 passed, among them `diagnostics_folder_ui`, `diagnostics`, `shortcuts_help`, `command_handlers_ui`, `command_routing`, `translation_coverage_ui`, `literal_text_ui` and `build_info`.
- `linux-viewer`: 81 of 82 passed, `diagnostics_folder_ui` among them. `failed_open_ui` failed twice, in `largePhotosOpenReloadAndFollowEachOther`. The same test case fails on `main` at the base (run 51491616238), and PR 84 is open for that race. This packet doesn't touch that code.

Hosted run 51535725697 on `2911a46a`: `linux-viewer` passed. The push of this document replaced its Windows job.

## Fail-before evidence

On this PC, one change at a time, restored afterwards:

| Change | Failures |
| --- | --- |
| Command, handler and Help entry as on the base | All 12 cases that use the command or Help, in two runs because each case waits out its deadline |
| Empty lock files count as content | `emptyFolderSaysNothingRecorded(only lock files)` |
| The folder is created | `missingFolderSaysNothingRecordedAndIsNotCreated` |
| Result of the opener ignored | `aFailureNamesTheFolder` |
| A folder that can't be listed counts as empty | `aFolderThatCannotBeReadIsNotCalledEmpty` |
| Opening on the window's thread | `aSlowOpenerDoesNotHoldTheWindow` |
| A second call while one runs isn't ignored | `aSlowOpenerDoesNotHoldTheWindow` |
| Message kept after closing | `theMessageIsModalAndHelpComesBack` |
| Focus not on "Done" | `theMessageIsModalAndHelpComesBack` |
| Message at the full size of the sheet | `theMessageIsModalAndHelpComesBack` |
| Sheet left out of the window's modal state | `theMessageIsModalAndHelpComesBack` |
| Only the Help entry missing | `helpListsIt` |
| Folder taken from the decoder's variable | `theFolderIsTheOneOfTheAppsSession` |

The base has no `folder()`, so `theFolderIsTheOneOfTheAppsSession` is shown to fail with the last row only.

One check was taken out after this: that an arrow key doesn't change the photo behind the message. It also passed with the sheet outside the modal state, so it could not fail.

## Decisions taken

- **The message is shown by the Help sheet itself**, which then holds only the message. A dialog of its own would not be part of `modalOpen` in `ui/Main.qml`, which this packet may not edit, and that property is what stops the slideshow behind a dialog and hides the short notices. The short notice at the bottom of the window was the other choice, but it disappears after 5 seconds, too soon to copy a path.
- **No default shortcut**, as for other rare commands.
- **The new texts are translatable**, the rest of the sheet isn't yet.
- **The include line isn't next to the one for the diagnostics tests**, because `main` has a new line there and the two would conflict.

## Not verified

- A real file manager: no test opens one. On Linux, `xdg-open` counts as success once it has started, even if it then finds no program for folders.
- The Docker version itself. What it shows follows from the packages in the `Dockerfile` and from the test with a failing opener.
- The look on a real screen. The layout was checked in one offscreen picture, without fonts.

## Open questions for the lead

None.

**PR 95 (CHEATSHEET-LABELS) conflicts with this one** in the footer of `ui/ShortcutCheatSheet.qml`. Whoever lands second keeps both sides:

- Icon: `visible: !dialog.showsMessage && footer.showsHint`.
- "Customize" button: `visible: !dialog.showsMessage` in addition to the lines of PR 95.
- "Done" button: `id: doneButton`, one `objectName` (this packet's test looks for `shortcutSheetDone`), and the text of this packet.

PR 95 takes the names from the command registry, so the `label` of the two new entries then has no use and can go. There is no conflict with `main`, `lead/integrate-11` or `claude/command-list-enter`.
