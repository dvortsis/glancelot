# SAFETY-02 handoff

- **Branch:** `claude/safety-02`
- **PR:** [dvortsis/glancelot#36](https://github.com/dvortsis/glancelot/pull/36)
- **Base:** `main`. The latest merge of `main` is `5fa6f64`, which brings in `abf09e9`.
- **Round 2:** `5fa6f64..7682495`, plus this handoff.
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022.

This document stays at the level of detail of the queue row until the PR merges.

## What the change does

1. **Plain text.** Every text element in `ui/`, the labels in our controls and the shared tooltip show text as plain text. The lead's list of text surfaces was checked entry by entry, including the elements that came with `main`.
2. **A check for omissions.** `literal_text_ui` reads every file under `ui/`, fails on a text element or built-in label without the setting, and says how to fix it. It also checks the live window, and it refuses element types that `ui/` doesn't use to load files.
3. **No network from the QML engine.** `src/app/offline_engine.hpp`, installed by `installViewerContext`, refuses every request and accepts only the app's own resources and local files. Opening photos from a share is unchanged, because the decoder process opens them.
4. **Full program paths.** Helper programs start by full path (`src/app/system_programs.hpp`). A missing program gives the existing failure.
5. **Parser caps.** `src/app/metadata_payload.hpp` holds the limits. At a limit the parser skips the block or stops, keeps the other metadata and shows no error.

## Decisions taken

- **The parser caps sit well above ordinary files.** A generated metadata block of 250 KiB, with 600 settings and more than 1,500 history entries, still gives all its rows. The values are a judgement, not a survey of camera files.
- **No new cap on the length of one value**, agreed with the lead: it would cut legitimate long text.
- **XMP text is decoded as Unicode**, as its specification requires, whatever encoding the block declares. A block with a document type declaration is skipped; XMP doesn't allow one.
- **`wt.exe` still comes from `PATH`**, limited to absolute folders, because no Windows API names its folder. A bare `$TERMINAL` uses the same search.
- **Seven menu rows with fixed captions** are on the check's allow-list instead of getting new label items.

## Deferred

- Qt's own file dialog, used on Linux when no native dialog exists, draws file names with Qt's labels, which we can't set.

## Open questions for the lead

None.

## Files changed (grant check)

```
$ git diff --name-only origin/main...HEAD
cmake/SafetyTests.cmake
docs/handoff/SAFETY-02-HANDOFF.md
src/app/metadata_parser.cpp
src/app/metadata_payload.hpp
src/app/offline_engine.hpp
src/app/platform_integration.cpp
src/app/system_programs.hpp
src/app/terminal_launch.hpp
src/app/viewer_context.hpp
tests/literal_text_ui_tests.cpp
tests/metadata_safety_tests.cpp
tests/platform_fixture_capture.hpp
tests/platform_integration_test_adapter.cpp
tests/platform_integration_tests.cpp
tests/terminal_launch_tests.cpp
ui/AboutBuildInfo.qml
ui/AnimationBar.qml
ui/CommandMenuItem.qml
ui/DeleteFlow.qml
ui/DetachedPaneHost.qml
ui/ExportDialog.qml
ui/Filmstrip.qml
ui/FolderTree.qml
ui/Main.qml
ui/MetadataHud.qml
ui/MonitorSettings.qml
ui/PaneArrangement.qml
ui/PhotoGrid.qml
ui/RenameFlow.qml
ui/SettingRow.qml
ui/SettingsDialog.qml
ui/ShortcutCheatSheet.qml
ui/ThemePicker.qml
ui/TransferHud.qml
ui/UiButton.qml
ui/UiComboBox.qml
ui/UiDialog.qml
ui/UiSwitch.qml
```

No root CMake, `include/glancelot/*`, workflow or lead script. `ui/` changes are `textFormat` lines only, including the tooltip line in `Main.qml`. No UI string changed, so `translations/glancelot_en_XA.ts` is untouched. UI skills read: application-interface-design and typography-ui.

## Fail-before evidence

Each run removed only the part named and kept the tests. Windows, failures by function:

| Part removed | Failing tests |
|---|---|
| Plain text in `ui/` (round 1) | `everyTextElementIsLiteral`, `metadataAppearsLiterally`, `fileNamesAppearLiterally`, `tooltipsAppearLiterally`, `everyLiveLabelIsLiteral` |
| Plain text in the elements from `main` | `everyTextElementIsLiteral`, `everyLiveLabelIsLiteral` |
| The barrier's installation | `applicationEngineRefusesRemoteUrls` |
| The round 2 URL check | `urlDecisions`, 7 rows |
| Full program paths | 5 functions of `platform_terminal_launch` (7 failures); `platform_integration` also failed, and its function names were not kept |
| Directory cap; its count over the whole file | `directoryCap`; `directoryCapCountsTheWholeFile` |
| Entry cap | `entryCap`, `entryCapCountsTheWholeFile` |
| Row cap | `itemCap`, 4 rows |
| All XMP limits | 20 failures in `metadata_safety` |
| Each XMP limit alone (5 limits) | 1 to 15 failures each |
| Each part of the markup reading (comments, CDATA, quotes) | 1 or 2 failures each |

The other new `urlDecisions` rows were refused before too; they guard against regressions. `engineOpensNoConnection` has a row without the barrier that must reach the 127.0.0.1 listener. `sourceCheckFindsOmissions` tests the check itself. `localImagesStillLoad` and `largeRealisticXmpIsRead` are regression guards.

## Test output

Windows, at `7682495`, on the performance cores:

```
metadata_safety_tests     Totals: 87 passed, 0 failed
metadata_tests            Totals: 13 passed, 0 failed
literal_text_ui_tests     Totals: 79 passed, 0 failed

viewer_acceptance ................   Passed   12.62 sec
platform_integration .............   Passed    1.15 sec
metadata .........................   Passed    0.23 sec
translation_coverage_ui ..........   Passed   25.88 sec
theme_contrast ...................   Passed    5.78 sec
high_contrast_ui .................   Passed    9.33 sec
build_info .......................   Passed    0.87 sec
metadata_safety ..................   Passed    0.79 sec
platform_terminal_launch .........   Passed    4.59 sec
literal_text_ui ..................   Passed   10.66 sec
100% tests passed out of 10
```

Round 1 (`d795ba0`): 16 of 16 targeted Windows tests passed on its code before the parser caps, and hosted run 51022461082 passed on Linux and Windows. The hosted run for round 2 is on the PR.

## Unverified

- Round 2 on Linux, until the hosted run finishes.
- The full gate and, on this PC, `folder_grid` and `input_ui`.
- The look on a physical display.
- Real launches of Explorer, Windows Terminal and the Linux programs. One test starts PowerShell.
- Another computer's network share, and starting the app from one.
