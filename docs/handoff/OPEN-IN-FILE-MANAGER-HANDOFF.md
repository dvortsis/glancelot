# OPEN-IN-FILE-MANAGER handoff

Written for: the lead and the fresh-context reviewer. Implementer: a Claude Code (Opus) subagent. It did not review this packet.

| | |
| --- | --- |
| Branch / PR | `claude/open-in-file-manager`, PR 137 (draft) |
| Base | `f58efe452957bd4f4b99822809d0f51bf7fff3ab` (batch 17). `main` at `5bcb9bdf` is merged in |
| Diff | `git diff origin/main...claude/open-in-file-manager` |
| Reviewed | `7a988531`, CHANGES REQUIRED (`docs/verification/OPEN-IN-FILE-MANAGER-REVIEW.md` on `claude/review-open-in-file-manager`); `8828eea1`, APPROVED by reading (`docs/verification/OPEN-IN-FILE-MANAGER-REVIEW-R2.md` on `claude/review-open-in-file-manager-r2`); `85000189`, CHANGES REQUIRED, and `e1f833b0`, APPROVED by reading (last sections of the same document). `6a00972a` has had no review |
| Tested | `e1f833b0` on Linux, and on Windows within batch 18 (PR 139, `c2220012` and `2fe28c8e`) |
| After that | `6a00972a` (one Linux line removed) and the batch's test fix. Neither has run on this branch; the gate of the next batch covers them |

## What the person notices

- "Reveal in File Manager" and "Show in folder" open the right place when a folder or file name contains commas, `%`, `#`, `&`, quotes, a dash at the start or letters of any language.
- The window never waits. The message "Could not open file manager." comes when the system has answered, and not at all once another photo, folder or request is there.
- Something that leads elsewhere, such as a shortcut or an archive, is selected in its folder and not opened.

## How it works

`PlatformIntegration::revealInFileManager(path)` now returns a `QFuture<bool>` at once. `revealInFileManagerAndWait(path)` is the same on the calling thread, for callers that have a worker already (`DiagnosticsFolder`).

| | Before | Now |
| --- | --- | --- |
| Windows, folder | another program was started | `ShellExecuteExW` with the item's ID list, the verb "open" and the class "Folder" |
| Windows, file | `SHOpenFolderAndSelectItems`, with a fallback | `SHOpenFolderAndSelectItems`, no fallback |
| Windows, not a plain folder (link, archive, `name.{class}`) | opened | selected in the folder above it |
| Linux | `xdg-open <path>` | `xdg-open file:///...`, encoded by `QUrl` |
| Thread | the UI thread | a worker with its own COM apartment, one per request |

The shell opens or selects only the item that was asked for: its path has to be the requested one, or the same item in another spelling. If not, the answer is "no". A folder counts as plain if the disk says that it is a folder, the shell says "folder" and "file system" but neither "stream" nor "link", and neither its name nor its `desktop.ini` gives it the class of something else. `QFileInfo` isn't used for this on Windows, because it follows `.lnk` files.

One request runs and the newest one waits; the one it replaces is cancelled. A request that has run for 10 seconds no longer holds up the next. At most three such threads are left behind; with a fourth hanging too, a request is answered with "no". No thread is joined, so the program can end at any time. A thread ends with its request, so none keeps a COM apartment without handling its messages.

## After the review

| Finding | Change | Test |
| --- | --- | --- |
| The blocking one | Opens only the item that was asked for (`isItem()`). Beyond the finding, a folder's own class counts also when it is in its `desktop.ini` (`hasClass()`) | `onlyTheItemThatWasAskedFor`, `nothingIsFollowedOrStarted` (Windows) |
| N-1 | Not changed: on Linux the folder opens and the file isn't marked, as before. The lead keeps that for 1.1 | |
| N-2 | A path of 260 characters or more has a message of its own on Windows: "The path is too long for the file manager. Shorten the name of a folder above it, then try again." The catalogue has it | `theMessageSaysThatAPathIsTooLong`, `aVeryLongPath` |
| N-3 | The header says what happens to links on each system | |
| N-4 | A refused request counts as the newest one | `aRefusalIsTheNewestNews` |
| N-5 | A backslash and control characters | `unusualNames` (Linux) |

## After the second review

| Note | Change | Test (Windows) |
| --- | --- | --- |
| R-1: upper and lower case | The path is compared exactly; anything else is left to `equivalent()`, which asks the drive | `otherSpellings` |
| R-2: `desktop.ini` close to the length limit | Read in the form without a limit | `aClassCloseToTheLimit` |
| R-3: a very long path accepts both answers | The printing run shows that Windows opens the right item at every length tried, up to 406 characters. The test still accepts a refusal, because another drive may have no short names | `aVeryLongPath` |
| R-4: a file that has gone, at a very long path | Not changed: the answer is only yes or no, so the message names the length. The Windows run has shown since that the length often isn't the cause, see "Open questions for the lead" | |
| From the lead | `UICLSID` counts as a class too, for the folder that is opened | `nothingIsFollowedOrStarted` |
| F-1 and F-2, on `85000189` | The folder above a selected file is no longer looked at: the shell's item is the file that was asked for, and Glancelot doesn't refuse a photo because of its folder. If the shell gives no path for it, or another one, the answer is still "no". A name counts as a class only if a whole class ID follows, so a folder `Trip.{2019}` opens | `unusualNames`, `onlyTheItemThatWasAskedFor` |

## Decisions taken

| Decision | Alternatives |
| --- | --- |
| A future instead of a signal or a callback: a viewer that is gone hears nothing, and a replaced request is told apart from a failed one | A callback needs its own check of the receiver's life |
| Give up on a hanging request after 10 s; three left behind at most | Waiting for ever; no limit |
| "Moved on" means another photo, another folder or a newer request. The watcher's refreshes don't count | The navigation counter, which also changes in the background |
| A request that is still at work when the program ends is dropped | A short wait at the end, which a drive that is away would always use up |
| `DiagnosticsFolder` keeps its own worker and waits there. It already reads its folder there, and a "Show in folder" can't take its place | Through the queue, which could cancel it |
| On Linux the file isn't marked in its folder | The desktop's own service, through D-Bus: a new dependency |
| A link to a folder is selected, if the shell calls it a link, and not followed | Opening it |
| `detail::explorerProgram()` is gone; only a test still used it | |

## Tests

**Linux, `e1f833b0`** with the lead's `include` line:

```text
1/6 Test  #77: handed_paths .....................   Passed    0.02 sec
2/6 Test  #82: platform_terminal_launch .........   Passed    0.02 sec
3/6 Test  #19: platform_integration .............   Passed    1.04 sec
4/6 Test #107: open_in_file_manager_ui ..........   Passed    1.24 sec
5/6 Test  #84: diagnostics_folder_ui ............   Passed   14.09 sec
6/6 Test  #50: translation_coverage_ui ..........   Passed   21.30 sec
100% tests passed, 0 tests failed out of 6
1/1 Test #12: folder_grid ......................   Passed  206.26 sec
100% tests passed, 0 tests failed out of 1
```

**Windows, batch 18**, run by the lead. The first run is `c2220012`, the last line `2fe28c8e`. The batch's other tests are left out here:

```text
 1/13 Test  #12: folder_grid ......................   Passed  363.37 sec
 2/13 Test  #19: platform_integration .............***Failed    4.19 sec
 4/13 Test  #50: translation_coverage_ui ..........   Passed   35.46 sec
 5/13 Test  #78: handed_paths .....................   Passed    2.85 sec
 7/13 Test  #84: platform_terminal_launch .........   Passed    2.85 sec
 8/13 Test  #86: diagnostics_folder_ui ............   Passed   37.30 sec
13/13 Test #111: open_in_file_manager_ui ..........   Passed    3.84 sec
1/1 Test #19: platform_integration .............   Passed    3.11 sec
```

The red one: 57 of 59 passed, and `aVeryLongPath` failed for the folder and the file. Cause: from 260 characters on, the shell may answer with short names (`XXXXXX~1`), and the test compared the spelling. The right item was opened. The test now asks the drive whether it is the same item, and 59 of 59 pass. Lesson: compare files with `std::filesystem::equivalent`, not by the text of their paths, when the path comes from the system.

### Shown to fail

Each row takes one part of the change away. The control run without a fault passed.

| Taken away (Linux, `e1f833b0`) | Red test |
| --- | --- |
| The check for another photo, another folder, a newer request (three faults) | `aLateFailureIsNoNews`, the row of that name |
| Silence after a success | `successNeedsNoMessage` |
| The message after a failure; the worker (two faults) | `theWindowGoesOnAndHearsOfAFailure` |
| Giving up on a request that hangs | `aDriveThatHangsHoldsNobodyUpForever` |
| The newest request replaces the waiting one | `theNewestRequestTakesTheWaitingOnesPlace` |
| The limit for threads left behind | `theThreadsThatHangAreCounted` |
| Ending the program without waiting | `theProgramEndsWhileADriveHangs` |
| A refused request counts as the newest | `aRefusalIsTheNewestNews` |
| The URL; its full encoding (two faults) | `unusualNames`, `pathsWithSpacesAndUnicodeValidation` and others |
| The check that the item exists | `revealInvalidOrMissingPathReturnsFalse` |
| `revealInFileManagerAndWait` | `theWaitingWayDoesTheSame` |

A 16th fault, without the check for `//` at the start of a path, stayed green. The check never did anything, because the path is made absolute and clean before. `6a00972a` removes it and keeps the test `twoSlashesAtTheStartAreNoComputer`. The fault for that test, a path that isn't cleaned, was written but not run.

| Taken away (Windows, `c2220012`) | Red test |
| --- | --- |
| The shell call for folders | `revealOpensAFolder`, `unusualNames` |
| A failure is reported; no second way is tried (two faults) | `aFailureIsReportedAndNothingElseIsTried` |
| The look at the kind of item; at a folder's class; at `UICLSID` (three faults) | `nothingIsFollowedOrStarted` |
| The class "Folder" in the call | `revealOpensAFolder` |
| The right kind of apartment | `revealSelectsAFile`, `revealOpensAFolder` |
| The apartment is given back | `theCallersApartmentIsKept` |
| The call itself (two faults) | `revealSelectsAFile`, `unusualNames`, `nothingIsFollowedOrStarted` |
| The comparison with the item that was asked for | `onlyTheItemThatWasAskedFor` |
| A name counts only with a whole class ID | `unusualNames` |
| `desktop.ini` read in the form without a limit | `aClassCloseToTheLimit` |
| `equivalent()` for another spelling | `otherSpellings` |

All 15 failed as they must.

### Not shown to fail

These pass, but no fault was run for them: `theMessageSaysThatAPathIsTooLong`, `aViewerThatIsGoneHearsNothing`, `nothingToShowIsSaidAtOnce`, `twoSlashesAtTheStartAreNoComputer` (see above), the new comparison in `aVeryLongPath`, and the two changed lines in `tests/grid_ui_tests.cpp`.

## Grant check

`git diff --name-only origin/main...HEAD`. Outside the granted list:

| File | Why |
| --- | --- |
| `tests/platform_fixture_capture.hpp`, `tests/platform_integration_test_adapter.cpp` | The stand-ins of `platform_integration_tests.cpp`; without one for `ShellExecuteExW`, a test would open a real window |
| `tests/grid_ui_tests.cpp` | Two lines: the message for a missing path now comes later |
| `tests/terminal_launch_tests.cpp` | It named `explorerProgram()` |
| `include/glancelot/platform_integration.hpp`, `include/glancelot/viewer_controller.hpp` | Shared headers, confirmed by the lead |
| `src/app/viewer_controller.cpp` | One number in `Private` beside the granted function |

One text is new, and `translations/glancelot_en_XA.ts` has it.

## For the lead

- The `include` line in the root `CMakeLists.txt` is in batch 18. This branch doesn't have it, so the new program isn't built from this branch alone.
- Batch 18 has this branch up to `e1f833b0`. For the next batch: `6a00972a`, one file, not reviewed yet (`git diff e1f833b0 6a00972a`), and this handoff. The test fix is the same as in the batch.
- `scripts/ci/pr_guard.py --base origin/main` finds nothing.

## Open questions for the lead

- The message for a path of 260 characters or more says that the path is too long. Windows opened such paths in every try, so after a failure the cause may be another one, such as a file that has gone. My proposal is to say "Could not open file manager." at every length, and to drop the longer text. That changes a text the person sees, so it isn't done. The comment above `theMessageSaysThatAPathIsTooLong` goes with it. It doesn't hold up batch 18.

## Unverified

- **The last two commits** have not been built or run on this branch, see the table at the top.
- **Real windows.** Tests use stand-ins for the last call. By hand: a folder and a file whose names contain commas, the Desktop folder itself, a drive, a folder on a share, a link to a folder, a folder with view settings of its own; and whether the new window comes to the front.
- **Long paths.** The shell found the right item at up to 406 characters, on a drive that has short names. On a drive without them it may refuse, and then the message says that the path is too long.
- **Linux desktops.** `xdg-open` was a stand-in. Its exit code isn't looked at, as before.

What the shell said about the other items in the printing run fits the code: the Desktop and Documents folders, a drive, a share and a folder on it open as themselves, and links are called links. Only the item that was asked for is opened.
