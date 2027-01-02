# QML-GC-CRASH review: PR 190

**Verdict: APPROVED**, once the rows below are read. Nothing blocks. Six notes.

- **Reviewer:** a fresh-context Opus subagent. I implemented none of this.
- **Reviewed:** `git diff 96f96d4f3c5d3e53929088befee05ab0c3666a4c 88c0bd8d4abc545ed4017c4d30b38a9564097d32`, the merge commit `88c0bd8d` against both parents (`ef93898f`, `96f96d4f`), and Qt 6.8.3's `qv4engine.cpp` and `qv4mm.cpp`.
- **By reading only.** When I wrote this, no log of this code tip had any content, so it isn't known to compile.

## What I checked

| Question | Answer |
| --- | --- |
| In place before the first QML engine? | Yes. They are set in `main()` before the first Qt application object, so before any thread of the app. `QQmlApplicationEngine engine` is the only engine in `app/`, `src/` and `ui/`, and there is no `WorkerScript` |
| Gone afterwards on every path? | Yes. Either `qmlSettings.reset()` right after the engine, or the destructor on each early `return` (help, version, associations, settings maintenance, an error, files handed to another window). Only variables that this object set are removed |
| Safe mode | `prepareSafeEnvironment()` runs while they are set and touches neither. The app never starts itself again, so nothing can inherit them that way |
| When does Qt read them? | `QV4_FORCE_INTERPRETER` once in the process, for the engine with number 1 (`initializeStaticMembers`). `QV4_GC_TIMELIMIT` in the constructor of `GCStateMachine`, so for **each** engine. With 0, `transition()` runs all states in one loop |
| Threads | Adding happens before any thread. Removing happens while worker threads run. `qunsetenv` and Qt's own reads share a lock. For reads outside Qt: glibc moves the later entries down and frees nothing, so a reader could at worst miss a variable for a moment, and not crash (from knowledge of glibc, not checked in its source). Windows' C runtime locks both |
| Child processes in between | The waiting decoder can start in that time, and `--file-associations` starts `update-desktop-database`. Both inherit the variables. Neither runs QML, so it does no harm |
| The merge | Against `96f96d4f`, the diff holds only this packet's lines, so nothing of batch 25 is lost. Against `ef93898f`, `collectQmlMemoryInOneGo()` and `qml_gc_time_limit` are replaced on purpose, and everything else of the packet is there |
| The choice | The logs of `ef93898f` agree with the handoff: budget 14 of 14, snippets passed, provoke 32 of 33. `gcp_app` ends with `replay_deadline` in every variant I looked at, and no crash is in the log |

## The tests

Each row can fail. Fault 2 (nothing set) reaches the compare of `qml_made_with`; fault 3 (never removed) passes that one and reaches `qml_variables`. A version that overwrites a person's value would turn the second and third row red.

## Notes, none blocking

1. **A removal that comes too early stays green.** `qmlMadeWith` is read before the engine is made. With `qmlSettings.reset()` one line higher, the engine would be made without both settings, and every row would still pass. Read the value after the engine is made and before the reset.
2. The comment in `startup_environment.hpp` says that Qt reads both variables "only then". A second engine made later would get Qt's slices again. Say so there, for whoever adds one.
3. The same comment says that no program that the app opens gets them. True for what a person opens; the decoder and `update-desktop-database` can have them.
4. `QmlEngineSettings` was written in the merge commit. So the runs of `ef93898f` measured the two settings, but not this code. Only the waiting runs do.
5. The handoff still names `ea6a0185` as the code tip and `89e800ca` as the base, and "What the packet does" describes the function and the report entry that are gone. The pull request's title names only half of the choice.
6. Time budgets with the interpreter have run only on Linux.

## Rows that must be as follows

| Run | Expected |
| --- | --- |
| `choice` | All green. `qml_memory_start` with the rows `nothing set`, `a limit is set`, `the interpreter is set`, and `everyTestProgramGetsIt` |
| `choice-fault2` | All four **red**. The first three at the compare of `qml_made_with` (`- -` in place of `0 1`, `7 1`, `0 yes`), not because the program failed to start |
| `choice-fault3` | The first three **red** at the compare of `qml_variables` (`0 1`, `7 1`, `0 yes` in place of `- -`, `7 -`, `- yes`). `everyTestProgramGetsIt` **green** |
| Windows, `qml-choice` | The same four rows of `qml_memory_start` green |
| Windows, that run or the full gate | The budget tests green with the interpreter: `input_ui`, `folder_grid`, `recovery_controller`, `cache`, `window_slots`, `fs_watch`, `fs_watch_budget` |

## Unverified

Everything that needs a build. That the crash on Windows had this cause: the handoff says so too.
