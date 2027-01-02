# WINDOW-START-COST review: PR 202

**Verdict: APPROVED**, once the rows and the two numbers below are as they should be. Nothing in the code blocks. Six notes.

- **Reviewer:** a fresh-context Opus subagent. I implemented none of this.
- **Reviewed:** `git diff 96f96d4f3c5d3e53929088befee05ab0c3666a4c...ff3dcde227f915ab644da0ecf0e12410b2bc2b9b`, and the patches of the waiting runs.
- **By reading only.** When I wrote this, the runs of `b0cfe456` had no output, so this code isn't known to compile and the gain isn't measured. `ff3dcde2` differs from `b0cfe456` in one comment and the handoff, so those runs count for it.

## The list that `commands()` keeps

| What can change it | Is the list made anew? |
| --- | --- |
| A shortcut set, cleared or refused | Yes. The kept list belongs to a copy of `d->bindings`, and each read compares the contents. No caller has to report a change |
| A save that fails later, and shortcuts that another window saved | Yes. Both are written into `d->bindings` before `bindingsChanged` |
| Import, a section reset, "reset all", "restore defaults" | Yes. All end in `load()` or `resetBindings()`, which write `d->bindings` |
| Language | Yes. Qt sends `LanguageChange` to the application at once when a translator is installed or removed, and the filter sees it before the next read. The app itself does that only at its start, before the controller exists |
| A text that depends on state | There is none. A row comes from the fixed registry, the shortcut and the translation |

- **Stale list:** I found no way to one. QML reads again on `bindingsChanged`, as before.
- **Threads:** QML, the key filter and the tests read it, all on the GUI thread.
- **Copies:** a caller gets a shared copy, and changing it doesn't change the kept one. No QML changes the rows.
- **The filter on the application** always returns false and goes away with the controller. Installing it again moves it to the front. That can happen inside the key filter, which then at most runs twice for the same question (`ShortcutOverride`) and gives the same answer.

## The swapped comparison

Same result for every pair: both functions only read, and only their order changed. `bindingConflict()` and `usableBindings()` go through the pairs in the same order, so the conflict that is found first is the same too.

## The tests

- **Each can fail for its reason.** Made anew for each element, the list asks for about 110,000 names, and the limit is 501. The shortcut and language tests compare what the list says after the change. `commandNamesAreTranslatable` in `window_slots` is an older second check of the language.
- **The counting is safe.** Nothing is deleted while the lock is held, and the hook for new objects is off while the components are looked up.

## The limit of 30,000 objects

It won't break with every packet, but probably within one or two batches:

- Batches 22 to 25 added 6,050 objects, about 1,500 each. The room is about 2,150.
- Settings and the list of shortcuts grew by about 2,600 with 29 new commands, so a command costs up to about 90. Most of that is the Settings row, and it says nothing about a mistake.

See note 1.

## Notes, none blocking

1. **Put `window_start_ui` into the targeted run of each joined head**, and set the limit there if the growth is meant. Else it shows first in a full gate. An allowance for each command (`base + 90 * commands`) would leave the limit for what nobody meant to add.
2. **The 27,851 came from the measuring program at `9274a7a4`**, not from this test, and nobody has counted on Windows. Compare the line that the green test prints.
3. **`cmake/WindowStartTests.cmake` has no `if(BUILD_TESTING)`.** It copies `CommandRoutingTests.cmake`, which is included inside such a block, and this one isn't. With `BUILD_TESTING=OFF`, as in `fuzz-smoke`, the program is still configured, and a full build makes it. By reading, configuring works. Wrap it, as most neighbours do.
4. **The title and the handoff say "faster than before batch 22".** That is a forecast. `window_start_measure` only prints, so its green proves nothing. Correct both if the number doesn't show it.
5. The plain run is built with switches that can turn each fix off. They are on by default. The full gate is the first run of the exact code.
6. The include line in the root `CMakeLists.txt` conflicts with `lead/integrate-26` and `lead/integrate-27`. Keep both sides. `viewer_controller.cpp` merges by itself. The queue has no row for this task yet.

## Rows that must be as follows

**`window-start-b0cfe456-measure2.log`**

- All 18 tests of the plain run green: `window_start_ui`, `window_slots`, `command_routing`, `command_handlers_ui`, `command_list_ui`, `shortcuts_help`, `input_layout_ui`, `input_ui`, `ui_settings`, `persisted_format`, `recovery`, `recovery_startup`, `culling_controller`, `translation_coverage_ui`, `literal_text_ui`, `dialog_frame_ui`, `reference_pin`, `portable_settings`.
- In the first table, the total of "with both fixes" is at most that of the old commit plus 5 %, and several hundred ms below "without". If it misses the goal, the lead decides. If it isn't below "without", the cause is wrong and this verdict doesn't count.
- `window_start_ui` prints 167 to 501 names, and at most 30,000 objects.

**`window-start-b0cfe456-faults.log`**, nothing else red:

| Test | Red |
| --- | --- |
| `window_start_ui` | `theWindowIsMadeOfALimitedNumberOfObjects` |
| `window_start_ui_made-each-time` | the same, and `theCommandListIsMadeOnceForTheWindow` |
| `window_start_ui_shortcuts` | the same, and `theCommandListFollowsTheShortcuts` |
| `window_start_ui_language` | the same, and `theCommandListFollowsTheLanguage` |

**`win-window-start-b0cfe456.log`:** the same 18 green and the same faults red. Read the number of objects there too.

## Unverified

Everything that needs a build. How Qt delivers the event and runs the filters is from knowledge of Qt, not checked in its source; the language tests show it.
