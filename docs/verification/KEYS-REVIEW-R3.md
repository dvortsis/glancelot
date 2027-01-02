# KEYS review, round 3: PR 191

**Verdict: APPROVED, if the runs below show what they have to.** By reading, nothing blocks. At the time of this review nothing of this head had been compiled or run, so the verdict doesn't count before the first run is green.

- **Reviewer:** a fresh-context local Opus subagent. I worked on none of these packets and wrote neither earlier review.
- **Reviewed:** `git diff 413abfc1 eb038f95e48131e7e8738cc80be80edcfce46028` on `claude/keys`, and what it touches or relies on. The head `e1556751` changes only the handoff after that.
- **Method:** reading only: the code, the fault patches, the source of Qt 6.8.3 (`qtbase`, `qtdeclarative`) and Microsoft's documentation.
- **B-1 of [round 2](https://github.com/dvortsis/glancelot/blob/claude/review-keys-r2/docs/verification/KEYS-REVIEW-R2.md)** is closed on the lead's word: a cut asks once another folder has been opened since, and the code does that.

## Blocking

None.

## Not blocking

### N-1. The new clipboard test can fail on a busy machine

`aCutWhoseFilesAreGoneMovesNothing` (`tests/clipboard_ui_tests.cpp`) waits until the question is open and then compares its title at once. If the plan takes longer than 400 ms, the question opens while the plan is still being made (`progressDelay`, `ui/TransferFlow.qml:60` and `:583`), and its title is "Move these items here?" until the plan is there. Wait for the title with `QTRY_COMPARE_WITH_TIMEOUT(..., kWait)`, and check the rest after it. `aCutFileThatWasReplacedStays` has the same gap.

### N-2. The Linux package gives its library path to the programs that it opens

This is question 3 of the handoff. It is older than this round and not made worse by it. By reading, the author is right. `tools/platform/stage_linux.py:88` exports `LD_LIBRARY_PATH` with the package's `qt/lib`, and nothing takes it out for a file manager, a browser or a terminal. On a KDE desktop, `xdg-open` starts KDE's own opener, which uses Qt 6. If it was built for a newer Qt than 6.8, it finds the package's libraries first and can't start. The app doesn't notice, because `xdg-open` itself did start. So "Reveal in File Manager" and the links would do nothing there. Nobody has tried it.

**Proposal: a run path in the two programs, and no variable.** It is a small change of its own, for whoever has the packaging:

1. On Linux, give `glancelot` and `glancelot-decoder` the run path `$ORIGIN/../qt/lib;$ORIGIN/qt/lib`, as `cmake/TiffPlugin.cmake:118` does for the TIFF plugin (`BUILD_WITH_INSTALL_RPATH`, `INSTALL_RPATH`). The first is the package. The second is the build folder, where `cmake/TiffPlugin.cmake` already makes the link `qt/lib`. The programs then no longer name a folder of the build machine either.
2. Take the `export` line out of `Glancelot.sh`. The rest of the script stays, because the entry in the file manager points to it.
3. Check the package with the variable unset: `ldd` on both programs and on each plugin and module has to find everything in `qt/lib`. A run path counts only for the file that has it, so each Qt library needs its own. `readelf -d` shows it. The ICU libraries are the ones to look at first. `tools/platform/dependency_audit.py` sets the variable today and has to stop doing that, or it hides a gap.
4. `src/app/shell_associations.cpp` then no longer has to remove the variable.

Taking the path out around each opened program is the weaker way. It would change the environment of a running program with many threads for everybody who uses the package, which today happens for almost nobody.

### N-3. Small things for later

- On Linux and for the terminal, the app starts the program itself. An environment for that one start (`QProcess::setProcessEnvironment`) would do there without touching the app's own. The shell of Windows and `QDesktopServices::openUrl` have no such way, so one way for all places is a fair choice now.
- `openedProgramsGetWhatTheAppLeavesOut` runs on Linux only. On Windows, the same class writes the value with another function, and no test reads it back from an opened program. `platformPlugin` covers that function at the start.
- On Wayland, `QDesktopServices::openUrl` returns at once and starts the browser later, when the system has answered. By then the values are out again, so that browser doesn't get them back. Our package has no Wayland plugin.
- `forTheRun()` ends with the program, but the threads of `RevealQueue` may still be at work then, and the queue itself is never destroyed for that reason. By reading, the standard libraries in use make a late return harmless. Keeping the values in the same way would settle it in one line.

## What I checked

| Question | Result by reading |
| --- | --- |
| Does the app still find its own parts? | Yes: installed, unpacked, from a build folder, in the tests and in safe mode. The folder of the program, the system and `PATH` stay as they were. Qt's plugins are loaded by their full path, and the C++ runtime lies beside the program. Qt takes Direct3D's shader compiler from the system folder by name. The software OpenGL library is left out on purpose, as before |
| Are the variables left out long enough? | Yes. Qt reads the first two only while the application object is made, and the others when they are first needed |
| Two opens at once, an early return, an exception | Right. A count under a lock puts the values back with the first and takes them out with the last, and the destructor does it on every way out. N-3 names two rare leftovers. If none of these variables is set, nothing is changed at all |
| Other threads | Qt's own readers and writers share a lock. Other libraries on Linux read without it, so a change at the same moment isn't safe in theory. It needs one of three rare variables to be set, and then the same moment |
| Are opened programs affected on Windows? | The setting passes to programs that this process starts, as Microsoft documents. That holds for a browser, which Qt has the shell start from here. A folder window normally belongs to an Explorer that already runs, and Windows Settings is started by the system. By reading, only a program that looks for its libraries in the folder in which it happens to be started would notice |
| A terminal on Windows | It gets the usual setting back, also if the start fails |
| The app's options | All documented ones go to the app's own parser as before, with a space or with "=". Qt gets its own ones, each with its value |
| Files | `-x.jpg` after `--`, a full path from Explorer or from the Linux entry (`%F`), several files, a `file://` address and no file at all work as before. None of them reaches Qt any more |
| Lifetime of the arguments | The texts, the list and the count live until the end of `main`, longer than the application object |
| Compile errors, also in the lines that only Windows compiles | None found. The declaration in `src/app/own_parts.hpp` is the one of `windows.h`, and the include works in the adapter that the Windows test uses |
| The handoff | Its table of faults fits the patches, and the patches apply to `eb038f95`. Files outside the grants are listed |

## The tests

Each new test of the start can fail, except `aNameWithADashOpens`, which guards what already worked; the handoff says so. In `leftOutForTheRun`, the line "another library" can come only on Windows. In `platformPlugin`, the check for `qttestability` comes after one that fails earlier under the same fault. `onlyQtsOptionsReachQt` shows that the message does arrive.

## What the runs have to show

- **`keys-eb038f95-plain`:** every target compiles. Green: `own_plugins`, `platform_integration`, `clipboard_ui`, `keys_ui`, `handed_paths`, `about_page_ui`, `file_opening_ui`, `open_filter_ui`, `recovery_startup`, `recovery_process`, `diagnostics`, and the rows that [round 2](https://github.com/dvortsis/glancelot/blob/claude/review-keys-r2/docs/verification/KEYS-REVIEW-R2.md) names.
- **`keys-eb038f95-faults`:** red in `own_plugins`: `platformPlugin` (both rows), `leftOutForTheRun`, `onlyQtsOptionsReachQt` (the first four rows; the last one may be), `platformPluginArgument` (all rows), `qmlModules` (all rows). Red in `platform_integration`: `openedProgramsGetWhatTheAppLeavesOut` (both rows). Green: `qtsOptionsStillWork` and `aNameWithADashOpens`. `keys_ui` and `clipboard_ui` as in the handoff's table.
- **`keys-eb038f95-faults2`:** red in `platformPlugin` (only the row "with QT_PLUGIN_PATH"), `qtsOptionsStillWork`, `openedProgramsGetWhatTheAppLeavesOut` (both rows), `aCutWhoseFilesAreGoneMovesNothing`, `aCopyThatFailsLeavesNoMarks` and `aDialogEndsIt`, and nowhere else.
- **`win-keys-eb038f95`:** everything compiles. Green: `own_plugins`, `platform_integration`, `handed_paths`, `diagnostics`, `keys_ui`, `clipboard_ui` and the others of the plan. With its one fault, `own_plugins` is red in `leftOutForTheRun`, and the log of that row has "another library in glancelot".

## Unverified

- Everything until the runs are in.
- On Windows: a terminal, a browser link, the page for default apps and a folder, opened from the app by hand. No test starts the real ones. The same for which browsers and other programs notice the stricter setting.
- The library path in the Linux package on a KDE desktop with a newer Qt (N-2), and the run paths of Qt's own libraries.
