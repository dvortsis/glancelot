# QML-GC-CRASH: a crash in Qt's clean-up of QML memory

- Branch `claude/qml-gc-crash`, stacked on `lead/integrate-25`. The first two steps ran on `89e800ca` (`origin/main`).
- First step: `ea6a0185` and its function `collectQmlMemoryInOneGo()`. The class `QmlEngineSettings` replaced it with the choice, so the runs before January 2, 2027 didn't use that class.
- **The setting alone isn't enough.** With a collection at every allocation, a copy of our layout code crashes in compiled JavaScript with the setting and without it. With the interpreter it doesn't.
- The second step is done, and the lead chose the interpreter with limit 0. See "The choice".

## What was seen

`restart_report_ui_tests` ended once with 0xc0000005 on Windows, in `theNoticeFitsBesideAPanel`, on a commit that joined batches 21 to 24.

Read from the addresses in the log and the instructions of the same `Qt6Qml.dll` (6.8.3, MSVC 2022):

- The instruction at 0x1ba230 belongs to the collector's state **MarkJSStack**. `getUsedMem` in the log is only the nearest exported name. The state walks the JavaScript stack and reads the mark of each value that looks like a pointer. Here the memory that such a value points to wasn't there.
- `runGC` does nothing while a collection is under way. So this was the first slice of a new collection.
- `ArrayData::sort` in the log is a nearest name too, for 46 KB of code with all built-in array functions. `sort` enlarges an array only if it has gaps, and the array in `ui/Main.qml` is a fresh `slice()`. The caller was more likely `slice`, `map`, `filter`, `push` or the like.

So a value on the JavaScript stack was stale or garbage. Our own code never writes to that stack. It lies in its own pages, so an overrun in the ordinary heap is an unlikely cause. It isn't excluded.

## Which faults of Qt 6.8.3 fit

All read in Qt's repository. The last column names the first open-source release with the fix.

| Fault | Needs slices? | Fix in Qt | Release |
|---|---|---|---|
| A copied persistent value isn't marked; `Qt.callLater` can do it, and `ui/` calls it in 82 places (QTBUG-152994) | yes | `910b0ddbc4` | 6.13.0-beta1 |
| An object that C++ moves or takes over during a collection loses its QML properties (QTBUG-152364) | yes | `7b661c13ba` | 6.13.0-beta1 |
| A value put into a `WeakMap` during a collection is freed; `ui/` uses none | yes | `5f1791bb7b` | none yet |
| **Compiled JavaScript leaves garbage on the stack after `object.name = value`** | **no** | `4c1054b0f9` | 6.12.1 |
| Stack places that aren't filled yet are read, for example with `f(...list)` | no | `af85ebab8d` | 6.8.5 |
| The same after an exception in compiled JavaScript | no | `35bfbf1aef` | 6.8.5 |
| Values of QML that was compiled ahead aren't marked | no | `41e54965f3` | 6.8.5 |
| Memory that an `onDestruction` handler takes during the sweep is given away again (QTBUG-149512) | no | `059ee9db91` | 6.12.1 |

The fixes of the first three are in Qt's 6.12 branch since December, so the release after 6.12.1 should have them. 6.8.4 to 6.8.6 are published as source only.

QTBUG-138621, the first suspect, doesn't match. Its fix is about an engine that is destroyed during a collection.

The fourth row needs an assignment to a property right before a block whose variable a function inside it keeps. A rough search of `ui/` found no such place, but the copy of our layout code crashes, so the search was too narrow.

## What the packet does

- `app/main.cpp` calls `collectQmlMemoryInOneGo()` (`app/startup_environment.*`) before any thread and any engine. It sets `QV4_GC_TIMELIMIT=0` unless the variable is set. Qt reads it in the constructor of `GCStateMachine`, once for each engine. Unset means 5 ms, and 0 or less means no limit: all states run in one call.
- `cmake/TestLabels.cmake` gives every CTest test the same value. A test that names the variable itself keeps its own.
- `--report` has a new entry, `qml_gc_time_limit`: the value right before the engine is made.
- `docs/TESTING.md` names the variable for tests started by hand.

**A weakness of 0 in 6.8.3:** objects that JavaScript stores while a collection destroys QML objects can lose their children (fixed later, `549983a2bd`). In `ui/`, the `Component.onDestruction` handlers store only numbers and booleans, and `createObject` names a parent. New handlers should stay like that.

## Files

Granted: `app/`, the tests' environment (`cmake/TestLabels.cmake`), `tests/qml_memory_start_tests.cpp` and `cmake/QmlMemoryStartTests.cmake` (new), one line in the root `CMakeLists.txt`. Not named in the brief: one sentence in `docs/TESTING.md`.

`cmake/TestLabels.cmake` is a file of the lead.

## Tests

`qml_memory_start` starts the shipped program without the variable, which CTest would otherwise pass on, and expects 0. With 7 set it expects 7. A third check expects 0 in its own environment.

**Fail-before:** the fault run takes the call and the CTest entry away and clears the variable. All three checks must be red.

## First step: results

Linux, commit `ea6a0185`. The patches aren't in the repository.

| Run | Result |
|---|---|
| tip | `qml_memory_start`, `recovery_startup`, `theme_contrast`, `restart_report_ui`: 4 of 4 passed |
| fault (see "Fail-before") | `qml_memory_start` failed in all three checks, as it should |
| provoke, a collection at every allocation | `setter` (Qt's own example of the fourth row) and `layout` (a copy of our `place()`) crash in compiled JavaScript, at limit 0 and at Qt's own. Both are ok with the interpreter |
| provoke, the rest | `spread` and `values` ok everywhere; `weakmap` wrong at limit 1 only; `restart_report_ui` passed with `gc()` in the layout code |
| measure, grid of 10,000, 600 jumps | limit 0: median 16 ms, longest 21 to 23 ms. Qt's own slices: median 5 to 6 ms, longest 7 to 11 ms |
| measure, 900 steps through photos | limit 0: 583 collections, median 10 ms. Nearly two steps in three start one |

## Second step

One patch builds all of it. Four variants: compiled JavaScript or the interpreter, each with limit 0 and 5 (Qt's own).

| Run | What it does | What it decides |
|---|---|---|
| snippets | The small programs again, with a new one for `Qt.callLater`, and with collections that begin at random allocations | `setter` and `layout` must crash compiled and be ok with the interpreter. `later` shows whether the slices alone can do harm |
| provoke | The real window. `gcp_every_*`: 31 actions (layout, grid, filter, settings, displays, compare, tabs) with a collection at every allocation, at most five seconds each. `gcp_steps_*` and the UI tests of dialogs, export, copying and layouts: collections at random allocations. `gcp_app`: the shipped program, whose QML is compiled ahead | No crash with the interpreter. A failed check says nothing here, because the collections slow the tests down |
| measure | `gcm_steps_*`: work of the interface thread for each page, jump, turn of the wheel, key in the filter and photo step, in turns. The fourth round shows the pauses. `gcm_app`: first photo in the window and a replay, in the shipped program | Whether the interpreter costs more than about 2 ms a step in the median |
| budget | The seven tests with time budgets, with the interpreter at both limits | All green |

The tests load QML as source, so all of it runs as JavaScript there. The shipped program has part of it compiled ahead, and the interpreter doesn't change that part. The step times are therefore the worst case for the interpreter.

**The interpreter and the last two rows of the table:** it doesn't help against them. `gcp_app` runs the shipped program with and without the code that is compiled ahead. The four `Component.onDestruction` handlers in `ui/` store only numbers and booleans, and the objects they belong to end with their parents, not in a collection. So the last row should not reach us.

Windows: the same runs, and a second plan for the commit that crashed (`b1f6f74c`) with `restart_report_ui` 12 times in each variant. Of seven targeted Windows runs in the logs, on different commits, one crashed. Twelve clean runs exclude only a rate above about 22 %.

What would prove the cause: a crash dump with Qt's symbols, which shows the value on the JavaScript stack and who left it there.

## The choice

January 2, 2027, by the lead: **the interpreter, and each collection in one go.** Linux runs of the second step, on `ef93898f`:

| Run | Result |
|---|---|
| provoke, 33 programs | No crash and no wrong value in any variant, in the real window too. 32 passed. `gcp_app` failed in every variant because its last scene runs into the replay's own deadline |
| snippets | Crashes only with compiled JavaScript. `weakmap` is wrong at limit 1 only |
| budget, 14 programs | All passed, with the interpreter at both limits |
| measure, photo step, median | 16.5 ms today, 21.0 ms with the choice, 17.0 ms with the interpreter and Qt's own limit |
| measure, photo step, 95 of 100 | 24.4 ms today, 25.4 ms with the choice |
| measure, page, jump, wheel, key in the filter | 0 to 5 % slower than today |

- The interpreter takes away the crash that the small programs show. Limit 0 takes away the slices, whose two faults (first two rows of the table above) the code can't rule out for us. So the choice covers both, for about 4 ms in the median photo step without a graphics card.
- The app sets both variables before any thread starts, and takes them back once its QML engine is made. Qt reads them only then, so programs that the app opens don't get them. A value that is set already stays.
- `--report` has `qml_made_with` and `qml_variables` in place of `qml_gc_time_limit`.
- **Fail-before, second part:** the fault run clears both variables at the start and takes both CTest entries away. Every row must be red.
- Windows is unverified until its run.

## The pauses

- There is no `QV4_MM_STATS` in 6.8.3. `QT_LOGGING_RULES="qt.qml.gc.allocatorStats.debug=true"` prints `Marked object in N us` for each call from an allocation. With limit 0 that is the whole collection. `qt.qml.gc.statistics` prints memory only, at the end.
- With slices, the last step frees everything in one piece, and a collection can be forced to its end. So the longest pause today isn't 5 ms either.
- A collection starts when the heap has grown to about twice what was in use after the last one.
- In use in the measuring run: 5.7 MiB after a collection, 11.4 MiB reserved. The run draws in software without a screen, so its times are those of a virtual machine.

## Decisions taken

- The variable, not a change to Qt and not a call to a private class. Nothing else in 6.8.3 sets the limit from outside.
- 0, not a very large limit: with any limit above 0, Qt still stops once in the middle and lets the app work.
- `QV4_FORCE_INTERPRETER`, not a high `QV4_JIT_CALL_THRESHOLD`. In 6.8.3 the first sets the second to the largest number, for the whole process, when the first engine is made. So both do the same, and the name of the first says what it is for.
- Qt's own slices only if a run and the code both say that the first two rows can't reach us. The code doesn't say so: `ui/` asks `Qt.callLater` for the same function again and again, and eight calls pass a function that nothing else holds.

## Open questions for the lead

- **A newer Qt.** 6.12.1 (November 2026) is the first open-source release with the fix of the fourth row, and it has all rows marked 6.8.5 too. It lacks the first three, so limit 0 would stay until the next 6.12 release. What changes for us: the TIFF plugin is pinned to the exact Qt version and built from Qt's source, and the private headers that we use, the build workflows, the Dockerfile, the notices and the list of components name 6.8.3. Every UI test has to run again.

## Unverified

- Everything under "Second step".
- Windows: nothing has run there.
- The page of the bug tracker couldn't be read. What is said about the bugs comes from the commits that fix them.
