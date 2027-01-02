# QML-GC-CRASH: a crash in Qt's clean-up of QML memory

- Branch `claude/qml-gc-crash`, base `89e800ca` (`origin/main`), not stacked.
- Code and tests: `ea6a018512ca63b0bd7701862699f4f25f66f422`. Later commits change only this document.
- **Nothing was compiled or run when this was written.** Four Linux runs of that commit are queued; a Windows plan is ready. "Runs" says what each of them decides.
- **The setting is a likely help against the crash, not a proven fix.** One known fault in Qt 6.8.3 fits the crash as well and isn't touched by it.

## What was seen

`restart_report_ui_tests` ended once with 0xc0000005 on Windows, in `theNoticeFitsBesideAPanel`, on a commit that joined batches 21 to 24.

Read from the addresses in the log and the instructions of the same `Qt6Qml.dll` (6.8.3, MSVC 2022):

- The instruction at 0x1ba230 belongs to the collector's state **MarkJSStack**. `getUsedMem` in the log is only the nearest exported name. The state walks the JavaScript stack and reads the mark of each value that looks like a pointer. Here the memory that such a value points to wasn't there.
- `runGC` does nothing while a collection is under way. So this was the first slice of a new collection.
- `ArrayData::sort` in the log is a nearest name too, for 46 KB of code with all built-in array functions. `sort` enlarges an array only if it has gaps, and the array in `ui/Main.qml` is a fresh `slice()`. The caller was more likely `slice`, `map`, `filter`, `push` or the like.

So a value on the JavaScript stack was stale or garbage. Our own code never writes to that stack. It lies in its own pages, so an overrun in the ordinary heap is an unlikely cause. It isn't excluded.

## Which faults of Qt 6.8.3 fit

All read in Qt's repository. The last column names the first open-source 6.8 with the fix, or else the first newer release that I found it in.

| Fault | Needs slices? | Fix in Qt | Release |
|---|---|---|---|
| A copied persistent value isn't marked; `Qt.callLater` can do it, and `ui/` calls it often (QTBUG-152994) | yes | `910b0ddbc4`, December 9, 2026 | 6.13.0-beta1 |
| An object that C++ moves or takes over during a collection is destroyed (QTBUG-152364) | yes | `7b661c13ba`, December 3, 2026 | 6.13.0-beta1 |
| A value put into a `WeakMap` during a collection is freed; `ui/` uses none | yes | `5f1791bb7b`, December 9, 2026 | none yet |
| Compiled JavaScript leaves garbage on the stack after `object.name = value` | **no** | `4c1054b0f9`, September 29, 2026 | 6.12.1 |
| Stack places that aren't filled yet are read, for example with `f(...list)` | **no** | `af85ebab8d` | 6.8.5 |
| The same after an exception in compiled JavaScript | **no** | `35bfbf1aef` | 6.8.5 |
| Values of QML that was compiled ahead aren't marked | **no** | `41e54965f3` | 6.8.5 |

QTBUG-138621, the first suspect, doesn't match. Its fix is about an engine that is destroyed during a collection.

The fourth row needs an assignment to a property right before a block whose variable a function inside it keeps. A rough search of `ui/` found no such place. It doesn't see every form.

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

## Runs

The patches aren't in the repository.

| Run | What it does | Expected |
|---|---|---|
| tip | `qml_memory_start`, `recovery_startup`, `theme_contrast`, `restart_report_ui` | all green |
| fault | see "Fail-before" | `qml_memory_start` red in all three |
| provoke | `qml_gc_provoke` runs small programs in child processes, with and without the setting, the interpreter and a collection at each allocation. `restart_report_ui` runs with a full collection inside the layout code | see below |
| measure | grid of 10,000 files, 400 pages, 600 jumps, 900 steps through 300 photos, with Qt's own limit and with 0, twice each | numbers only |

How to read the `RESULT` lines of provoke:

- `values` or `weakmap` crash or give a wrong value with the default or 1, and are ok with 0: the setting covers the faults that need slices.
- `setter` or `spread` crash with `aggressive=1` and limit 0: the setting doesn't cover the other kind. If `setter` is ok with `interpreter=1`, the JavaScript compiler is the cause.
- `layout`, or `restart_report_ui` in this run, crashes: our own code meets a fault that the setting doesn't cover. Then the setting isn't enough.
- Everything is ok: that decides nothing. A collection that starts inside a built-in function is not the same as the `gc()` that this run puts between two statements.

Windows: the same. A second plan, for the commit that crashed (`b1f6f74c`), runs `restart_report_ui` 12 times each with a limit of 5 (Qt's own), 1 and 0. Of seven targeted Windows runs in the logs, on different commits, one crashed. Twelve clean runs exclude only a rate above about 22 %, so this can't prove the setting.

What would prove the cause: a crash dump with Qt's symbols, which shows the value on the JavaScript stack and who left it there.

## The pauses

- There is no `QV4_MM_STATS` in 6.8.3. `QT_LOGGING_RULES="qt.qml.gc.allocatorStats.debug=true"` prints `Marked object in N us` for each call from an allocation. With limit 0 that is the whole collection. `qt.qml.gc.statistics` prints memory only, at the end.
- With slices, the last step frees everything in one piece, and a collection can be forced to its end. So the longest pause today isn't 5 ms either.
- A collection starts when the heap has grown to about twice what was in use after the last one.
- Estimate: 10 to 30 MiB in use, because the grid makes tiles only for what is visible and the file list is in C++. The measuring run gives the real number, in its "one go" rows only: with slices, Qt prints the memory in use before the collection has finished. The run draws in software without a screen, so its times are those of a virtual machine.

## Decisions taken

- The variable, not a change to Qt and not a call to a private class. Nothing else in 6.8.3 sets the limit from outside.
- 0, not a very large limit: with any limit above 0, Qt still stops once in the middle and lets the app work.
- Keep the setting even if the longest collection is over 4 ms: a late frame is better than a crash. Then a small packet of its own collects in a quiet moment, about a second after the last input and only if the heap has grown, so that a collection rarely falls into scrolling.
- The JavaScript compiler stays on. Turning it off (`QV4_FORCE_INTERPRETER`) would cover the fourth row and slow every script down. That needs proof first.

## Open questions for the lead

- **A newer Qt.** 6.8.9 isn't there for open-source users. The newest open-source 6.8 is 6.8.6 (November 24, 2026), which came about a year after the commercial one. It has the three fixes marked 6.8.5, but not the other four. 6.8.9 would bring at most part of them, and with the same delay not before the middle of 2027. 6.12.1 has the fourth row. 6.13.0-beta1 has all but the third.
- **If provoke shows that the setting isn't enough,** the choice is between 6.8.6, 6.12 or later, and the interpreter.

## Unverified

- Everything under "Runs", and every time and size.
- The page of the bug tracker couldn't be read. What is said about the bugs comes from the commits that fix them.
