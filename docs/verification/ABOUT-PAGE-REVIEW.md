# ABOUT-PAGE review: PR 121

**Verdict: APPROVED at `3118d388f33127ebb3cd7bdd76fa276c89423713`.** Both findings and all notes for the author are fixed. For both findings, and for every change I tried, a test fails without the fix. Windows and the complete Docker build are unverified until the gate. See "Confirmation of the fixes".

**First round, at `ee5f005f`: CHANGES REQUIRED.** Two small faults: searching the settings for "viewer", "photo" or "local" now leads to an empty About page, and a held Enter key opens one browser tab per key repeat. The rest is sound: nothing touches the network by itself, the copied details name nobody, and the license texts work at every size.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this packet.
- **Reviewed:** `git diff e252d4f1...ee5f005f` on `claude/about-page`. The merge of `main` (`1bd1e431`) equals the automatic merge, without a resolution of its own.
- **Environment:** own worktree and build, Windows 11, MSVC 2022, Qt 6.8.3, Release, off screen with the software renderer, in a build slot on the performance cores. The only local change was the include line for `CMakeLists.txt` from the handoff.
- **Stopped early:** the user moved all test runs away from this PC during the review. The verdict rests only on runs that were finished on `ee5f005f`. What didn't run then is under "Still to run after the first round".
- **The look:** the user judges it, and the lead reports that the user approved it. This review covers only clear faults.
- **UI skills used:** design-review, application-interface-design.

## Confirmation of the fixes

Reviewed: `git diff 59342172 3118d388`, the same reviewer. The merge of batch 16 (`59342172`, with `456c1878`) equals the automatic merge, without a resolution of its own. `3118d388` also merges into `main` at `aa60bcec` without a conflict.

| Point | Fix | Confirmed |
| --- | --- | --- |
| B-1, empty page in the search | The first block has the words "version local-first photo viewer", and the section asks the page instead of having words of its own. So the list and the page can't disagree. A translated name of the section now finds the whole page, too | Yes |
| M-1, held Enter | `ignoreKeyRepeat` on the web links and the support button. Return, Enter and Space open one page per press | Yes |
| Note 1, login name | Names that belong to the expected details are left out. The check passes with the user `ubuntu` on Ubuntu and still finds the computer's name | Yes |
| Note 2, time limit | 300 s. The program takes 20 s on Linux | Yes |
| Note 3, surviving mutations | All four are caught now | Yes |
| Note 4, frame of batch 16 | `initialFocus` and `preferredWidth`. Size, Escape and the press outside stay the same, by reading | Yes |

A double-click still opens a link twice. That is the author's choice, as on a web page.

### Linux

One run of `3118d388` on the Linux test machine, in a container without network, with the include line for `CMakeLists.txt`. A script in the same run made one change at a time and restored it. The computer's name was added behind a switch that is off in all other runs.

```text
ui_settings               9 passed, 0 failed, 0 skipped
shortcuts_help           11 passed, 0 failed, 0 skipped
translation_coverage_ui  10 passed, 0 failed, 0 skipped
layout_presets_ui        15 passed, 0 failed, 1 skipped (settingsPresetEvidence, only takes pictures)
command_routing           7 passed, 0 failed, 0 skipped
command_handlers_ui      35 passed, 0 failed, 0 skipped
high_contrast_ui         11 passed, 0 failed, 0 skipped
build_info               13 passed, 0 failed, 0 skipped
open_filter_ui            9 passed, 0 failed, 0 skipped
command_list_ui          16 passed, 0 failed, 0 skipped
dialog_frame_ui         168 passed, 0 failed, 0 skipped
about_page_ui            25 passed, 0 failed, 0 skipped
input_ui, only everyInteractiveControlIsNamedForAssistiveTechnology: passed
glancelot --version       runs; "commit: unknown", as this build had no Git
```

| Change | Caught by |
| --- | --- |
| New search words taken out | `theSearchFindsIt`: "viewer" isn't found |
| The old search condition back, without the new words | `theSearchFindsIt`: "viewer" is listed, and its page doesn't show the name |
| The section's name finds nothing on the page | `theSearchFindsIt` |
| `ignoreKeyRepeat` out of the web links | `aHeldKeyOpensOnePage`: 6 openings instead of 1 |
| `ignoreKeyRepeat` out of the support button | `aHeldKeyOpensOnePage`: 6 openings instead of 1 |
| The line for "about" out of `run()` | `theCommandOpensThePage`: the settings started to close |
| Late text of another request accepted | `theLicensesAreCompleteAndReadable`: shows "late" |
| Late text after closing accepted | `theLicensesAreCompleteAndReadable`: shows "late" |
| Text kept after closing | `theLicensesAreCompleteAndReadable`: still the license |
| `initialFocus` out of the text view | `theLicensesAreCompleteAndReadable`: no focus in the text |
| "Copied" never goes away | `theCopiedDetailsNameTheBuildAndNobody` |
| The computer's name in the details | `theCopiedDetailsNameTheBuildAndNobody` |

The same functions passed without a change, and two of them again after the last one was restored.

### Still open

- **Unverified until the Windows gate:** the fixes on Windows. The Windows runs below are for `ee5f005f`.
- **Unverified until a gate with Docker:** the complete `docker build`. It needs `COPY LICENSE THIRD_PARTY_NOTICES.md ./` in the `Dockerfile`, and the root `CMakeLists.txt` needs the include line. Both are the lead's, and without them `main` would be red or lack the page.
- **For the author or the lead, not blocking:** the handoff still says that the current code is not built and not tested. It should point to this section.
- Notes 5 and 6 below are still for the lead. "Not verified" at the end still holds, except for the Linux tests above.

## First round: blocking

### B-1. The settings search lists About and shows an empty page

**What.** `sectionMatches("about")` in `ui/SettingsDialog.qml:142` still searches "Glancelot local-first photo viewer". No block of the new page is shown for these words, because `ui/AboutPage.qml:22` gives the first block only "Glancelot" and "version". The heading is gone as well. A probe through the shipped `Main.qml`:

```text
"viewer"      section "about" listed true visible texts 0
"photo"       section "about" listed true visible texts 0
"local"       section "about" listed true visible texts 0
"local-first" section "about" listed true visible texts 0
"version"     section "about" listed true visible texts 15
"built"       section "about" listed true visible texts 11
```

The picture for "local" shows the selected section "About" and nothing beside it.

**Why it blocks.** It is a regression. On `main`, the note "A local-first photo viewer. ..." is searched with its own text, so it shows for these words (by reading; I didn't run `main`). `theSearchFindsIt` misses it, because it only tries words that have a block.

**Fix.** Give the first block a short list such as `"version local-first photo viewer"`, not the whole sentences, because the search also matches letters in order. Take the separate `rowMatches("About", ...)` out of `sectionMatches`, so that the list and the page can't disagree. In the test, for each of these words, check that at least one text of the page is visible when the section is listed. "early alpha" must stay unfound.

## First round: should be fixed in the same round

### M-1. A held Enter opens one browser tab per repeat

`WebRow` and the support button (`ui/AboutPage.qml:125` and `:269`) don't set `ignoreKeyRepeat`, so `UiButton` activates on every repeat. One press of Return and five repeats on "Support on Ko-fi":

```text
held Return: opened 6 times
double click: opened 2 times
```

A browser that starts slowly leaves the focus in Glancelot, so the repeats go on. An ordinary short press opens one tab.

**Fix.** `ignoreKeyRepeat: true` on both, and a test with `sendKey(..., true)`. With batch 16, `UiButton` covers Space in the same way. The double-click is a note: whether the second click should count is the author's choice.

## First round: notes, not blocking

1. **The privacy test depends on the login name.** `theCopiedDetailsNameTheBuildAndNobody` fails if the user or computer name is part of the system's name, although nothing leaks. With `USERNAME=Windows` it fails at line 221. The user `ubuntu` on Ubuntu would fail the same way (by reading). Leaving out names that `QSysInfo::prettyProductName()` contains is enough.
2. **The time limit is tight.** `about_page_ui` took 34 s here and has a `TIMEOUT` of 120. According to `scripts/performance-cores.ps1`, UI tests take about five times as long on slow cores, which would be too long. Similar tests have 200 to 700. It is one number, so it fits into the same round.
3. **Four mutations survive** (table below). The late text and the closed text are promises in the comments of `AboutTextView.qml`. For the first, `show("license")` followed at once by `show("notices")` works as a test: my probe with four quick requests ended with the right text. The line in `run()` is sensible, because closing the settings moves the focus to the photo, but no test needs it. The handoff's table says a change of this kind was caught, so that was another change than removing the line.
4. **After batch 16, use the frame's rule.** `AboutTextView` sets the focus in its own `onOpened`. `UiDialog` from DIALOG-FRAME has `initialFocus` for this, which also gives the focus back if the window behind takes it. The property doesn't exist on this base.
5. **For the lead: an edited `THIRD_PARTY_NOTICES.md` still counts as docs only** in `scripts/ci/pr_guard.py` and `scripts/lead-merge.ps1`, so it skips the builds. It is now compiled into the program, and `about_page_ui` reads it.
6. **For the lead:** I agree with the handoff's open question. Users can now read "This is a local development package ..." in the notices. That needs an answer before 1.0.

## What was checked and is in order

| Subject | Result |
| --- | --- |
| Offline | Only `AboutLinks::open()` opens addresses, and `git grep` finds no other `openUrl` in `ui`, `src` and `app`. The three addresses are https and compiled in, and QML passes only a name. No web view. |
| No browser | The page shows the address, selectable and with a copy button, in sight at 1280x800 and 540x360. |
| Privacy | Version, commit, kind, UTC time, Qt, and name and processor type of the system. No path, user or computer name. Copied only on a click. |
| Build facts | `--version` reports the reviewed commit and "local". The build time was already the next day in UTC, and the page showed the local day correctly. An unknown time is shown as it is, and an unknown commit says so. The day uses `SOURCE_DATE_EPOCH` through `cmake/Provenance*.cmake`, which this PR doesn't change. |
| Day in other languages | In 683 locales of Qt only three date formats keep the weekday (two of Mongolian, Uzbek in Arabic script). Harmless. |
| License texts | Nothing is read before a text is opened (0 loads after opening and closing the page). The license shows after 32 ms, the notices after 10 ms. At 540x360 and 200 % no line runs out, End reaches the last line, Tab goes between text and Close, Ctrl+A and Ctrl+C copy the whole text, Escape closes only the text and the focus returns to the row. Dark and light. A press outside closes only the text. |
| Other sections | `nav.forceLayout()` only creates buttons that are due anyway. The search condition and the line in `run()` concern About alone. Export, import and reset are unchanged. |
| Command | No default shortcut, so no conflict. |
| Catalog | All new texts are in the pseudo-locale. Labels of commands aren't translated anywhere in it, so "About Glancelot" is no exception. |
| Pictures | No cut-off or overlapping text and no poor contrast at 100 % and 200 %, dark and light. The same for Terracotta and high contrast at 100 %. By eye, not measured. |
| In the program itself | The generated files of the `glancelot` target list both QML files, both texts and the 128 px icons. |
| Batch 16 | `git merge-tree` of `456c1878` and `ee5f005f` has no conflict (tree `e50ac836`). By reading: the size of the settings and the label "Export settings...", which the test relies on, are the same, and the text view keeps Escape, the press outside and its size. |
| Docker | The two lines of the handoff are enough. Both files are at the root of the context, `.dockerignore` keeps them, `tools/platform/Dockerfile.package` copies them already, and the runtime image takes the finished program. The paths are relative to the source folder, so a build folder elsewhere works. By reading only. |
| Tests | No real browser: the fake opener is set before the first window. No fixed sleeps except the marked one for pictures. All deadlines are 10 s, apart from the shared `activate()`. Fonts come from the program and the locale is set. |

## Test runs on `ee5f005f`

```text
about_page_ui             Totals: 24 passed, 0 failed, 33587ms
build_info                Totals: 13 passed, 0 failed, 563ms
shortcuts_help            Passed    5.47 sec
translation_coverage_ui   Passed   32.20 sec
layout_presets_ui         Passed   55.11 sec
command_routing           Passed   10.72 sec
high_contrast_ui          Passed    7.25 sec
command_list_ui           Passed   66.15 sec
ui_settings               Passed    3.36 sec
100% tests passed out of 8 (ctest, without about_page_ui)
```

## Mutations

17 of my own, 13 caught. The same test functions passed without a mutation before the QML round.

| Mutation | Result |
| --- | --- |
| Every link row opens the repository | caught, `eachLinkOpensItsAddress` |
| Result of the browser call ignored | caught, `aBrowserThatDoesNotOpenLeavesTheAddress` |
| Ko-fi address with http | caught, `eachLinkOpensItsAddress` |
| An unknown name is passed on as an address | caught, `eachLinkOpensItsAddress` |
| Computer name in the details | caught, `theCopiedDetailsNameTheBuildAndNobody` |
| The command gets a default shortcut | caught, `theCommandOpensThePage` |
| The command opens another section | caught, `theCommandOpensThePage` |
| `nav.forceLayout()` taken out | caught, `theCommandOpensThePage` |
| The search ignores the page | caught, `theSearchFindsIt` |
| Text not wrapped | caught, `theLicensesAreCompleteAndReadable` |
| Closing the text also closes the settings | caught, `theLicensesAreCompleteAndReadable` |
| A link opens when it gets the focus | caught, `theKeyboardReachesEverythingInSight` |
| Month written in full | caught, `aboutShowsProvenance` |
| The line for "about" in `run()` taken out | **survives** `theCommandOpensThePage` |
| A late text of another request is accepted | **survives** `theLicensesAreCompleteAndReadable` |
| The text is kept after closing | **survives** `theLicensesAreCompleteAndReadable` |
| "Copied" never goes away | **survives** `theCopiedDetailsNameTheBuildAndNobody` |

## Still to run after the first round

Done since then, apart from the Windows and Docker parts: see "Confirmation of the fixes".

All of it belongs on the fixed head, because the fixes change these files. Every run needs the include line for the root `CMakeLists.txt` from the handoff (`include(cmake/AboutPageTests.cmake)`), or `about_page_ui` doesn't exist.

1. **The fixes:** program `about_page_ui_tests`, all functions. Then `theSearchFindsIt` with the new words taken out of `searchable.identity`, and the function that checks the held key twice: with `ignoreKeyRepeat` taken out of `WebRow`, and out of the support button. All three must fail.
2. **With batch 16:** `ctest -R "^(about_page_ui|dialog_frame_ui)$"` on a merge with `lead/integrate-16` (`456c1878`), or with `main` once it has landed. My build of this merge was stopped before it compiled anything.
3. **On Linux:** `ctest -R "^(about_page_ui|build_info|translation_coverage_ui|command_routing|command_list_ui|high_contrast_ui|ui_settings|shortcuts_help|layout_presets_ui)$"`.
4. **In Docker:** the complete `docker build`, with `COPY LICENSE THIRD_PARTY_NOTICES.md ./` after `COPY tools tools`.

## Not verified

- The complete Docker build.
- A real browser on any system, and what a Linux desktop reports when none is installed.
- A real screen reader, a graphics card, and display scales other than 100 %.
- The time that the page adds to the start of the program. By reading, it creates a few more hidden controls and asks for the system's name.
- Builds from a source archive and with `SOURCE_DATE_EPOCH`, by reading only.
