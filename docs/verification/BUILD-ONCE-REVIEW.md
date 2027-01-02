# BUILD-ONCE review: PR 183

**Verdict: APPROVED at `46f85060`** (see [Re-review](#re-review)). The rest of this document is the first review, of `b1f6f74c`.

**First verdict: CHANGES REQUIRED.** One point blocks: on Linux the shared objects are compiled with an option that neither the app nor the test programs had. It is one small block to remove. Two kinds of evidence are also missing before the merge. The choice of what is shared is right for every program of today.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this packet.
- **Reviewed:** `git diff caf9d0af8127cdd238e8be5c48a686a5b1041ebd b1f6f74ceadc3f22ad422c03f7c3595cae000df1` on `lead/build-once`.
- **How:** by reading, and with a small Python model of the CMake files. I built, configured and ran nothing.
- **Compile check:** `b1f6f74c` built completely on the Windows test machine, from an empty folder, 8 steps at a time, in 1092 s. Its tests were still running: 48 of 122 had finished when I looked. The log of the Linux run was still empty.

## Blocking

**1. `-fno-semantic-interposition` makes the shared objects differ from the app and from the earlier test programs** (`cmake/SharedTestObjects.cmake`, the `CMAKE_CXX_COMPILER_ID STREQUAL "GNU"` block in step 2).

The comment and the handoff say that an object library with Qt is compiled with `-fPIC` and a program with `-fPIE`, and that the option gives the optimizer the same freedom again. The compile lines in the Linux machine's logs of other packets show otherwise:

| Source in | Options, in this order |
| --- | --- |
| `glancelot` (`compare_controller.cpp`) | `-O3 -DNDEBUG -std=c++20 -fPIE` … hardening … `-fPIC` |
| `grid_ui_tests` (the same source) | `-O3 -DNDEBUG -std=c++20 -fPIC` |

The last option counts, so both are `-fPIC` code. An object library gets the same `-fPIC`. With the extra option, GCC may inline and optimize across functions in the shared objects where it may not in the app. The time budgets on Linux (`folder_grid`, `cache`, `fs_watch_budget` and others) would then measure faster code than the one that ships, and could pass where the app is too slow. It is the one case I found where a test passes on something else than before.

Fix: remove the block, its comment and the paragraph under "Decisions taken". Nothing takes its place. Windows isn't affected. The Linux run of `b1f6f74c` has the option in it, so its budget results don't count for the corrected head. Its other results do.

## Can a program get the wrong object?

I wrote a separate model that reads the CMake files and follows the includes, this time without comments. It gives the same numbers as the handoff: 107 programs, 1576 uses, 67 objects and 55 shared on Windows; 106, 1554, 67 and 55 on Linux. Examples, with the definitions that each source is compiled with after the change:

| Program | Its definitions (paths left out) | Objects |
| --- | --- | --- |
| `grid_ui_tests`, `fs_watch_ui_tests` | none | 22 plain |
| `shown_file_identity_tests` | `FS_WATCH`, `PERF_ENUM` | 6 with `FS_WATCH`, `directory_entry_model` with both, 12 plain |
| `file_opening_ui_tests` | `INSTANCE`, `FS_WATCH` | 3 with `INSTANCE`, 7 with `FS_WATCH`, 18 plain |
| `rating_badge_ui_tests` | `PERF_ENUM` | `directory_entry_model` with it, 21 plain |
| `culling_ui_tests` | `FS_WATCH` | 7 with it, 22 plain, among them `instance_router` without `INSTANCE`, as before |
| `recovery_tests`, `close_clean_slow_tests` | `RECOVERY` | 5 with it; 16 and 14 plain |
| `photo_canvas_tests` | `CANVAS` | `image_canvas` with it |

Before, each program compiled all its sources with all its definitions. A plain object differs from that only by definitions that its source and headers never name.

| Risk | Result |
| --- | --- |
| A missing definition or test hook | None today. The app's sources test only the five hooks, macros of Qt, the compiler and the system, and one that a header defines itself. No test for a `QT_…_LIB`, no `__has_include`, no `#include` of a macro |
| Different values of one definition | They become different objects. Should two get the same name, configuring stops |
| Include folders | The programs use `include`, `src/app`, `src/render`, `app`, `src/core` and `tests`. No header name occurs twice in the app's folders, and configuring stops if a test folder's header repeats one (see note 3 for subfolders) |
| Options | Programs with options of their own keep their own objects. Today no other option or property differs |
| A test's own version of a source | `platform_integration_test_adapter.cpp` includes the `.cpp` itself and stays apart. Listing both would fail at link time |
| moc | The headers go with their source. I found no header with a hook that its source doesn't also see, and no app header with `Q_OBJECT` left behind in a program. A mistake here is a link error. Resources and shaders stay with each program |
| Initialisers and link order | Objects are linked directly, so none is dropped as from a static library. The order changes, but the only initialisers I found that reach another file (the presentation window's factory, the `Q_COREAPP_STARTUP_FUNCTION`s) don't depend on it |
| An old object in the gate's kept folder | `scripts/build.ps1` configures first, so the sources are read again, and a changed definition changes the compile line. See note 2 for a build without that |

The second check, after the last line of `CMakeLists.txt`, finds a definition that is set late. It uses the same search through the sources as the first step, so a fault in the search blinds both. Only GCC's `poison` is independent of it, and a shared object on Windows has nothing like it.

**A new test file tomorrow** takes part by itself, and a new hook with `target_compile_definitions` is handled. Note 1 has the cases that aren't.

## Needed before the merge, without a change in the code

- **Fail-before evidence** (AGENTS.md, pre-handoff checklist). The logs of `mut-key`, `mut-late` and `mut-scan` are empty so far, so nobody has seen the new checks fail. All three are queued on `bcadc558`, and that commit doesn't compile on Linux: `fs_watch_decoder_fixture` lacks the include folder that came with the later merges (`build-once-bcadc558-build-first.log`, exit 95). `mut-key` and `mut-late` stop while configuring and aren't touched by that. `mut-scan` expects exit 95, which that commit gives anyway, so only the message `attempt to use poisoned "GLANCELOT_FS_WATCH_TESTING"` would prove something. Queue the three on the corrected head.
- **Build times before and after on both machines** (the queue row). Only Windows after exists, 1092 s. The run for the time before on Linux is queued on `b00fbeb8`, which has the same compile error and can't finish. It needs `caf9d0af`.

## Notes, not blocking

1. **Definitions and options that are dropped without a word.** None is in use today.
   - A definition that acts only through Qt's or the system's headers, such as `QT_FORCE_ASSERTS` (Qt's `qassert.h` asks for it). A test that sets it to have the app's `Q_ASSERT`s checked would link objects without them. GCC should stop, because Qt's header names a poisoned word, with the misleading advice to run CMake again. MSVC says nothing.
   - The property `COMPILE_FLAGS`, and options set after the call. Only `COMPILE_OPTIONS` is read, and only once.
   - Definitions, options and folders that come from a library of ours through a second library, and options and folders that come from one directly.

   Small remedy: let a program compile for itself if it has a definition that doesn't begin with `GLANCELOT_` or `OWN_PLUGINS_`, or `COMPILE_FLAGS`, and repeat the test for options in the final check.
2. **`cmake --build` alone on Windows.** If a header gets its first `#ifdef GLANCELOT_…_TESTING` after the last configure, the programs with that hook go on with the object without it. Before, this was right. The handoff names it; `BUILDING.md` should too.
3. **Headers in subfolders.** The check for equal names looks at a folder's own files only. `tests/fakes/glancelot/x.hpp` would hide `include/glancelot/x.hpp` from the program and not from the shared object.
4. **A simpler rule.** Share an object only between programs with the same set of definitions without a value, which today are exactly the five hooks. By my model that is 168 objects instead of 67, still against 1576. It needs no search for those definitions, ends note 2 and most of note 1, and removes much of the 369 lines. Definitions with a value are all paths, versions and the like for the tests; `poison` can go on guarding those. The price is about 100 compile steps. I would take it, but the present way is correct.
5. **A plain object library isn't enough.** The 107 programs have 49 different lists of app sources. One library for all would give programs sources that they don't list, and named libraries would mean edits in about 50 files that other packets change. One library for each source is a fair choice.
6. **Eight compile steps.** They fit the Windows test machine: it has just done the whole build with 8 steps and at most 4 links. Its memory use isn't recorded. On a contributor's PC with 8 threads and 8 GB, eight compilers at the handoff's 0.5 to 0.7 GB take 4 to 6 GB, and the script has no way to ask for fewer, while `scripts/linux-bootstrap.sh` has `--jobs`. A `-Jobs` parameter, or a limit of one step for each 2 GB, would do.

7. **Texts to update.** The handoff and the pull request still say that nothing has been built, and the handoff names `b00fbeb8` as the base. It is `caf9d0af`.
8. **Order.** The queue row puts this packet after PARALLEL-TESTS, so that the gain of each is measured by itself. PR 140 is still open. The lead keeps that order or records the exception.

## The shipped program, the package and BUILDING.md

- `glancelot`, `glancelot-decoder` and the TIFF plugin keep their sources, options and definitions: only programs with a source in `tests/` take part, and the call is inside `if(BUILD_TESTING)`. Nothing new is installed. The link pool changes how many links run at once, not their commands.
- `BUILDING.md` isn't changed and nothing in it is wrong now; its `--parallel 4` is for Linux. A sentence on the shared objects and on note 2 is missing.
- The four files are within the row's grant, except `scripts/build.ps1`, which the lead owns anyway. Joining PR 140 gives no conflict in the files of this packet.

## Unverified

What the verdict depends on:

- **From the Linux run of `b1f6f74c`:** configuring prints 106 programs, 1554 uses, 67 compiled and 55 shared; everything builds, with no "attempt to use poisoned"; and all tests without the label `budget` pass. For the objects with hooks these count most: `fs_watch`, `late_baseline`, `culling_ui`, `perf_enum`, `shown_file_identity`, `recovery`, `recovery_controller`, `tabs_recovery`, `close_clean_slow`, `single_instance`, `file_opening_ui` and `photo_canvas`.
- **From the corrected head:** a Linux build and the budget tests. The full gate with Docker gives both.

Also open:

- **The rest of the Windows tests.** `recovery_process` is red there because an SSH session has no screen (told by the lead); it needs the gate's own run.
- **The hosted Windows job.** It configures without naming a generator, so presumably with Visual Studio's project files instead of Ninja. Nobody has built this change that way.

## Re-review

**Verdict: APPROVED** for `46f85060c3f130dc6c8e1cec544449eb2eef9dd9`. Same reviewer, a mechanical fix.

- **Reviewed:** `git diff b1f6f74c 46f85060`, one commit, two files. Read only; I ran nothing.
- **Blocking point 1 is settled.** The block with `-fno-semantic-interposition` and its comment are gone, and so is the handoff's paragraph. The guard header with the poisoned names is now the only option that a shared object gets of its own, and it changes no code. Nothing else in the CMake code changed.
- **The handoff** names the right base and no longer says that nothing has been built. Its grant check still has `b00fbeb8`, which doesn't matter.

The approval is of the code. The lead checks these results before posting the status:

- the three fault runs on `46f85060`, `mut-scan` by its message;
- what "Unverified" lists from the Linux run of `b1f6f74c`, and a Linux build and the budget tests of this head;
- the build times before the change, on `caf9d0af`.

Decided by the lead: notes 1 to 3 and 6 become a follow-up row, note 4 isn't taken now, and for note 8 this packet may land before PARALLEL-TESTS.
