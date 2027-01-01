# BUILD-ONCE handoff

- **Branch:** `lead/build-once`, base `lead/integrate-24` at `b00fbeb8b96931e3ff33b4dda50512256800ddf2`. The code is `bcadc558278509f79ebc8f32cff0dae2d8cbeeb4`; later commits are documents only.
- **State:** nothing has been built yet. The CMake code was written and read, not run. Everything below that a machine must show is marked as open.

## What changed

- `cmake/SharedTestObjects.cmake` (new): `glancelot_share_test_objects()` runs once after the last target. It finds the app sources that the test programs list, compiles each once into an object library `shared_<source>`, and gives each program that object instead of the source and its headers.
- `CMakeLists.txt`: the call, and a job pool that allows four links at a time.
- `scripts/build.ps1`, line 45: as many compile steps as the machine has threads, at most 8, instead of 4.

No test, program, label, source file or feature file changed. A test program still lists the sources it needs, and a new one shares them without doing anything.

## Numbers

Counted from the CMake files with a script that reads them without running CMake (Windows; Linux in brackets). These are `.cpp` files that the files name. The generated ones (moc, resources, shaders) come on top.

| | Before | After |
| --- | --- | --- |
| Compile steps | 1807 (1782) | 298 (295) |
| of them app sources in test programs | 1576 (1554) | 67 (67) |
| `viewer_controller.cpp` | 79 | 3 |

107 test programs (106 on Linux) list app sources. Of the 67 objects, 55 are shared and 12 have one user, which goes on compiling them itself. The 55 libraries add 55 small moc steps.

The 30 sources that were compiled most often, on Windows. The app's own compile step is in both columns. "Apart for" names the definitions (`GLANCELOT_…_TESTING`) with objects of their own.

| Source | Before | After | Apart for |
| --- | --- | --- | --- |
| `src/app/window_slot.cpp` | 85 | 2 | - |
| `src/app/settings_file.cpp` | 85 | 3 | RECOVERY |
| `src/app/decode_client.cpp` | 80 | 3 | FS_WATCH |
| `src/app/compare_follow.cpp` | 80 | 3 | FS_WATCH |
| `src/app/decode_cache.cpp` | 79 | 2 | - |
| `src/app/compare_surface.cpp` | 79 | 2 | - |
| `src/app/compare_session.cpp` | 79 | 2 | - |
| `src/app/recovery_ux.cpp` | 79 | 3 | FS_WATCH |
| `src/app/viewer_controller.cpp` | 79 | 3 | FS_WATCH |
| `src/app/compare_controller.cpp` | 79 | 3 | FS_WATCH |
| `src/app/directory_entry_model.cpp` | 67 | 5 | FS_WATCH; PERF_ENUM; FS_WATCH, PERF_ENUM |
| `src/app/file_operation_service.cpp` | 62 | 2 | - |
| `src/app/theme_manager.cpp` | 56 | 2 | - |
| `src/app/filmstrip_model.cpp` | 56 | 2 | - |
| `src/app/folder_tree_model.cpp` | 55 | 2 | - |
| `src/app/pane_layout.cpp` | 54 | 2 | - |
| `src/render/image_canvas.cpp` | 54 | 3 | CANVAS |
| `src/app/startup_window_geometry.cpp` | 51 | 2 | - |
| `src/app/monitor_customization.cpp` | 50 | 2 | - |
| `src/render/presentation_window.cpp` | 50 | 2 | - |
| `src/app/favorites_model.cpp` | 49 | 2 | - |
| `src/app/folder_history.cpp` | 49 | 3 | FS_WATCH |
| `src/app/selection_export_service.cpp` | 18 | 2 | - |
| `src/app/operation_journal_format.cpp` | 14 | 2 | - |
| `src/app/operation_journal_reconcile.cpp` | 14 | 2 | - |
| `src/app/mutation_journal.cpp` | 14 | 2 | - |
| `src/app/operation_journal.cpp` | 14 | 2 | - |
| `src/app/thumbnail_service.cpp` | 7 | 3 | FS_WATCH |
| `src/app/restart_report.cpp` | 6 | 2 | - |
| `src/app/settings_recovery.cpp` | 5 | 2 | RECOVERY |

**What differs between the programs**

- *Definitions:* the shared sources look at five: `GLANCELOT_FS_WATCH_TESTING`, `_PERF_ENUM_TESTING`, `_RECOVERY_TESTING`, `_INSTANCE_TESTING` and `_CANVAS_TESTING`. Paths such as `GLANCELOT_TEST_SOURCE_DIR` and `GLANCELOT_DECODER_PATH` are read by test sources only.
- *Include folders:* a choice of `include`, `src/app`, `src/render`, `app`, `src/core` and `tests`. No header name occurs in two of them, so the choice doesn't change which header a source gets. Shared objects use the app's folders plus `app`.
- *Options:* only the two fuzz programs have any. They keep their own objects.
- *Qt modules:* no app source asks which modules are linked (`QT_…_LIB`, `__has_include`). Shared objects are compiled with the app's modules; each program links what it linked before.

## What keeps a program from getting the wrong object

1. On each configure, the definitions that count are read from the source and all project headers it includes, in the branches for every system. A quoted include that can't be found stops the configure.
2. After the last line of the root `CMakeLists.txt`, `glancelot_check_shared_test_objects()` compares the finished programs with the objects that they link, in both directions. It also refuses a test folder's header with the name of an app header.
3. On GCC and Clang, each shared object is compiled with `#pragma GCC poison` for the definitions of its programs that it doesn't have. Looking at one of them is then a compile error. This doesn't depend on steps 1 and 2. MSVC has no such thing.

**Fail-before (queued, open).** Each run must fail as written here:

| Tag | Fault | Must show |
| --- | --- | --- |
| `mut-key` | `GLANCELOT_RECOVERY_TESTING` is ignored when objects are chosen | exit 94, "… looks at it, but … links shared_…, which is compiled without it" |
| `mut-late` | `pathbar_ui_tests` gets `GLANCELOT_FS_WATCH_TESTING` after the call | exit 94, the same message for `pathbar_ui_tests` |
| `mut-scan` | includes aren't followed, so steps 1 and 2 are blind | exit 95, `attempt to use poisoned "GLANCELOT_FS_WATCH_TESTING"` in `decode_client.hpp` |

## Runs (queued on the Linux machine, all open)

| Name and tag | What | Must be |
| --- | --- | --- |
| `build-once`, `build` | everything, from an empty folder, 8 at a time | built; note "built in … s" |
| `build-once` | all tests without the label `budget`, three at a time | green; a red test must be compared with the base before it counts against this change |
| `build-once-before`, `build-before` | the base, from an empty folder, 8 at a time | built; the time to compare with |
| `build-once-mut-key`, `-mut-late`, `-mut-scan` | the three faults above | red as listed |

The base run only gives the time to compare with; it runs no tests. If a test is red in `build-once`, run that test alone on the base. It takes the machine for about half an hour and can be taken out of the line.

CMake prints the numbers, on Linux "Test programs: 106 list 1554 app sources, compiled 67 times, 55 of them shared". That line is in the configure output in the machine's build folder, not in the log.

On Windows, a plan for two runs (base and head, whole build, the tests of each kind of object, two of the faults) is ready with the lead.

## Decisions taken

- **Object libraries, one for each source.** A static library would leave out objects that nobody names and could take another copy of a function than before. One object library for everything would give programs sources that they don't list, which costs link time and could clash with a stand-in of the test's own. With one library for each source, a program links the same set of objects as today.
- **One pass at the end instead of edits in about 50 files.** It doesn't touch the lines that other packets change, and later tests take part by themselves. The price is that a program's list no longer shows where the object comes from; the head of the new file says it.
- **Objects go in with `$<TARGET_OBJECTS:…>`, not as linked libraries,** so that a test's own sources see the same include folders and definitions as before.
- **The product stays apart.** `glancelot` and `glancelot-decoder` compile their own sources with the hardening options. Only programs with a source in `tests/` take part.
- **`-fno-semantic-interposition` for shared objects on GCC.** Object libraries with Qt are compiled with `-fPIC`, programs with `-fPIE`. Without the option GCC would inline less than in the app, which the time budgets might notice.
- **8 compile steps, 4 links.** The Windows machine has 8 threads and 16 GB. A compile step with Qt Quick's private headers should take 0.5 to 0.7 GB at most, and a link without link-time optimisation a few hundred MB, so about 7 GB together. Links mostly wait for the disk. These are estimates, to be measured.
- **No `/FS`, `/Z7` or `/bigobj`.** A Release build here writes no PDB, and the files are the same as before.
- **No precompiled headers.** Each app source is compiled two to five times now, so there is little left to gain there, and they can hide a missing include.
- **No new CTest entry.** The check runs in the configure step, so the list of tests is the same.

## Expected conflicts

None with PR 140 in the CMake files: this change adds lines near the top of `CMakeLists.txt` and after `image_plugin_list`, away from test properties. In `scripts/build.ps1`, PR 140 adds lines a little further down; Git should join that by itself.

## Grant check

`git diff --name-only b00fbeb8..HEAD`: `CMakeLists.txt`, `cmake/SharedTestObjects.cmake`, `scripts/build.ps1` (line 45) and this file.

## Open questions for the lead

- The next gain is in the resources: about 50 test programs each compile the same theme, fonts and pictures and run the shader tool on the same two shaders. It means a change in each feature file, so it isn't in here.
- ccache or sccache would make a build after a small change much faster. It is a new tool and needs the user's OK.
- `Dockerfile` and `build.yml` still build with `--parallel 4`. The Linux machine could take more.

## Unverified

- Everything that needs a build: configure, compile, link, tests, build times and memory on both machines, the hosted Visual Studio build, and the three faults.
- On Windows, a definition in a header that changed since the last configure isn't noticed by a bare `cmake --build`. `scripts/build.ps1` always configures first.
