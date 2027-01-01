# OPEN-IN-FILE-MANAGER handoff

Written for: the lead and the fresh-context reviewer. Implementer: a Claude Code (Opus) subagent. It did not review this packet.

| | |
| --- | --- |
| Branch / PR | `claude/open-in-file-manager`, PR 137 (draft) |
| Base | `f58efe452957bd4f4b99822809d0f51bf7fff3ab` (batch 17). `main` at `5bcb9bdf` is merged in |
| Diff | `git diff origin/main...claude/open-in-file-manager` |
| Reviewed | `7a988531`, CHANGES REQUIRED (`docs/verification/OPEN-IN-FILE-MANAGER-REVIEW.md` on `claude/review-open-in-file-manager`); `8828eea1`, APPROVED by reading (`docs/verification/OPEN-IN-FILE-MANAGER-REVIEW-R2.md` on `claude/review-open-in-file-manager-r2`); `85000189`, CHANGES REQUIRED (last section of the same document) |
| Code tip | the runs on it are still to come, see "Tests" |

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
| R-3: a very long path accepts both answers | The printing run shows which one comes | |
| R-4: a file that has gone, at a very long path | Not changed: the answer is only yes or no, so the message names the length, which is true as well | |
| From the lead | `UICLSID` counts as a class too, for the folder that is opened | `nothingIsFollowedOrStarted` |
| F-1 and F-2, on `85000189` | The folder above a selected file is no longer looked at: the shell's item is the file that was asked for, and a photo isn't refused because of its folder. A name counts as a class only if a whole class ID follows, so a folder `Trip.{2019}` opens | `unusualNames`, `onlyTheItemThatWasAskedFor` |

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

Not run yet: the first run waits in the line of the Linux test machine. The numbers follow here.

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

- One line in the root `CMakeLists.txt`, after `AboutPageTests.cmake`: `include(cmake/OpenInFileManagerTests.cmake) # OPEN-IN-FILE-MANAGER`. Without it, the new program isn't built.
- `scripts/ci/pr_guard.py --base origin/main` finds nothing.

## Unverified

- **Windows, all of it.** Nothing was compiled there. A plan with the plain run, a run with the changes that must fail, and one that prints how the shell sees unusual items is with the lead.
- **Real windows.** Tests use stand-ins. By hand: a folder and a file whose names contain commas, the Desktop folder itself, a drive, a folder on a share, a link to a folder; and whether the new window comes to the front.
- **Long paths.** The disk is asked in the form that has no limit, but the shell gets the ordinary path. From about 260 characters on, the shell is expected to refuse it, and then the message says that the path is too long. The printing run shows where that begins.
- **Linux desktops.** `xdg-open` was a stand-in. Its exit code isn't looked at, as before.
