# ABOUT-PAGE handoff: a calm About page with version, links and support (PR 121)

| | |
| --- | --- |
| Branch | `claude/about-page`, not stacked |
| Base | `c24483a6e1` (`main`) |
| Tested code | `c854f8fa`. Later commits change only this document |

## Needs the lead before it builds

Two files that this packet may not edit need these lines. Without them the hosted builds of this branch are red or don't contain the page.

1. Root `CMakeLists.txt`, after `include(cmake/ShortcutsHelpUiTests.cmake) # CHEATSHEET-LABELS` and before `glancelot_attach_recovery_consumers()`:

   ```cmake
     include(cmake/AboutPageTests.cmake) # ABOUT-PAGE
   ```

2. `Dockerfile`, build stage, directly after `COPY tools tools` (line 28). The license texts are now compiled in, and CMake stops when the files are missing:

   ```dockerfile
   # Compiled into the program: Settings > About shows them.
   COPY LICENSE THIRD_PARTY_NOTICES.md ./
   ```

`.dockerignore` doesn't leave the two files out. `tools/platform/Dockerfile.package` copies them already. The packaged Windows build needs nothing new: the texts and the QML are inside the executable, there is no new library, and `scripts/build.ps1 -Package` still copies the two files beside it.

## What it does

Settings > About now starts with the app icon, name and version, one line about the program and one about privacy. Below are the build details with **Copy version details**, a list with **Source code**, **Report a problem**, **License** and **Third-party notices**, and an outlined **Support on Ko-fi** button. "Settings management" and "Type" follow below a line, unchanged.

- A web address opens in the default browser, and only on a click. The three addresses are fixed in `src/app/about_links.cpp`. QML passes only a name, so nothing else can be opened. The tooltip and the accessible description show the address.
- If the browser doesn't open, the page shows the address, which can be selected or copied.
- The license and the notices are in the program. They are read on another thread and shown as plain, selectable text in a view over the settings.
- The copied details are the version, full commit, build kind, exact UTC time, Qt version and operating system.
- The command **About Glancelot** has no default shortcut and opens the page.

## Files

| File | Grant |
| --- | --- |
| New `ui/AboutPage.qml`, `ui/AboutTextView.qml`, `src/app/about_links.{hpp,cpp}` | Granted |
| `ui/AboutBuildInfo.qml` | Granted: build day, Qt version, system |
| New `cmake/AboutPageTests.cmake`, `tests/about_page_ui_tests.cpp` | Granted |
| `ui/Main.qml` (one line), `src/app/command_registry.cpp` (own block) | Granted |
| `translations/glancelot_en_XA.ts` | Granted. `lupdate` isn't installed here, so a script updated the three contexts |
| `ui/SettingsDialog.qml` | The About block, and **two lines outside it**, below |
| `tests/build_info_ui_tests.cpp` | **Not in the first grant.** The lead asked for a readable build date with this test kept meaningful |

The two lines in `ui/SettingsDialog.qml` are the search condition of the section (`aboutPage.anyMatch()`), without which "license" or "donate" would not find the page, and one in `run()`. The command list is in the same dialog, and `run()` closes that dialog before it runs a command, so "About Glancelot" chosen there has to change the section instead.

`git merge-tree` of this branch with `claude/dialog-frame` at `ddb44194` has no conflict.

## Results

Windows, this PC, offscreen with the software renderer. The tests ran with line 1 above in the local `CMakeLists.txt`, which is not committed.

```
about_page_ui             24 passed, 0 failed, 25743ms
translation_coverage_ui   Passed   34.09 sec   (*)
command_routing           Passed   16.01 sec   (*)
open_filter_ui            Passed   18.29 sec   (*)
shortcuts_help            Passed    5.20 sec
layout_presets_ui         Passed   60.75 sec
command_handlers_ui       Passed  134.97 sec
high_contrast_ui          Passed   17.38 sec
build_info                Passed    1.78 sec
command_list_ui           Passed  110.27 sec
input_ui, only everyInteractiveControlIsNamedForAssistiveTechnology: passed
with the ui/ files of claude/dialog-frame ddb44194 merged in: about_page_ui 24 passed, 0 failed, 30557ms
```

(*) ran on `c434d956`. After it only a comment, the font condition of the license view and `about_page_ui_tests.cpp` changed.

The hosted jobs have not run on this branch, because every commit has `[skip ci]`.

## Fail-before evidence

On the base none of this exists. So each assertion was checked by breaking the finished code, one change at a time, and restoring it.

| Test | Changes that made it fail |
| --- | --- |
| `thePageSaysWhatThisIs` | name is not a heading; name wrong; version left out; build time raw again; exact time not in the description; Qt version wrong; system empty; a row hidden; failure shown from the start; "Copied" shown from the start; settings management above the page |
| `nothingOpensWithoutAClick` | opens when the page opens; opens on hover |
| `eachLinkOpensItsAddress` | row opens the wrong link; support opens the repository; tooltip lost; description lost; failure although it opened; source address wrong; support address wrong; opens an address that the caller gives |
| `aBrowserThatDoesNotOpenLeavesTheAddress` | failure ignored; failed address wrong; address not selectable; failure not scrolled into sight; copy address does nothing; failure stays after a success; failure stays for the next visit |
| `theCopiedDetailsNameTheBuildAndNobody` | copy does nothing; no confirmation; copies when the page opens; details without the commit; details with the computer's name |
| `theLicensesAreCompleteAndReadable` | shows the other text; title wrong; text as Markdown; text can be edited; text not selectable; no focus in the text; text has no name; long lines not wrapped; Page Down does nothing; End stops early; Home does nothing; typewriter font never; typewriter font always for the license; typewriter font for everything; view too narrow for the lines; unreadable text says nothing; license cut short |
| `theKeyboardReachesEverythingInSight` | Tab order: support first; focus not scrolled into sight; link is a button for a screen reader |
| `theCommandOpensThePage` | command does nothing; command list closes the settings; command has a shortcut |
| `theSearchFindsIt` | search does not look at the page; "donate" not found; search shows everything; section name shows nothing; search finds the page for anything |
| `nothingIsCutOff` | no narrow layout; row does not grow; paragraphs don't wrap; icons drawn out of sight; icons hidden in sight |
| `everyTextIsInThePseudoLocale` | a new text without its pseudo translation |

`build_info`, which now expects the day in three languages: the same check is still to be run.

The first round let three changes through, and they led to these fixes:

- No narrow layout, and rows that don't grow: `nothingIsCutOff` now also checks that no text in a row is broken or leaves the row.
- Typewriter font for the notices: the condition had no effect, because the lines of the notices never fit in that font. It is gone.

In the same round, removing the name of the license text crashed the test instead of failing it. The test now checks for this first.

## Decisions taken

- **No embedded page and no Ko-fi logo.** A web view would load a third-party page inside a program that says it sends nothing.
- **The name and version are the heading** of the section, instead of "About" above them.
- **Build day:** the long date of the user's language without the weekday and with a short month, in local time. Qt has no medium format of its own, and its short one is all digits.
- **License font:** the typewriter font is used when all lines fit. In a small window the GPL gets the usual font, because broken lines are harder to read than uneven centering. The notices always get the usual font, since they have whole paragraphs on one line.
- **Icons out of sight are hidden.** The software renderer, which the tests use, drew icons that were scrolled out of the page over the search field.
- **The copied details are in English** in every language, as they are meant for a bug report.
- **`shortcuts_help` expects exactly 39 rows**, so the new command isn't on the shortcut sheet.

## Not verified

- A real browser. No test opens one, on Windows, Linux or in Docker. On Linux, success may only mean that a helper program started.
- The look with a real graphics card and at display scales other than 100 %. The pictures come from the software renderer.
- A real screen reader. Roles, names, descriptions and the press action are checked through Qt's accessibility interface.
- Linux and the Docker image.
- The full suite, and `folder_grid`, which opens the settings too. Both were excluded for this session.

## Open questions for the lead

`THIRD_PARTY_NOTICES.md` line 13 says: "This is a local development package. Public-release source bundles, exact dependency notices and artwork licensing must be completed before external distribution." Users can now read that inside the program. Should it be settled before 1.0?
