# SETTINGS-LIMIT review: how deep a settings file may be nested

| | |
| --- | --- |
| Pull request | 212, base `lead/integrate-27` |
| Reviewed | `64738daf..7bff8576` |
| Verdict | **APPROVED**, once the rows below are as they should be |
| How | By reading. Nothing was built or run. There was no finished compile of this head yet, so the verdict needs one |

Nothing blocking was found.

## Is every place covered?

Yes. All places that turn a settings file into contents go through one of the three readers that have the check.

| Place | Reader |
| --- | --- |
| Start, every later look, the themes and the layouts | `parseExisting()` |
| An ordinary change, and the last good copy that replaces a damaged file | `parseExisting()` |
| An import | `importSettings()` |
| An export, and presets that are put aside | Take what `readSettings()` gives |
| A checkpoint, the last position, `--reset-settings` and the maintenance commands | `raw::classify()`, or the bytes without reading them |
| A backup | Copied byte for byte. `package::read()` classifies it before a restore |
| A restore | Both sides are classified before they are merged, and the result is checked by `fileText()` |

There are no theme files of a person's own: the themes are in `settings.json`, and the catalog is part of the program. `sessions.json`, the kept marks and the journal have formats of their own, and nothing in them changes.

## Can a person lose settings?

No.

- **The app's own file, its last good copy, a backup:** no byte changes. The file counts as unreadable and not as damaged, so the last good copy doesn't take its place. A last good copy that is too deep isn't used for a damaged file either.
- **A file of an older version:** the deepest that the app writes has 10 levels, and no earlier version wrote more. Only a file that somebody made by hand, or presets imported from such a file, could be over the limit. It stays where it is, and `--reset-settings` renames it.
- **A file of a newer version:** the number of its format is looked at first, so it is treated as before. A later version with the same number has to stay below 32, and `docs/RELEASING.md` says so now.
- **Writing:** a change that would be too deep is refused before the last good copy is touched. Merging an import doesn't add levels, because each part goes to the place that it had.

## Is 32 enough?

Yes. Counted in the code: a saved workspace has 10, both by its dock and by the places of its panels. Layouts, presets, bindings and the record for a restart have fewer. Nothing in the app puts groups into groups without a limit.

## The check itself

It is one pass over at most 1 MiB, without recursion. Text in quotes, `\"` and `\\` are handled. It runs after Qt's reader and not before. That is right: Qt has its own limit for the levels, the file is at most 1 MiB by then, and only text that Qt has accepted can be counted in this simple way. It also keeps "damaged" and "of a newer version" as they were.

## The tests

Each can fail for its reason, and the faults are aimed at the right lines. The row with one level too many is the exact limit, and the import with as many as allowed shows the other side. The deepest settings come from the app itself. No sleeps, and no deadline under 10 s. The other limits in the test are upper ones with much room.

For Windows, `GetProcessMemoryInfo` needs no further library with the version of Windows that Qt asks for, and `NOMINMAX` is set.

## Not blocking

1. **"Unreadable" gets the retries that are meant for a passing error** (`readSettings()`, `src/app/settings_file.cpp`). A file that is too deep is read and checked eight times with pauses, at each of the places that read settings at the start, on the interface thread. And the message is "Settings could not be read; defaults are active.", without a way out. "Unsupported" would end after one look, would match what `raw::classify()` says, writes nothing either, and its message names `--reset-settings`. It changes one word, three expectations in the test and decision 2 of the handoff.
2. The handoff says that the last good copy isn't changed. That holds while the app's own file can't be used. After an ordinary change with a good file it is replaced, as always.
3. **Other pull requests.** PR 193 (`claude/text`) changes one line in `transact()` and adds an `#include` in the same list of `settings_file.cpp`. The two fit together; at most the list conflicts.
4. The packet needs its row in the queue.

## Rows that must be right for this verdict

| Run | Has to show |
| --- | --- |
| Linux, `settings-limit-7bff8576-plain` | It compiles. Green: `settings_nesting`, `portable_settings`, `ui_settings`, `unreadable_presets`, `recovery`, `recovery_startup`, `recovery_controller`, `recovery_process`, `tabs_recovery`, `persisted_format`, `monitor_customization`, `layout_presets_ui`, `pane_layout`, `favorites`, `window_slots`, `path_writes` |
| Linux, `settings-limit-7bff8576-faults` | Green: `sl_control`. Red: `sl_fault_a1` at the first status, `a2` at "damaged", `b1` at the kind of the file, `b2` at the status of the restore, `c` at the sentence of the import, each in **both** rows; `d` in "one level too many" and "many levels"; `e` in the two rows with brackets in a text |
| Windows, the same two | The same. Look that `initTestCase` of `settings_nesting` is green too |

## Unverified

Compiling on both systems, and every test result.
