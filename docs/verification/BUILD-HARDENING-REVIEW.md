# BUILD-HARDENING review

**Verdict: APPROVED.** Nothing blocking. Five notes, none of which needs another round.

- PR 97, reviewed at `fb8945bf2e9fc24fbf40a2b142c780fa17e0d698` with `git diff a3df49f fb8945bf`.
- Reviewer: a fresh Claude Code (Opus) subagent that did not work on the packet.
- Local build of the reviewed head: Windows, Ninja, Release, MSVC 19.44, on a processor that enforces shadow stacks.

## Notes (not blocking)

1. **Low: a call through a damaged function pointer no longer leaves a crash file.** Control Flow Guard ends the process at once with `0xC0000409`, before the crash handler runs. Before this change, a call to a null pointer or to an address in data was an access violation, which is recorded. The shipped programs lose the file and the log line for this one kind of crash. That comes with the protection. The `diagnostics` test doesn't show it, because its own program is built without the protections. `docs/DIAGNOSTICS.md`, "When there is none", covers it only as "some faults, such as a damaged heap". Suggestion: name it there. The handoff doesn't mention it.
2. **Low: the file check alone can miss one unprotected library.** With `glancelot_platform` (13 files) built without `/GS` and `/guard:cf`, the check of the files passes. Only `--compile-commands` reports it. So the hosted Windows job (Visual Studio generator) and `--folder` can't see this; the Ninja builds, the full gate included, can. The handoff says that the hosted job checks the files only, but not what that misses.
3. **Low: small margin in the guarded-call limit.** Without `/guard:cf` in the compiler, the decoder has 5 guarded calls and the plugin 7; the limit is 8. A new runtime version could push the plugin over it, and the file check would then pass. The compile-option check still catches it.
4. **Low, from reading only: Clang on Linux.** The stack clash check looks for `orq $0,(%rsp)`, which is GCC's form. A Clang release build may fail the check although it is protected. The CI uses Clang only for the fuzz build, which is not checked.
5. **Wording.** The PR text says that the times are "within the noise". The handoff is more exact: for the 24 MP JPEG and the decoder's start the interval lies above zero. Its "somewhat over 2 % is not ruled out" is mild, since those intervals reach +4.9 % and +6.4 %.

## CMake

Read from `build.ninja`: the options reach 145 source files, each exactly once, and no test program.

```
glancelot 73, glancelot-decoder 2, glancelot_qtiff 38, glancelot_core 5, glancelot_platform 13,
glancelot_build_info 3, glancelot_recovery_common 9, glancelot_diagnostics 2
targets without any of the options: 89
LINK_FLAGS of the three files: /INCREMENTAL:NO /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /guard:cf /CETCOMPAT /INCREMENTAL:NO
```

- The resource compiler doesn't get the options. Imported targets (Qt, zlib) are skipped. The repository has no `INTERFACE` library of its own, which the function would not look through.
- The generator expressions are quoted as a whole, so their lists stay intact. In Release no flag contradicts another; `/INCREMENTAL:NO` appears twice, which is harmless. RelWithDebInfo has CMake's `/INCREMENTAL` before the function's `/INCREMENTAL:NO`; the last one counts, as the handoff intends. The build path of the compiler has spaces and the check reads it correctly.
- Debug, sanitizer and fuzz builds return before any target is changed. I read this in the code and did not repeat the author's configurations.
- `check_pie_supported()` works from inside the function: its results are cache variables.

## Control Flow Guard and shadow stacks

`dumpbin /headers /loadconfig` agrees with the script on all three files. Qt6Core, Qt6Gui, Qt6Qml and `qjpeg.dll` are also built for both protections. Qt6Gui lists 9 `longjmp` targets and `qjpeg.dll` 3, so error handling in libpng and libjpeg is allowed for.

**The real viewer**, offscreen, opening a JPEG. The generated code is executable memory that belongs to no file:

```
default:                CFG 0x1, shadow stack 0x105, generated code up to 491520 bytes, exit 0x0, crash files []
JIT for every function: CFG 0x1, shadow stack 0x105, generated code up to 1150976 bytes, exit 0x0, crash files []
no JIT:                 CFG 0x1, shadow stack 0x105, generated code up to 69632 bytes, exit 0x0, crash files []
```

**A small program of mine**, built with the same options. This is the run with the JIT for every function (`QV4_JIT_CALL_THRESHOLD=0`). The default and the interpreter-only runs passed too, and the results are the same as without the options:

```
shadow stack 0x105 enabled=1  cfg 0x1 enabled=1
longjmp ok 1000 of 1000
C++ exceptions ok 1000 of 1000
QRegularExpression ok 60000 of 60000, generated code 65536 bytes
QJSEngine: 17711 5000 20000 5000 true, generated code 73728 bytes
```

**Damaged photos** through the real decoder, 306 damaged and 2 good files in one process. It answered every one and ended normally:

```
server exit 0
{('jpg', 'thumb'): 109, ('jpg', 'error'): 46, ('png', 'thumb'): 1, ('png', 'error'): 152}
```

**Crash files.** I added `diagnostics_tests` to `glancelot_harden()` for one run, so that its own crash modes ran with the protections too:

```
PASS   : theAppAndTheDecoderAreCovered (app and decoder: access, abort, fatal, throw, overflow)
PASS   : theAppOutlivesACrashedDecoder()
FAIL!  : anAddressMadeOfTextIsLeftOut(jump-address)   [finished 1 crashed 1 code c0000409]
Totals: 124 passed, 1 failed, 0 skipped
```

The failure is note 1 and appears only with this temporary change. My program shows the same for a null pointer, an address in data and one inside a function: `0xC0000409`, handler not called. Without the protections the handler ran for the first two, but not for the third.

## The check script

The PE and ELF fields it reads are the right ones. On the unchanged build:

```
glancelot.exe          stack checks: 735, guarded calls: 1278
glancelot-decoder.exe  stack checks: 30, guarded calls: 58
qtiff.dll              stack checks: 14, guarded calls: 216
PASS 3 files have every protection        (0.8 s)
```

Switched off by me, with the decoder and the plugin rebuilt each time:

| Switched off | Files only | With the compile options |
| --- | --- | --- |
| `/CETCOMPAT` | FAIL, both: `the CETCOMPAT flag is not set` | the same |
| `/guard:cf`, compiler only | FAIL, both: `none of our calls is checked` | also 60 source files |
| `/GS` and `/guard:cf` for `glancelot_platform` only | **PASS** (note 2) | FAIL, 13 files for each option |

The options were restored afterwards.

- **Hosted jobs.** Run 51536145752 on `03b036d`: `viewer` 92 of 92 and `linux-viewer` 91 of 91, both new tests and `recovery_process` included. The packet's four new files are the same in `03b036d` and `fb8945bf`.
- **Docker.** The Dockerfile runs `ctest` in the build stage and copies `tools`, so the check runs there. I read this and did not build it.
- **Packaging.** The package scripts don't call `--folder`. They package the build that `ctest` has checked.
- **`scripts/ci/ctest_report.py`.** Only `build_hardening` and `build_hardening_tool` were added; `docker_start` is kept. `test_ctest_report.py`: 44 tests, OK, 2 skipped.

## Speed

I did not measure again. The method is fair: builds in turn, a second copy of the base as a control, and the limit of about 5 % stated first. The data supports "no large cost, possibly 2 to 4 ms for a 24 MP JPEG", not "no cost". The lead accepts that.

## Not verified

- Hosted CI on `fb8945bf`: `guard`, both `core` jobs and `fuzz-smoke` passed; `viewer` and `linux-viewer` were still running.
- `recovery_process` on a processor that enforces shadow stacks. It can show a window, so I did not run it. The full gate covers it.
- The Docker build and the Linux files at this head, and the unpacked Linux package.
- The native Windows display, a real graphics driver, native dialogs and shell extensions with the protections on.
- Debug, RelWithDebInfo, sanitizer and `clang-cl` builds.
