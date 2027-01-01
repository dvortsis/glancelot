# ABOUT-PAGE handoff: a calm About page with version, links and support (PR 121)

| | |
| --- | --- |
| Branch | `claude/about-page`, not stacked |
| Base | `c24483a630931fa382208c3512e7c1d1549b88a4` (`main`) |
| Merged in | `e252d4f1f785ff877b306c9a6a729c793e884b06` (`main` with batch 15) and `456c18783cea1eeed451c55f80cd7fab02bb67b4` (`lead/integrate-16`), both at the lead's request and without conflicts |
| Current code | `8ff12a60bf805a86b51314aef00e784f7c0ea0f0`, with the fixes for the review. Built and tested on Linux at `3118d388`, with the two changes that the lead added: 13 of 13 and 10 of 10 programs passed. Since then also in the full gate of batch 17 on both systems (`docs/verification/INTEGRATE-17/README.md`) |
| Tested before the review | `6dae6a0a1b9d08622b73b487989dc6c57dad2fe6`, before batch 16 and the fixes |

## After the review

`docs/verification/ABOUT-PAGE-REVIEW.md` on `claude/review-about-page` (`f0e2c05d`) asked for changes. The fixes are `git diff 59342172..8ff12a60 -- cmake src ui tests`; `59342172` is the merge of batch 16. They were written after the user moved all builds and tests away from this PC, so nothing had compiled or run them when this was written. They have run since, see the table above.

| Point | Change |
| --- | --- |
| B-1, empty page for "viewer", "photo", "local" | The first block has the words "version local-first photo viewer". `sectionMatches` no longer has words of its own for the page. The page now takes the name of the section from the settings, so that a translated name also finds the whole page. `theSearchFindsIt` checks 28 searches for a text on the page |
| M-1, one browser tab per key repeat | `ignoreKeyRepeat: true` on the link rows and the support button. New test `aHeldKeyOpensOnePage`, for Return, Enter and Space |
| Note 1, login name | The privacy check leaves out names that are part of the expected details, such as "ubuntu" |
| Note 2, time limit | 300 s |
| Note 3, four surviving mutations | `theCommandOpensThePage` checks that the settings never start to close. `theLicensesAreCompleteAndReadable` sends a late text of another request, and one after closing, and checks that a closed view is empty. `theCopiedDetailsNameTheBuildAndNobody` waits for "Copied" to go away |
| Note 4, frame of batch 16 | The text view uses `initialFocus` and `preferredWidth`, and the placement of the frame. Its size is meant to be the same. It keeps its own `parent`, because `everyDialogHasAWindowFromTheStart` wants a window before the settings were ever open |

A double-click on a link still opens it twice. Each click is a press of its own, as on a web page.

The list of what was still to run on this code, with the two changes of the next section:

1. `about_page_ui` and `dialog_frame_ui`, all functions.
2. `ctest -R "^(build_info|translation_coverage_ui|command_routing|command_handlers_ui|command_list_ui|high_contrast_ui|ui_settings|shortcuts_help|layout_presets_ui|open_filter_ui)$"`, and `everyInteractiveControlIsNamedForAssistiveTechnology` of `input_ui`.
3. These changes, one at a time. Each must make the named test fail:

   | Change | Test |
   | --- | --- |
   | the new words out of `searchable.identity` | `theSearchFindsIt` |
   | the old `rowMatches("About", ...)` back in, without the new words | `theSearchFindsIt` |
   | `ignoreKeyRepeat` out of `WebRow` | `aHeldKeyOpensOnePage` |
   | `ignoreKeyRepeat` out of the support button | `aHeldKeyOpensOnePage` |
   | the line for "about" out of `run()` | `theCommandOpensThePage` |
   | `id !== view.textId` out of `onTextLoaded` | `theLicensesAreCompleteAndReadable` |
   | `!view.visible` out of `onTextLoaded` | `theLicensesAreCompleteAndReadable` |
   | `onClosed` out of the text view | `theLicensesAreCompleteAndReadable` |
   | `initialFocus` out of the text view | `theLicensesAreCompleteAndReadable` |
   | `copiedTimer` never started | `theCopiedDetailsNameTheBuildAndNobody` |
   | the computer's name in the details | `theCopiedDetailsNameTheBuildAndNobody` |

4. The complete `docker build`.

## Needs the lead before it builds

Two files that this packet may not edit need these lines. Without them the hosted builds of this branch are red or don't contain the page.

1. Root `CMakeLists.txt`, after `include(cmake/DialogFrameTests.cmake) # DIALOG-FRAME` and before `glancelot_attach_recovery_consumers()`:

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
| `ui/SettingsDialog.qml` | The About block, and **three changes outside it**, below |
| `tests/build_info_ui_tests.cpp` | **Not in the first grant.** The lead asked for a readable build date with this test kept meaningful |

The changes outside the block in `ui/SettingsDialog.qml` are:

- The search condition of the section: `aboutPage.anyMatch()` instead of words of its own. The page decides what the search finds.
- One line in `run()`. The command list is in the same dialog, and `run()` closes that dialog before it runs a command, so "About Glancelot" chosen there has to change the section instead.
- `nav.forceLayout()` in `focusSection()`. See "A focus problem that was already there".

## Results before the review

These are for `6dae6a0a`, not for the current code. Windows, this PC, offscreen with the software renderer. The tests ran with line 1 above in the local `CMakeLists.txt`, which is not committed.

```
about_page_ui             24 passed, 0 failed, 26581ms
shortcuts_help            Passed    5.46 sec
translation_coverage_ui   Passed   30.71 sec
layout_presets_ui         Passed   65.25 sec
command_routing           Passed   18.91 sec
command_handlers_ui       Passed  107.02 sec
high_contrast_ui          Passed    7.93 sec
build_info                Passed    0.63 sec
open_filter_ui            Passed   19.96 sec
command_list_ui           Passed   96.15 sec
input_ui, only everyInteractiveControlIsNamedForAssistiveTechnology: passed
glancelot.exe             builds
```

An earlier state of this branch (`c854f8fa`) with the `ui/` files of `claude/dialog-frame` (`ddb44194`) merged in also passed `about_page_ui`, 24 of 24. The merge still has no conflict.

The hosted jobs have not run on this branch, because every commit has `[skip ci]`.

## Fail-before evidence

This is for `6dae6a0a` too. The review found that "command list closes the settings" below was another change than taking out the line in `run()`, which no test noticed. The new check is for that.

On the base none of this exists. So the assertions were checked by breaking the finished code, one change at a time, and restoring it. Checks of the test setup itself (a window exists, the catalog can be parsed, there are texts to compare) are left out.

| Test | Changes that made it fail |
| --- | --- |
| `thePageSaysWhatThisIs` | name is not a heading; name wrong; version left out; build time raw again; exact time not in the description; Qt version wrong; system empty; a row hidden; failure shown from the start; "Copied" shown from the start; settings management above the page; settings management gone |
| `nothingOpensWithoutAClick` | opens when the page opens; opens on hover |
| `eachLinkOpensItsAddress` | row opens the wrong link; support opens the repository; tooltip lost; description lost; failure although it opened; source address wrong; support address wrong; opens an address that the caller gives; gives out an address for any name |
| `aBrowserThatDoesNotOpenLeavesTheAddress` | failure ignored; failed address wrong; address not selectable; failure not scrolled into sight; copy address does nothing; failure stays after a success; failure stays for the next visit |
| `theCopiedDetailsNameTheBuildAndNobody` | copy does nothing; no confirmation; copies when the page opens; details without the commit; details with the computer's name; details with the folder of the program; details with another Windows path |
| `theLicensesAreCompleteAndReadable` | shows the other text; title wrong; text as Markdown; text can be edited; text not selectable; no focus in the text; text has no name; long lines not wrapped; Page Down does nothing; End stops early; Home does nothing; typewriter font never; typewriter font always for the license; typewriter font for everything; view too narrow for the lines; unreadable text says nothing; license cut short; Escape closes the settings too; Escape does not close the text; focus does not return to the row; text format chosen by content |
| `theKeyboardReachesEverythingInSight` | support button skipped by Tab; focus not scrolled into sight; link is a button for a screen reader; Return does nothing; press by a screen reader does nothing; a stop without visible focus; a control without a name; opens when the focus reaches it |
| `theCommandOpensThePage` | command does nothing; command list closes the settings; command has a shortcut; opens with the command; focus lost when the list has no buttons yet |
| `theSearchFindsIt` | search does not look at the page; "donate" not found; search shows everything; section name shows nothing; search finds the page for anything; details shown for any search; found for "early alpha" |
| `nothingIsCutOff` | no narrow layout; row does not grow; paragraphs don't wrap; icons drawn out of sight; icons hidden in sight; a paragraph wider than its place; a paragraph higher than its place; a text past the edge; icons missing |
| `everyTextIsInThePseudoLocale` | a new text without its pseudo translation |

`build_info` expects the day in three languages. It failed with the month written in full (en_US, de_DE), with the weekday left in (all three) and without the exact time in the description (all three).

The first round let three changes through, and they led to these fixes:

- No narrow layout, and rows that don't grow: `nothingIsCutOff` now also checks that no text in a row is broken or leaves the row.
- Typewriter font for the notices: the condition had no effect, because the lines of the notices never fit in that font. It is gone.

In the same round, removing the name of the license text crashed the test instead of failing it. The test now checks for this first.

The privacy check came after the comparison with the exact text, which failed first, so it could not be shown to fail. It now comes before it.

## A focus problem that was already there

`theCommandOpensThePage` failed once in a complete run on this PC and once more during a mutation run. Settings was open, but the section button didn't have the focus.

When Settings opens for the first time, its list of sections has no buttons yet. `openSection()` asks for the button a moment later, normally after the first layout. If that comes too early, there is no button, and the focus stays on the frame of the dialog without a message. This concerns every section, also on `main`.

A probe showed that the button is missing directly after `open()`. The failure itself didn't come back in 260 repeated runs, so that this was its cause is an inference. `focusSection()` now lays out the list first, as `revealHighlight()` does for the command list, and the test asks for the focus directly after opening. That check fails every time without the fix.

## Design review

Seen in offscreen pictures at 1280x800 and 540x360, at 100 % and 200 % text, in light and dark, and at 1280x800 also in the Terracotta family and in high contrast.

Fixed after the first pictures:

- Icons that were scrolled out of the page showed over the search field.
- The square app icon had hard corners beside the rounded controls.
- The note about a browser that didn't open could stay below the edge of a small window.

Good: the name is the first thing to read, the only filled area is the selected section, and the support button has the same weight as "Copy version details".

Left alone, because it belongs to the settings dialog and not to this page: at 540x360 and 200 % text the selected "About" tab is outside the visible part of the tab row, and icons don't grow with the text size.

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
- The current code: everything under "Still to run".
- Linux and the Docker image.
- The full suite, and `folder_grid`, which opens the settings too. Both were excluded for this session.

## Open questions for the lead

`THIRD_PARTY_NOTICES.md` line 13 says: "This is a local development package. Public-release source bundles, exact dependency notices and artwork licensing must be completed before external distribution." Users can now read that inside the program. Should it be settled before 1.0?
