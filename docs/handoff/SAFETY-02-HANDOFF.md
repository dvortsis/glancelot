# SAFETY-02 handoff: literal file text, an offline QML engine, full program paths and parser caps

- **Branch:** `claude/safety-02`
- **PR:** [dvortsis/glancelot#36](https://github.com/dvortsis/glancelot/pull/36)
- **Base:** cut from `e89400e` (`lead/integrate-gate-safety`). `main` at `c26891d` was merged in after PR 34 landed, and the PR now targets `main`.
- **Code tip:** `2cf9edf`. `107fd4d` holds parts 1 to 4, and `2cf9edf` adds the parser caps (part 5). This handoff is the next commit and changes no code.
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022.

## What the change guarantees

### 1. Text is shown character for character

- All 156 `Text` and `Label` elements in `ui/` set `textFormat: Text.PlainText`. Inline components (`Caption`, `FieldLabel`, `BarLabel`, `SectionLabel`, `Note`) set it once, in their definition.
- `ToolTip.text` draws in a tooltip that Qt creates once per engine and shares between all windows. One line in `ui/Main.qml` makes it literal.
- Qt's own controls (`Button`, `MenuItem`, `ItemDelegate`, `TabButton`, `CheckBox`, `GroupBox`, `ToolTip`, `Dialog` titles and text-field placeholders) draw labels in automatic format. This was checked on Qt 6.8.3, not assumed. Every control in `ui/` that can show changing text replaces that label with one of ours.
- C++ draws text with `QPainter::drawText` only (display-identify overlay, presentation overlay). It never interprets markup.
- No string relied on markup. The one string with a line break (`MonitorSettings.qml`, display details) uses `\n`, which plain text keeps.

**Cross-check against the lead's list of text surfaces.** The list has 140 entries. 112 are drawn by a `Text`, a `Label`, a tooltip or one of our controls, and are covered. That includes metadata labels and "Copied" feedback, everything `viewer.status` reaches, notices, export and settings messages, combo boxes, menus, tabs and breadcrumbs. Left alone:

- 12 text fields and filter inputs, and 2 native window titles. These always show plain text.
- 14 strings that only assistive technology receives. Nothing draws them.
- Parts of 3 covered entries:
  - the palette search placeholder, a fixed caption with a number (Qt has no property for its format, and the source check rejects any other kind of placeholder);
  - the seven rows of the favourites menu, whose captions are fixed in the source (on the check's allow-list with that reason);
  - the native title of a detached pane's window.

The strings the list had not traced (settings import and export errors, output colour and routing status, file-operation and export error detail, the decoder's `error`) all end in literal labels, so their content no longer matters for formatting. The decoder's `error` is a fixed sentence, in three cases followed by the decoder's own error text.

### 2. Omissions fail a test

`tests/literal_text_ui_tests.cpp` (CTest `literal_text_ui`):

- `everyTextElementIsLiteral` parses every file under `ui/` and fails on a text element without `Text.PlainText`, any other format, a Qt control that keeps its built-in label, a bare `Dialog`, a submenu title, or a placeholder that is not fixed text. The message names the file and line and says how to fix it. **PRs 7, 16, 25 and 28 will need its advice for the elements they add.**
- `sourceCheckFindsOmissions` feeds the checker good and bad snippets, so the check itself is tested.
- `everyLiveLabelIsLiteral` walks the loaded window and catches labels Qt creates itself.
- `metadataAppearsLiterally`, `fileNamesAppearLiterally` and `tooltipsAppearLiterally` check the drawn result. The metadata case uses a generated PNG with a title field. Windows allows no `<` in a file name, so there the name is given to the grid cell directly; Linux uses a real file.

### 3. The QML engine loads nothing remote

`src/app/offline_engine.hpp`, installed by `installViewerContext`, so the app and the UI test harnesses run the same barrier.

| Route | Covered by |
|---|---|
| Any request over the network (`http`, `https` and so on), from any element, markup or script | The engine's network manager refuses every request before a connection is opened |
| Remote URL in `Image`, `Loader`, `FontLoader` or an import | Also refused when the engine resolves the URL |
| `file://host/share`, in any spelling, in those same places | Refused when the engine resolves the URL. The app's own folder is excepted, so an install on a share still starts |
| `file://host/share` in an image inside marked-up text | **Not covered by the engine.** Measured on Qt 6.8.3: Qt reads local-file URLs there itself, and the resolver is not called. Only the literal-text rule and its tests cover it |
| A mapped drive letter | Not covered. It looks like a local file, and the user connected it |

Opening photos from a network share does not use the engine. The decoder process opens them, and that code is unchanged.

### 4. Programs are started by full path

`src/app/system_programs.hpp`:

- `explorer.exe` comes from `GetSystemWindowsDirectoryW`, `powershell.exe` from `GetSystemDirectoryW`. If one is missing, the call returns false, as it did for a failed start.
- `wt.exe`, `xdg-open`, the Linux terminals and `$TERMINAL` are searched on `PATH`, but only in absolute folders. Relative and empty entries are skipped.
- Checked, no change needed: the decoder (`DecodeClient`, `ThumbnailService`) starts from the application folder, and `gdi32.dll` (`output_color.hpp`) loads from the system folder. There is no other process or shell start in `src/` or `app/`.

### 5. Parser caps

One file can use at most 256 TIFF directories, 16,384 directory entries and 4,096 metadata rows, counted over all its metadata blocks (`src/app/metadata_payload.hpp`). At a cap the parser keeps what it has read and stops, with no error. `metadata_safety` tests each cap below, at and above its limit by counts.

## Decisions taken

- **The caps sit well above ordinary files.** The parser reads the main, Exif and GPS directories and the next-page chain, which an existing limit already stops at 16 levels. It doesn't open MakerNotes, so they count as one entry. The values are a judgement, not a survey of camera files.
- **No new cap on the length of one value.** TIFF strings already stop at 4,096 bytes, and other text can't be longer than the 256 KiB the parser reads. A shorter limit would cut legitimate long text, such as generation settings in PNG files.

- **`wt.exe` still comes from `PATH`.** It is a per-user app alias or a portable install, so no Windows API names its folder. Alternative: only the known alias folder, which would drop portable installs.
- **A bare `$TERMINAL` is resolved through the same search**, and one that is not found is skipped. Before, it was tried and failed.
- **The barrier is header-only and lives in `installViewerContext`**, which needs no root CMake change and puts every harness behind it.
- **The favourites rows went on the allow-list** rather than getting new label items, which could have shifted their look.

## Deferred

- **Qt's own file dialog**, used on Linux when no native dialog exists, draws file names with Qt's labels. We can't set their format. A file name can't contain `/`, and network requests are refused.

## Open questions for the lead

None.

## Files changed (grant check)

```
$ git diff --name-only origin/main...HEAD
cmake/SafetyTests.cmake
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
docs/handoff/SAFETY-02-HANDOFF.md
```

No root CMake, `include/glancelot/*`, workflow or lead script. `ui/` changes are `textFormat` lines only, including the tooltip line in `Main.qml`. No UI string changed, so `translations/glancelot_en_XA.ts` is untouched. The three existing test files changed because the expected program names are now full paths. UI skills read: application-interface-design and typography-ui.

## Fail-before evidence

Each run reverted only the part named and left the tests as they are. Excerpts, Windows:

**`ui/` taken from `main`:**

```
FAIL!  : LiteralTextUiTests::everyTextElementIsLiteral() 'problems.isEmpty()' returned FALSE.
FAIL!  : LiteralTextUiTests::metadataAppearsLiterally() 'drawnLiterally(item, text)' returned FALSE. (QQuickText)
FAIL!  : LiteralTextUiTests::fileNamesAppearLiterally() 'drawnLiterally(item, name)' returned FALSE.
FAIL!  : LiteralTextUiTests::tooltipsAppearLiterally() 'drawnLiterally(label, tagged)' returned FALSE.
FAIL!  : LiteralTextUiTests::everyLiveLabelIsLiteral() 'problems.isEmpty()' returned FALSE.
Totals: 51 passed, 5 failed, 0 skipped
```

**Barrier not installed by `installViewerContext`:**

```
FAIL!  : LiteralTextUiTests::applicationEngineRefusesRemoteUrls() Compared pointers are not the same
Totals: 55 passed, 1 failed, 0 skipped
```

**Bare program names, unfiltered `PATH`, no check for a missing program:**

```
FAIL!  : TerminalLaunchTests::windowsSkipsMissingPrograms()
FAIL!  : TerminalLaunchTests::onlyAbsoluteSearchFoldersAreUsed() Compared lists have different sizes.
FAIL!  : TerminalLaunchTests::currentFolderIsNeverSearched() Compared values are not the same
FAIL!  : TerminalLaunchTests::systemProgramsAreFullPaths()
FAIL!  : TerminalLaunchTests::powershellOpensInTheFolder(plain)
FAIL!  : TerminalLaunchTests::powershellOpensInTheFolder(brackets)
FAIL!  : TerminalLaunchTests::powershellOpensInTheFolder(typographic quote)
Totals: 42 passed, 7 failed, 0 skipped
```

`platform_integration` failed in the same run. Only its CTest result was kept, not the names of the failing cases.

**Parser caps, each check removed in turn (`metadata_safety`):**

```
directories: FAIL!  : MetadataSafetyTests::directoryCap(above)               39 passed, 1 failed
entries:     FAIL!  : MetadataSafetyTests::entryCap(above)
             FAIL!  : MetadataSafetyTests::entryCapCountsTheWholeFile()      38 passed, 2 failed
rows:        FAIL!  : MetadataSafetyTests::itemCap(tiff 4097)
             FAIL!  : MetadataSafetyTests::itemCap(png text 4097)
             FAIL!  : MetadataSafetyTests::itemCap(iptc 4097)
             FAIL!  : MetadataSafetyTests::itemCap(xmp 4097)                 36 passed, 4 failed
```

The rows below and at each cap pass with and without it.

**The other new cases:**

- `engineOpensNoConnection` installs the barrier itself. Its first row runs without it and requires the 127.0.0.1 listener to be reached, which shows that the listener would notice a connection.
- `urlDecisions`: the backslash row failed on Linux CI before `e4b2136` fixed it. The other rows were not run against a broken version.
- `sourceCheckFindsOmissions` tests the checker itself: 19 of its rows must be reported.
- `localImagesStillLoad` is a regression guard: it passes with and without the barrier.

## Test output

Windows, `build-claude-safety-02`, in a build slot, at 107fd4d:

```
 1/16 viewer_acceptance ................   Passed   16.37 sec
 2/16 pathbar_ui .......................   Passed   10.20 sec
 3/16 platform_integration .............   Passed    0.90 sec
 4/16 fs_watch_ui ......................   Passed    5.50 sec
 5/16 shortcuts_help ...................   Passed    0.99 sec
 6/16 metadata .........................   Passed    0.18 sec
 7/16 monitor_customization_ui .........   Passed   96.88 sec
 8/16 translation_coverage_ui ..........   Passed   32.99 sec
 9/16 layout_presets_ui ................   Passed   60.88 sec
10/16 command_handlers_ui ..............   Passed  100.98 sec
11/16 reference_pin ....................   Passed   59.62 sec
12/16 export_ui ........................   Passed   61.01 sec
13/16 stack_confirm_ui .................   Passed  234.83 sec
14/16 metadata_safety ..................   Passed    0.08 sec
15/16 platform_terminal_launch .........   Passed    3.76 sec
16/16 literal_text_ui ..................   Passed   11.87 sec
100% tests passed out of 16
```

The built `glancelot.exe` (offscreen) also opened the same generated PNG from a local path and from this computer's own share on 127.0.0.1. Both runs exited 0 and drew the image.

`literal_text_ui` took over 50 s and failed on earlier commits because the metadata pane is hidden in a fresh profile, so its case waited for the timeout. The test now shows the pane.

With the parser caps (`2cf9edf`), Windows:

```
metadata_safety_tests   Totals: 40 passed, 0 failed, 0 skipped
metadata_tests          Totals: 13 passed, 0 failed, 0 skipped
```

Hosted run 50988755409 on `107fd4d`, full suites:

```
linux-viewer   100% tests passed, 0 tests failed out of 58
viewer         100% tests passed, 0 tests failed out of 59   (folder_grid failed once, then passed on the job's retry)
```

`folder_grid` is on the repository's list of budget tests that can flake. The cause of the first failure was not looked into. The hosted run for the parser caps starts with this push; its result is on the PR.

## Unverified

- The look on a physical display. Widths, elision and wrapping should not change for ordinary text, because Qt already drew text without markup as plain text, but nobody compared screenshots.
- Explorer, Windows Terminal and the Linux launchers were not opened for real. The tests capture the launch, except for PowerShell, which one test really starts.
- `file://host` URLs were checked through the engine's own decision only. No other computer was contacted.
- The full gate and, on this PC, `folder_grid` and `input_ui`.
