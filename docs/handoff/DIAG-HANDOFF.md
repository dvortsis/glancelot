# DIAG handoff: log categories, a local log and small crash files (PR 58)

| | |
| --- | --- |
| Branch | `claude/diag`, not stacked |
| Base | `1157ace1301de9da989f71bbabed902414387ce5` (`main`) |
| Round 1 code tip, which "Results", "Fail-before evidence" and "Cost" ran on | `45d4a968bb357957b5750948630e40e64d59bdd1` |
| Round 2 | `82696e3..44071d3`, see the next section. Later commits change this document only |
| Rules, limits and file contents | `docs/DIAGNOSTICS.md` |

## Round 2, after `docs/verification/DIAG-REVIEW.md`

| Review | Now |
| --- | --- |
| B1, N5: names in the log | `reducePaths()` no longer guesses. The text ends at the first path, address or drive. For anything else that shows a name (an extension, a relative path, percent-encoding) the whole text goes. It runs on the full message, line breaks included, before the cut |
| B2: crash address | Kept only inside a program file; the nested record pointer is always zero. The exception parameters keep the rule of the registers: program file, stack or below 65,536 |
| B3: two filters without a test | `programFilesAreNamedWithoutTheirFolder`, and a second thread with the private text in `crashFilesHoldNoPrivateData` |
| N1: a flooding decoder | 100 lines at once, then 10 a second, in each process. The same message within 10 s isn't repeated. One line gives the number left out, at most once a second. The decoder has its own log (2 files of 512 KiB) and the app keeps its 2 MiB, so the total is still 3 MiB |
| N2: a failed dump cost a good one | Written as `.tmp`, then renamed over the oldest in one step. The log names the file only then |
| N3: no crash line in a full log | Not changed: room is kept for the lines of several crashes, and now tested. After that, only an ordinary message moves the log on |
| N4: heap or loader lock held | Accepted by the lead: the process ends within about 5 s with the right code, and there is no file. In the document |
| N6: long paths on Linux | Such a file is named `long-path`; tested on Linux |

Decisions in this round:

- **Every extension with a letter in it counts as a name**, not only those in the app's list (`imageCategory`). That covers later formats by itself, and names of other files. The test still takes every format from the app's own function and runs eleven kinds of names through eight messages each.
- **A quote doesn't make a bare name's start certain.** An apostrophe can be part of the name, so the whole text goes there too.
- **`qrc:/...` files stay, with their line number,** when the file really is built into the running program. Without that, no interface error could be placed. Files next to the program are removed now.
- **`forLog()` gives `<path jpg>`**, without a dot, so the rest of the message stays.

Changes that still go unnoticed by the tests, and why there is no test:

- `SetThreadStackGuarantee`: the overflow tests pass without it, because the file is written on another thread. It is a reserve for smaller stacks.
- The check for a dump that is too large: with the check removed, the tests still find no file and no older one lost, because the unfinished file is dropped either way.
- The limit on the queue: the limit on lines now comes first. The queue's own limit only matters when the disk hangs.
- The cut at 1,000 characters: it guards size only, and runs after names are removed.

Results on Windows, at `44071d3`:

```
viewer_acceptance 15.98   thumbnails 9.23   format 0.22   recovery 16.93   recovery_startup 1.38   recovery_controller 19.77
recovery_process 56.04   build_info 1.18   literal_text_ui 27.25   decode_client 2.55   diagnostics 49.14
11 of 11 passed; diagnostics: 95 passed, 0 failed, 0 skipped
```

Fail-before, one change at a time, all 95 tests each time:

| Broken on purpose | Failures | Tests that noticed |
| --- | --- | --- |
| Module folders kept | 1 | `programFilesAreNamedWithoutTheirFolder` |
| Only the crashed thread's stack filtered | 5 | `crashFilesHoldNoPrivateData` |
| Crash address kept | 1 | `anAddressMadeOfTextIsLeftOut` (jump) |
| Exception parameters kept | 2 | `anAddressMadeOfTextIsLeftOut` |
| Extensions not seen | 11 | `namesAndFoldersAreRemoved`, `everyFormatIsRecognised`, `aLongMessageIsCheckedBeforeItIsCut` |
| A bare name keeps the text before it | 11 | the same three |
| An unclear start keeps the text before it | 4 | `namesAndFoldersAreRemoved` |
| Percent-encoding not seen | 1 | `namesAndFoldersAreRemoved` |
| A drive without a folder not seen | 2 | `namesAndFoldersAreRemoved` |
| Any `qrc:` address stays | 1 | `namesAndFoldersAreRemoved` |
| A long message is cut first | 1 | `aLongMessageIsCheckedBeforeItIsCut` |
| No limit on lines | 1 | `aFloodIsCountedNotWritten` |
| Repeats written | 1 | `repeatsAreCounted` |
| Lines left out not reported | 2 | `aFloodIsCountedNotWritten`, `repeatsAreCounted` |
| The decoder writes to the app's log | 7 | `aDecoderCannotPushOutTheAppsLines` and the decoder's crash tests |
| Logging goes on after the session | 1 | `nothingIsWrittenAfterTheSession` |
| No room for the crash line | 1 | `aFullLogHasRoomForTheCrash`, after its set-up was corrected: at first it passed |
| An unfinished dump is kept | 1 | `aFailedCrashFileCostsNoOlderOne` |
| The oldest file goes first | 3 | `aFailedCrashFileCostsNoOlderOne`, `onlyTheNewestCrashFilesAreKept`, `twoThreadsCrashAtOnce` |
| The unfinished file isn't deleted | 3 | `aFailedCrashFileCostsNoOlderOne` |
| The newest crash file is replaced | 1 | `onlyTheNewestCrashFilesAreKept` |

The Linux parts of this round (the crash file's name, long paths) have no fail-before run. Cost was not measured again: start-up does no new work, and the new check runs on the log thread, except for messages over 4,000 characters.

Files changed in this round: `src/app/diagnostics.cpp`, `src/app/diagnostics.hpp`, `tests/diagnostics_tests.cpp`, `cmake/DiagnosticsTests.cmake` (the library now links `glancelot_core` for the format list), `docs/DIAGNOSTICS.md` and this file. All granted.

## What was built

- `src/app/diagnostics.*`, a library of its own (`glancelot_diagnostics`, Qt Core only): eight categories, the message handler, the log, the path rule and the crash handler.
- `app/main.cpp` and `src/worker/main.cpp` each hold one `Session` object.
- A session without a warning or crash creates no folder, no file and no thread. `scripts/verify-recovery.py` checks that a normal and a safe-mode start leave the settings folder unchanged, and still passes.
- The writing step of each process takes the existing `FileLock`, opens the log, moves full files on, appends and closes. No handle stays open.
- Crash files have fixed names (`app-crash-1` to `5`, `decoder-crash-1` to `3`), and a new one replaces the oldest once it is complete. So the count holds in a crash loop too, with nothing to clean up at the start.

## Decisions taken

| Decision | Why | Alternative |
| --- | --- | --- |
| The Windows dump is made from a process snapshot (`PssCaptureSnapshot`), on a second thread, with a 5 s limit | `MiniDumpWriteDump` on the live process suspends every other thread, the waiting one too. If it then got stuck, no time limit would work | A helper process: more parts, and the same suspension |
| The dump is built in memory and only what a stack trace needs is copied to the file | Measured: `MiniDumpFilterMemory` leaves a marker text on the stack in a snapshot dump, and the function table stream held pieces of environment variables from dbghelp's own heap | Trusting the flag |
| Linux gets a text file from a stack scan | `backtrace()` is not async-signal-safe. The scan lists some leftover addresses besides the real callers | A core file: holds photos |
| Safe mode logs in its temporary folder | Its contract is that the original folder stays untouched. After a crash the temporary folder remains | The original folder; see question 2 |
| The text ends at the first path, and goes completely when a name's start is unclear | A lost reason is better than a name in the log | Guessing where a name starts, which round 1 did and the review broke |
| `GLANCELOT_TEST_CRASH` is read by the shipped programs | The row's acceptance asks for a test-only switch, and the parser rejects unknown options. It does nothing in a decoder that no app started | Crashing the child from outside: needs a debugger-like call that antivirus programs flag |
| Warnings and worse only, plus anything the user turns on with `QT_LOGGING_RULES` | Quiet by default, no new setting | An environment variable of our own |

## Grant check

`git diff --name-only 1157ace..HEAD`:

```
CMakeLists.txt
app/main.cpp
cmake/DiagnosticsTests.cmake
docs/DIAGNOSTICS.md
docs/handoff/DIAG-HANDOFF.md
src/app/diagnostics.cpp
src/app/diagnostics.hpp
src/worker/main.cpp
tests/diagnostics_tests.cpp
```

All granted. Two notes:

- `app/main.cpp`: one include and one statement. `applicationMetadata()` moved to that line, in front of `QGuiApplication`, because the settings folder's name depends on it and a crash inside `QGuiApplication` should be recorded.
- `src/worker/main.cpp`: one statement needs an include as well, so two lines. They are not next to PR 52's changes.

## Results

Windows, on the PC, `ctest --test-dir build-claude-diag -R ...`:

```
43/66 recovery_process   Passed   38.21 sec
66/66 diagnostics        Passed   27.68 sec      Totals: 75 passed, 0 failed, 0 skipped
```

The neighbours ran on the same program code just before. Only two assertions in `diagnostics_tests.cpp` changed after that:

```
viewer_acceptance 10.10   thumbnails 6.49   window_slots 30.32   format 0.12   recovery 14.24   recovery_startup 0.51
recovery_controller 15.20   recovery_process 29.43   theme_contrast 5.45   build_info 0.32   literal_text_ui 9.87   decode_client 1.69
12 of 12 passed
```

Hosted CI on the same commit: all checks green. `viewer` (Windows) passed with the full suite in 48 min, `linux-viewer` passed 65 of 65, with `diagnostics` in 19.30 s and `recovery_process` in 26.36 s. No baseline failures.

A debugger reads the dumps: a small program on Windows' own `dbgeng.dll` got complete stacks from the start of the thread to the crash for a decoder access violation, an unhandled exception, a stack overflow and an app `abort()`. It needs the program files of the same build. Without them, or for a frame in a file it can't find, the stack ends early.

## Fail-before evidence

The base programs under the new tests (three test functions, 12 rows): 12 failed.

Then one change at a time in `diagnostics.cpp`, built and run on Windows, all tests each time:

| Broken on purpose | Failures | Tests that noticed |
| --- | --- | --- |
| Names and folders not removed | 1 | `theConsoleShowsWhatItDid` |
| Bare photo names not removed | 3 | `pathsAreReduced` |
| A full log isn't moved away | 2 | `theLogKeepsItsLimits`, `processesRotateTogether` |
| Processes don't take turns | 2 | `theLogKeepsItsLimits`, `processesRotateTogether` |
| Information lines always written | 2 | `aQuietRunCreatesNothing`, `theConsoleShowsWhatItDid` |
| Waiting lines not released when logging stops | 3 | `anUnusableFolderIsIgnored`, `aFullDiskIsIgnored`, `aLockedLogIsSkipped` |
| The handler ends the process itself | 18 | exit code checks in all crash tests |
| `abort()` not handled | 4 | `crashesAreRecorded`, `theAppAndTheDecoderAreCovered`, `crashFilesHoldNoPrivateData` |
| `qFatal()` not handled | 4 | the same three |
| Stack values not filtered | 5 | `crashFilesHoldNoPrivateData` |
| All dump streams kept | 23 | `crashFileProblem` in all crash tests |
| No time limit | 2 | `aCrashOrHangInTheHandlerStillEndsTheProcess` |
| The newest crash file is replaced | 1 | `onlyTheNewestCrashFilesAreKept` |
| A second crashed thread doesn't wait | 1 | `twoThreadsCrashAtOnce`, a race, repeated five times in the test |
| The decoder isn't told the folder | 1 | `theAppOutlivesACrashedDecoder` |
| The decoder isn't told the version | 1 | `theAppOutlivesACrashedDecoder` |
| Register and exception values not filtered | 1 | `anAddressMadeOfTextIsLeftOut` |
| A crash in the handler isn't caught | 2 | `aCrashOrHangInTheHandlerStillEndsTheProcess` |

The change "a crash in the handler isn't caught" went unnoticed at first: the process still ended, but only after 5 s. The test now requires less than that.

The last four rows and "Stack values not filtered" ran on the final code. There the stack row has a sixth failure, `anAddressMadeOfTextIsLeftOut`. The other rows ran before the last code commit, which changed the version for the decoder, the Linux address rule and the register flags in the dump. The Linux-only check in `anAddressMadeOfTextIsLeftOut` has no fail-before run.

## Cost

Measured on the PC under the gate lock, base and new programs in turn, offscreen, release builds. Medians, with the middle half of the runs in brackets.

| What | Base | New |
| --- | --- | --- |
| Decoder, launch to exit, 150 runs each | 52.59 ms (48.13 to 57.83) | 52.21 ms (47.52 to 57.20) |
| App startup, from the performance report, 25 runs each | 982.64 ms (845.23 to 1,076.42) | 971.92 ms (852.35 to 1,158.94) |

No difference beyond the noise. The offscreen platform itself causes three warnings per start, so the new app also created and wrote a log in every run. A small slowdown of the app, under some tens of milliseconds, would not show in these numbers.

- Setting up a session: 0.17 ms, measured once.
- One warning, on the thread that logs it (10,000 messages): median 0.7 µs with a handler that does nothing and 0.7 µs with the log, 99th percentile 0.9 and 4.4 µs. The writing happens on the log thread.
- A message that is turned off: 3 ns.
- A decoder that crashes at its start ends after 43 ms, 45 ms at most (15 runs), dump included.

## Failure and cancellation cases covered

Unusable folder, no space left (Linux: a real `/dev/full`; Windows: a log that takes no bytes), a log locked by another program, more messages than the queue holds, three processes writing and rotating together, a crash or an endless wait inside the crash handler, two threads crashing at once, stack overflow, an app that outlives its crashed decoder, a decoder without an app.

## Unverified

- **A real Windows Error Reporting report.** The tests turn its dialog and reports off. What is checked: the filter passes the crash on, and the exit code is the one without this change.
- **A really full disk on Windows.** Tested with a stand-in.
- **Fail-before for the Linux handler.** The changes above ran on Windows only. On Linux the same tests pass, and a separate run of the handler in WSL gave the right signal for ten kinds of crash, with the system's core handler still called.
- **ARM64.** On Windows it writes the log line but no dump; on Linux the code is there but was never run.
- **The full gate**, and `docker build`.

## Open questions for the lead

1. **Symbols.** Release builds keep no symbols, so a dump gives a program file and an offset, not function names. Should the release build make `.pdb` files and keep them beside the release, not in the package? That is a change to root CMake and the release steps. It would also need the linker option `/PDBALTPATH`, or every dump would name our own build folder.
2. **Safe mode.** Its log and crash files are in the temporary folder, and a normal exit deletes them. Is that right for users, or should safe mode write to `diagnostics` in the original folder?
3. **Proposal, not in this packet:** a command "Open diagnostics folder" in the palette and beside the build information in About. It needs a line in `command_registry.cpp` and a check that the folder exists. The bug report template could then ask for those files.
