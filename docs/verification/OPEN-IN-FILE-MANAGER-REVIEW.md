# OPEN-IN-FILE-MANAGER review: PR 137

**Verdict: CHANGES REQUIRED** at `7a988531b56d4116f0c06fc5bf0a04ef102594a9`. One finding was sent to the lead; it is small to fix. Nothing in the list below blocks.

- **Reviewer:** a fresh-context Opus subagent. I implemented none of this packet.
- **Reviewed:** `git diff f58efe452957bd4f4b99822809d0f51bf7fff3ab 7a988531b56d4116f0c06fc5bf0a04ef102594a9` (14 files).
- **By reading only.** I built and ran nothing. The packet had no Windows build and no test output yet.

## Findings

None of these blocks.

- **N-1: on Linux a file is not marked in its folder.** `src/app/platform_integration.cpp:80-87` opens the folder with `xdg-open` and an encoded file URL, as the header says. The desktop's `org.freedesktop.FileManager1` service could mark the file. The queue row doesn't ask for it, so this is a choice for the lead. The handoff should name it under "Decisions taken".
- **N-2: a very long path has no test.** The disk is asked in the form without a length limit (line 52), but the shell gets the ordinary path (line 59) and is expected to refuse it from about 260 characters on. The person then reads "Could not open file manager." and nothing else opens. A test row for a folder and a file at such a path should say what happens, whichever way it goes.
- **N-3: the header promises too much about links.** `include/glancelot/platform_integration.hpp:12-13` says that a link is selected in the folder above it. On Linux, line 83 opens a linked folder. On Windows it depends on whether the shell reports the item as a link. Limit the sentence to that. A check for `FILE_ATTRIBUTE_REPARSE_POINT` would not be better, because folders of cloud services can have it too.
- **N-4: a refused request doesn't count as the newest one.** `src/app/viewer_controller.cpp:2226-2237` raises `revealRequest` only when a request is passed on. If an earlier one is still at work and then fails, its message replaces the more useful one about a name that ends in a dot or a space. Raise the number at the start of the function.
- **N-5: two more names for the Linux table.** `unusualNames` has no backslash and no control character. By reading, `QUrl` encodes both.

## Before the gate

- The lead adds `include(cmake/OpenInFileManagerTests.cmake)` to the root `CMakeLists.txt`. Without it `open_in_file_manager_ui_tests` is neither built nor run.
- The handoff is not in the reviewed commit, so there is no `ctest` output and no evidence yet that the new checks fail without the change.
- The queue row says "agreed with the lead at the start" instead of naming files. The lead confirms the two shared headers, `platform_integration.hpp` and `viewer_controller.hpp`. The changes in `tests/grid_ui_tests.cpp` and `tests/terminal_launch_tests.cpp` only follow the changed behaviour and the removed helper.

## What I checked

| Question | Result |
| --- | --- |
| Is a file ever opened or started? | No path for it. On Windows a file is only selected, and a folder is opened with the verb of the class "Folder". On Linux only a folder is passed on |
| Percent signs, quotes, commas, spaces, leading dashes, other letters | Windows gets an item, not a text to take apart. Linux gets a URL that starts with `file:///` and is fully encoded; two slashes at the start become one |
| Shares, device paths, the long prefix, a dot or a space at the end | Drive and share paths go on. Device paths and the long prefix are not passed to the shell. A name that ends in a dot or a space is refused with its own message |
| COM | Started and ended on the thread that uses it, also when that is a caller's thread. Both item lists are freed before COM ends, on every way out |
| The window's thread | It only works on the text of the path. The disk, the shell and `xdg-open` are asked by a worker |
| The queue | One request runs and one waits. I followed the counters through a request that hangs, one that comes back late, a replaced one, a fourth one that hangs and a thread that can't be started, and found no way to lose or double an answer |
| The end of the program | No thread is joined and the queue is never destroyed. A viewer that is gone gets no answer |
| What the person sees | One plain message, only for the newest request that was passed on, and not after a move to another photo or folder. A file that has gone gives the same message |
| Several photos selected | One target, as before: the cursor's photo, or the first of the selection |
| The diagnostics folder | Waits on the worker it already had |
| Windows, by reading | I compared the calls and types with the Windows SDK headers and found no compile error. `shell32` and `ole32` are linked to the library and to the test program |
| Tests | Stand-ins take the place of the shell, `xdg-open` and the whole system, so no real window opens. No fixed sleep. Waiting deadlines are 10 s or more; the 50 ms in two tests is the queue's patience, not a deadline. Files are made only in folders of the test's own |
| Catalogue | No text changed; "Could not open file manager." is there |
| Queue file | Only the packet's own row |

## Unverified

- Everything on Windows: compiling, the tests, and how the shell reports links, archives and other unusual folders. The stand-ins ask the shell for a file system path. If it gives none for one of the rows of `nothingIsFollowedOrStarted`, that row fails without a fault in the app.
- Everything on Linux, including the encoded URL with a real desktop.
- Real windows: whether the new window comes to the front, a drive that is away, a share, and the end of the program while a request hangs.
