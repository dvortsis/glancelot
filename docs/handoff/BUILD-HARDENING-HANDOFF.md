# BUILD-HARDENING handoff

Written for: the lead and the fresh-context reviewer. Implementer: a Claude Code (Opus) subagent on the lead's Windows PC. It did not review this packet.

| | |
| --- | --- |
| Branch | `claude/build-hardening`, PR 97 |
| Base | `98fa2dcccabc80116ae14548e2b4ce872b60bd51` (`main`) |
| Commits | `1e2b4d6` the change; `8017227` the two test names in `scripts/ci/ctest_report.py`; `480faf6` a fix to the check script; `0a7c49e` this document, with a clearer report line in the script and its test; `ef4eeb4` the merge of `main` (`a3df49f`); the others change this document |
| Review diff | `git diff a3df49f <tip>`: `main` is merged in, so this shows the packet alone |

## What changed

- **`cmake/BuildHardening.cmake`**: one function, `glancelot_harden()`. The root `CMakeLists.txt` calls it once, on the viewer, the decoder and the TIFF plugin. It also covers every static or object library of ours that is linked into them; today that is five: `glancelot_core`, `glancelot_platform`, `glancelot_build_info`, `glancelot_recovery_common` and `glancelot_diagnostics`.
- **`tools/platform/check_hardening.py`**: reads the PE and ELF headers and the code of the finished files, and reports each protection for each file. With `--folder` it finds our three files in an installed folder and lists all other binaries without failing on them. With `--compile-commands` it also checks the options of every source file.
- **Tests:** `build_hardening` runs the script on the built files. `build_hardening_tool` tests the script on generated files.

| Platform | In the base build | Added here |
| --- | --- | --- |
| Windows | ASLR with high entropy, DEP, stack checks | Control Flow Guard, shadow stacks (CET) |
| Linux, GCC 13 on Ubuntu 24.04 | everything on the list, except that the TIFF plugin had only partial RELRO | full RELRO for the plugin |

The options that a compiler already has as defaults are now also named, so they don't depend on the distribution or on another flag.

**Qt and Control Flow Guard.** Qt's Windows DLLs are built with Control Flow Guard and for shadow stacks. Windows turns both on by the .exe, so they are now active for Qt's code as well. Read from the running processes with `GetProcessMitigationPolicy`:

```
base  glancelot-decoder.exe {'DEP': '0x3', 'ASLR': '0x5', 'CFG': '0x0', 'ShadowStack': '0x100'}
base  glancelot.exe         {'DEP': '0x3', 'ASLR': '0x5', 'CFG': '0x0', 'ShadowStack': '0x100'}
new   glancelot-decoder.exe {'DEP': '0x3', 'ASLR': '0x5', 'CFG': '0x1', 'ShadowStack': '0x105'}
new   glancelot.exe         {'DEP': '0x3', 'ASLR': '0x5', 'CFG': '0x1', 'ShadowStack': '0x105'}
```

## Fail-before evidence

The script on the base build:

```
FAIL glancelot.exe: control-flow-guard: the GUARD_CF flag is not set
FAIL glancelot.exe: shadow-stack: the CETCOMPAT flag is not set
FAIL glancelot-decoder.exe: control-flow-guard: the GUARD_CF flag is not set
FAIL glancelot-decoder.exe: shadow-stack: the CETCOMPAT flag is not set
FAIL qtiff.dll: control-flow-guard: the GUARD_CF flag is not set
FAIL qtiff.dll: shadow-stack: the CETCOMPAT flag is not set
FAIL libqtiff.so: full-relro: functions are bound late
```

The last line is from Linux, where the base decoder passes and the base viewer was not built.

Each protection switched off in turn, with the decoder and the plugin really rebuilt. With everything on, the script passes. Every case below exits with 1, and no other protection is reported:

| Switched off | Reported for the decoder and the plugin |
| --- | --- |
| `/DYNAMICBASE:NO` | `address-randomization: the DYNAMICBASE flag is not set` |
| `/HIGHENTROPYVA:NO` | `high-entropy-addresses: the HIGHENTROPYVA or LARGEADDRESSAWARE flag is not set` |
| `/NXCOMPAT:NO` | `non-executable-data: the NXCOMPAT flag is not set` |
| `/GS-` | `stack-checks: none of our functions checks the stack cookie`, and each source file |
| `/guard:cf`, linker only | `control-flow-guard: the GUARD_CF flag is not set` |
| `/guard:cf`, compiler only | `control-flow-guard: none of our calls is checked`, and each source file |
| `/CETCOMPAT` | `shadow-stack: the CETCOMPAT flag is not set` |
| PIE | `address-randomization: the file is not position-independent` (decoder only; a library always is) |
| `-z norelro` | `full-relro: there is no RELRO segment` |
| `-z lazy` | `full-relro: functions are bound late` |
| `-z execstack` | `non-executable-data: the stack is executable` |
| `-fno-stack-protector` | `stack-checks: no function checks the stack`, and each source file |
| `_FORTIFY_SOURCE` | `checked-library-calls: no checked variant of a C library function is used`, and each source file |
| `-fno-stack-clash-protection` | `stack-clash-protection: no function touches the stack page by page`, and each source file |
| `-fcf-protection=none` | `control-flow-protection: not all of the code is marked [...]`, and each source file |

`build_hardening_tool` does the same on generated files. It also cuts a PE and an ELF file off after every single byte, and damages each 4,000 times: no crash, and no cut-off file is accepted.

## Speed (Windows)

**The measurement can't detect differences below about 5 %.** In a single run, two copies of the same base build differed by a few percent in decoding, and by up to 7.4 % in the viewer's start.

Method: gate lock, performance cores, builds in turn, up to 75 rounds from three runs, the first round of each left out. Decoding is the time from memory admission to "decoded". `base2` is the second copy of the base. The full set was measured in all three runs, the builds without one protection in two. The viewer ran offscreen with the software renderer.

Medians in milliseconds:

| | base | base2 | all protections |
| --- | --- | --- | --- |
| JPEG, 24 MP | 268.6 | 269.7 | 271.3 |
| JPEG, 61 MP (15 rounds) | 657.8 | 645.5 | 658.0 |
| TIFF, 24 MP, LZW (15 rounds) | 327.2 | 319.9 | 320.0 |
| TIFF, 24 MP, deflate | 357.1 | 355.9 | 358.8 |
| TIFF, 24 MP, uncompressed | 101.9 | 102.2 | 104.7 |
| PNG, 24 MP (15 rounds) | 435.2 | 436.9 | 431.3 |
| Decoder, start to probe | 43.4 | 43.7 | 45.6 |
| Viewer, start to first image | 952.4 | 948.7 | 951.4 |

Compared with `base2` in the same round: median, and its 95 % interval:

| | base again (noise) | all | all but CET | all but CFG |
| --- | --- | --- | --- | --- |
| JPEG, 24 MP | +0.6 % [-1.0, +1.9] | +1.7 % [+0.9, +4.9] | -0.2 % [-1.3, +2.1] | +1.5 % [-0.5, +3.2] |
| JPEG, 61 MP | -1.7 % [-3.0, +3.9] | +1.8 % [-0.6, +2.7] | | |
| TIFF, LZW | +2.9 % [-2.7, +5.6] | +2.6 % [-6.5, +3.7] | | |
| TIFF, deflate | +0.1 % [-1.6, +0.9] | +1.1 % [-1.3, +3.2] | -1.4 % [-2.9, +1.5] | -0.1 % [-1.8, +1.2] |
| TIFF, uncompressed | -1.5 % [-2.1, +0.1] | +2.2 % [-0.0, +3.8] | +2.1 % [-0.1, +4.2] | +2.6 % [+1.0, +4.0] |
| PNG, 24 MP | +1.9 % [-1.4, +3.6] | +0.7 % [-4.4, +2.6] | | |
| Decoder, start to probe | -0.1 % [-2.1, +1.6] | +2.6 % [+0.8, +6.4] | +2.3 % [-0.9, +6.3] | +0.3 % [-1.3, +2.8] |
| Viewer, start to first image | -0.7 % [-5.7, +3.8] | +0.8 % [-3.3, +4.4] | +1.7 % [-6.4, +8.2] | +1.9 % [-3.2, +9.8] |

The cost of one protection, as the full set against the build without it:

| | CET | CFG |
| --- | --- | --- |
| JPEG, 24 MP | +1.2 % [-1.0, +2.6] | +1.6 % [-0.3, +3.7] |
| TIFF, deflate | +0.1 % [-2.3, +1.5] | +0.4 % [-2.3, +2.6] |
| TIFF, uncompressed | +0.2 % [-2.9, +2.6] | +0.1 % [-1.5, +2.9] |
| Decoder, start to probe | +1.8 % [-0.9, +5.7] | +0.4 % [-2.5, +3.7] |

**Reading.** No protection shows a cost that the data can tell from zero. The full set may cost a little: for the 24 MP JPEG and the decoder's start the interval lies above zero, by about 2 to 4 ms in the middle. A cost somewhat over 2 % is not ruled out. A last run that counted processor cycles, which would have been more exact, was stopped to free the machine.

## Grant check

`git diff --name-only a3df49f..<tip>`: `BUILDING.md`, `CMakeLists.txt`, `cmake/BuildHardening.cmake`, `cmake/BuildHardeningTests.cmake`, `docs/WORK-QUEUE.yaml` (own row), `docs/handoff/BUILD-HARDENING-HANDOFF.md`, `tools/platform/check_hardening.py`, `tools/platform/test_check_hardening.py`: all granted in the brief. `scripts/ci/ctest_report.py` is lead-owned: the lead granted it for this one change, the two names in `NO_QTEST` (label `lead-grant`). `cmake/TiffPlugin.cmake` needed no change.

`main` (`a3df49f`) is merged in, because `NO_QTEST` conflicted. The list keeps the names of both sides, `docker_start` included. It was the only conflict.

## Results on Windows

Targeted `ctest` on the hardened build of `480faf6`:

```
 1/14 Test  #7: viewer_acceptance ................   Passed   10.17 sec
 2/14 Test  #8: thumbnails .......................   Passed    6.11 sec
 3/14 Test #34: animation ........................   Passed    0.88 sec
 4/14 Test #39: format ...........................   Passed   10.32 sec
 5/14 Test #42: recovery_startup .................   Passed    0.56 sec
 6/14 Test #66: own_plugins ......................   Passed   31.89 sec
 7/14 Test #77: diagnostics ......................   Passed   41.79 sec
 8/14 Test #78: format_fixtures ..................   Passed   12.94 sec
 9/14 Test #79: tiff_plugin ......................   Passed    0.20 sec
10/14 Test #80: qt_sources .......................   Passed    0.69 sec
11/14 Test #81: packaging_checks .................   Passed    2.71 sec
12/14 Test #82: build_hardening ..................   Passed    0.58 sec
13/14 Test #83: build_hardening_tool .............   Passed    8.57 sec
14/14 Test #84: image_plugin_list ................   Passed    0.34 sec
100% tests passed out of 14
```

`build_hardening` checked the compile options of 145 source files in eight targets. `recovery_process` was left out here because it may show a window; hosted CI runs it.

An installed folder (`cmake --install`, then `check_hardening.py --folder`): `PASS 3 files have every protection`. The Qt libraries are reported with all protections, apart from a few. Most of Qt's small QML plugins are listed with "not found: stack-checks, control-flow-guard"; the script can't tell whether such a small file has any code that needs them.

`scripts/ci/test_ctest_report.py`: 44 tests, 2 skipped because they don't apply on Windows. No build ran after `480faf6`; the only later code change is the wording of one report line and its test.

Which builds get the protections, from `glancelot_hardening_enabled()` run alone in CMake's script mode (`OFF` means that `glancelot_harden()` returns before it changes a target):

```
Release, MSVC: ON
RelWithDebInfo, MSVC: ON
Release, Linux: ON
Debug, MSVC: OFF
Debug, Linux: OFF
no build type, Linux: OFF
Release, /fsanitize=address: OFF
Release, -fsanitize=address,undefined: OFF
Release, GLANCELOT_FUZZ: OFF
```

Real configurations on Windows: for Debug, and for Release with `/fsanitize=address`, `build.ninja` holds no `/guard:cf` or `/CETCOMPAT`, and `build_hardening` is not registered. RelWithDebInfo, with the decoder and the plugin built: no linker warning, `PASS 2 files have every protection`.

## Results on Linux

The repository's own `qt` and `sources` Docker stages, with a build of the three shipped targets; the image was removed afterwards. `build_hardening` and `build_hardening_tool` pass:

```
  counted checked library functions: 4, stack probes: 7     (glancelot)
  counted checked library functions: 2, stack probes: 5     (glancelot-decoder)
  counted checked library functions: 4, stack probes: 2     (libqtiff.so)
PASS 3 files have every protection
100% tests passed, 0 tests failed out of 2
```

## Hosted CI

On `03b036d`, the last commit before the merge of `main`, every hosted check passed: `viewer`, `linux-viewer`, both `core` jobs, `fuzz-smoke`, `guard` and `ci-ok`. The first run, on `1e2b4d6`, passed every test (84 on Windows, 83 on Linux), but both viewer jobs were red because the new tests were missing from `NO_QTEST`. The merged tip was not built on this PC; its hosted result is on PR 97.

## Decisions taken

- **All protections stay on, also for decoding.** JPEG and PNG are decoded by Qt's own DLLs, and there the .exe turns CFG and CET on for the whole process. So leaving our hot code out would save nothing there. The alternative is to drop one of them for the decoder, the process that reads untrusted files. The measured difference doesn't justify that. To drop one later, remove its option from the lists in `cmake/BuildHardening.cmake`.
- **The function follows the linked libraries by itself.** With a hand-written list, a new library could be forgotten, and the headers of the .exe wouldn't show it.
- **The script looks at the code too.** The C runtime's own objects have a stack cookie and a few guarded calls whatever our options are, so the header alone would pass. That is why it counts them (`RUNTIME_*` in the script).
- **`/guard:ehcont` is left out.** It wasn't asked for, and shadow stacks work without it.
- **RelWithDebInfo links with `/INCREMENTAL:NO`**, because it is a release configuration. Its links take a little longer.
- **The static libraries are shared with the tests**, so the tests link protected objects. The test programs themselves are built as before.
- **`EXPORT_COMPILE_COMMANDS`** is set on the shipped targets, so a Ninja or Makefile build folder now has a `compile_commands.json` with them.

## Unverified

- **Finished Debug and sanitizer programs on Windows.** They were configured, not built.
- Whether the cost in decoding is below 2 % (see "Speed"), and any cost on Linux, which was not measured. There only the plugin's binding changes.
- The native Windows display, a real graphics driver and native dialogs with CFG and CET on. The runs here were offscreen. Worth a look in the next manual test.
- `recovery_process` with shadow stacks on. It was left out here, and whether the hosted machine enforces them is not known. The full gate on this PC covers it.
- Processors without shadow stacks: Windows ignores the flag there.
- With the Visual Studio generator (hosted Windows job) there is no list of compile options, so `build_hardening` checks the files only.
- The unpacked Linux package. The script handles its layout on generated files.

## Open questions for the lead

None. `gate_scope.py` answers `docker=true` for this branch, so its full gate includes Docker.
