# BACKGROUND-PRESET-KEEP review: PR 150

**Verdict: APPROVED** at `a6e158a4e0fe560ac50f90c1dd695ac7f185da72` (second round, at the end), and before that at `cb46cf94`. Nothing blocks. The first round has four notes, the second one more.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this packet.
- **Reviewed:** `git diff f4e12ffd cb46cf94c4b9b1718615743aabadd1c2d3d7bba7` on `claude/background-preset-keep`.
- **How:** by reading only. Nothing was built or run, and the packet's own runs are still queued.

## What I checked

| Question | Result |
| --- | --- |
| Invalid and old settings | No key, a number, a list, a name, or a short or wrong hex value gives dark gray. `#RRGGBB` in capitals works. The length is checked first, so a long value costs nothing |
| Reset | `resetSection` already removed `backdrop` for "viewing" and "all". The reload stops the timer and drops a queued write, so the old choice doesn't come back |
| Import | Takes the value over and shows it at once. A broken one shows as dark gray |
| Restore | "Viewing" takes the key along and refuses a broken value, like its neighbours. The policy revision changes, so an older preview has to be made again |
| Several windows | Each write changes only this key, under the lock of `settings.json`. A window that picked nothing writes nothing. On closing, the last choice replaces one that still waits |
| Can an assignment break the binding in `Main.qml`? | No. The command calls the C++ setter, which doesn't remove a QML binding, and nothing in QML assigns `backdrop`, `background` or `checkerboard` on this canvas |
| Feedback loop | None. The command sets the canvas, then the map; the binding sets the same value again, which returns early. `QQmlPropertyMap::insert()` doesn't emit `valueChanged`, so loading writes nothing |
| First frame | The plain `background` is set while the object is created, and the binding is evaluated before creation ends. The window shows after that, so no other colour should flash |
| Lifetime | The viewer owns the object. The QML engine is gone before the viewer, in the app and in the tests. The final write uses only the object's own values |
| The two changed tests | `layout_presets_ui` and `translation_coverage_ui` list the context objects themselves. They got the new one and nothing else. Every other program that loads `Main.qml` uses `installViewerContext` |
| Can the new tests fail? | Yes. They read the colour and the checkerboard from the canvas. Without the cancel on closing, or without the reload, `theLastChoiceWinsOverOneThatStillWaits` and `aResetAndAnImportShowAtOnce` fail. No fixed sleep, no deadline under 10 s |
| UI | One existing mark on an existing row, with its name for a screen reader. No new text |
| Grant | Each changed file is listed in the handoff with a reason |

## Notes, none blocking

1. **A choice whose write failed is lost without a word** (`src/app/canvas_backdrop.hpp`, `save` and the destructor). While the window is open, a write gets one attempt at replacing the file. Only "busy" is tried again, for four seconds. Example: on Windows another program has `settings.json` open at that moment. The window goes on showing the choice, closing doesn't write it because the timer no longer runs, and the next start shows the old backdrop. Other preferences at least say so in the status line. Suggestion: remember that the choice isn't on disk until a write succeeds, and let the destructor write in that case too. Its write waits and tries again.
2. **Any reset or import reads the backdrop again.** If window B picked another backdrop, then resetting only the shortcuts in window A changes A's backdrop to B's. The other settings do the same, so the behaviour is fine, but the handoff and the comment in the header say that an open window keeps its own.
3. **Two small simplifications.** `background: "#191919"` on the main canvas no longer decides anything. In `everyPresetIsThereAfterARestart`, `while (shown(h) != expected) step(h);` has no limit, so a broken cycle would run until CTest stops the program, without a message. Five steps are enough.
4. **Collisions.** `src/app/viewer_context.hpp` conflicts with PR 147 in text; both add lines there. The other conflicts I found are the usual ones in `CMakeLists.txt` and the queue.

## Not verified

- Compiling, and every test result. I found no compile error by reading.
- The fail-before evidence and the test output, which the handoff still has to get.
- The first frame on a real screen.

## Second round

**Verdict: APPROVED.** Reviewed `git diff cb46cf94c4b9b1718615743aabadd1c2d3d7bba7 a6e158a4e0fe560ac50f90c1dd695ac7f185da72`, by reading. A choice now counts as unsaved until a write succeeds, and closing writes an unsaved one.

| Question | Result |
| --- | --- |
| When is a choice "saved"? | Only after a write that succeeded, and only if it is still the current choice. One picked meanwhile stays unsaved. A reset or an import clears the mark, so nothing old comes back in that window |
| Lifetime | The completion now uses the object. That is safe: a queued write calls it only while its owner lives, and the final write calls it directly in the destructor |
| Time that closing takes | Nothing extra when the last write succeeded. With an unsaved choice, one waiting write: up to 4 s while another window holds the file, as before for a choice that was just made |
| Read-only folder | About 0.4 s if the lock file can't be opened, and about 1 s if only the replacement fails. Then closing goes on. The window is gone by then |
| File from a newer version, or damaged without a good copy | Refused at once, and again on closing. It is never overwritten |
| The new test | It fails on `cb46cf94`, where closing wrote only while the timer ran. A folder in the lock file's place can't be opened as a file on Windows or Linux, so the write fails at once and isn't taken for "busy". The handler is put back, and the wait has a condition |
| First-round notes | 1 is done. 2 is now described correctly. Of 3, the loop has a limit, and the `background` line stays for a good reason: PR 141 adds a line right below it. 4 stays as it was |

### Note, not blocking

5. **An old unsaved choice can replace a newer one of another window** (`src/app/canvas_backdrop.hpp`, the destructor). Window A picks black and the write fails. Later window B picks white, which is saved. Then A closes and writes black, although white was picked last. The same happens after a reset in B. Before this change A's choice was lost and B's stayed. It takes a failed write and a second window, and costs one key press, so it doesn't block. But the handoff says that the last one picked wins.
   Suggestion: when a write fails, remember what the file holds as `backdrop` at that moment. On closing, write only if the file still holds that, checked inside the edit, under the lock. A choice that closing finds still waiting for its timer is written in any case. If it stays as it is, say so in the handoff.

Still not verified: compiling and all test results.
