# KEYS review: PR 191

**Verdict: CHANGES REQUIRED.** One blocking point, and it is in a test: `backGoesBackWithoutTheNextFolder` can't fail. I found no blocking fault in the code of the five packets.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of these packets.
- **Reviewed:** `git diff 61e07226 097d1a70e845c7b0296d4b2de62a24418fe64029` on `claude/keys`. `000a484e` on top changes only the handoff.
- **Scope:** OWN-PLUGINS-FIRST (`e107127d`), BACK-STOPS-FOLDER-STEP (`e6e0d81a`), KEY-REPEAT-PAN (`6239a48f`), BUTTON-SPACE (`bb471103`, `24d1ae1a`), CLIPBOARD-FIX (`7506ebf0`, `097d1a70`).
- **Method:** reading only. I built and ran nothing, and no log showed yet that this head compiles. Reading found no compile error. What the runs still have to show is listed at the end.

## Blocking

### B-1. The test for Back can't fail (BACK-STOPS-FOLDER-STEP)

`tests/keys_ui_tests.cpp:109-132` opens `a/p1.png` and then `b/p1.png`, presses Next folder, Next and Back, and checks that `c` never showed. But the folder step can't reach `c`, with or without the fix:

- Opening a photo makes its own folder the range for steps (`src/core/navigation.cpp:553`). The older range `a` doesn't contain `b`, so `setRoot` refuses it (`:582-590`, called at `src/app/viewer_controller.cpp:2503`).
- With the range at `b`, and no folder inside `b`, `adjacentDirectory` finds nothing (`src/core/navigation.cpp:160-175`), so the step ends without a photo.

So `next` stays 0 also with the old condition in `press()`. The handoff expects this test to be red in the run with the faults; by reading it will be green there. It is the known cause `step-past-the-opened-folder` in `docs/RED-RUNS.yaml`.

**Fix:** after `b/p1.png` is open, call `raiseRoot()` and wait until the range is the top folder and nothing is navigating. Also show that the same step does reach `c` when Back isn't pressed. Then run it with the old condition: it has to be red.

The change itself (`src/app/viewer_controller.cpp:517`) is right by reading. It asks whether the newest step job still counts, not whether the newest press was a step, so a press that waits behind the step no longer hides it.

## Not blocking, best fixed in the same round

- **N-1. Two windows: a wrong notice, or none (CLIPBOARD-FIX).** Each window is a process of its own and knows only its own list.
  - Copy in window A and paste in window B: B says "Glancelot can paste only what was cut or copied in Glancelot." (`ui/TransferFlow.qml:127`). The files were copied in Glancelot, so that isn't true.
  - Cut in A and paste in B: nothing happens and nothing is said. The clipboard then holds only the app's own mark, and `othersFiles()` looks for file addresses (`src/app/file_clipboard.cpp:66`).
  - `docs/SUPPORTED-CAPABILITIES.md:154` has the same mistake. No file is at risk.
  - **Fix:** say "in this window" in both places, and give the notice also when the clipboard holds another window's mark.
- **N-2. A copy that fails leaves the marks of an older cut (CLIPBOARD-FIX).** `ui/Main.qml:692` does nothing when `copyFileUrls` returns false. If that was because another program has the clipboard, the older cut no longer counts, but its tiles stay pale. The next Paste clears them without a word. `mark()` handles the same failure with `letGo()` (`ui/TransferFlow.qml:103`). **Fix:** do the same here, but only when the list is gone (`!fileClipboard.ours()`), because a copy that is refused earlier leaves the cut as it was.

## Notes

- **N-3.** When the grid is open, a cut of something that has no tile there, such as a folder in the folder tree, gives no mark and no notice (`ui/TransferFlow.qml:495` asks only whether the grid is there).
- **N-4.** `anOldCutAsksFirst` checks that the list of names is visible, not that it names the cut file (`tests/clipboard_ui_tests.cpp:95`). U-8 asks for the names, so compare the text.
- **N-5.** No test covers a dialog that opens while a key is held, a paste between two windows, or a clipboard that another program holds.
- **N-6.** With the folder's end set to "loop" or "continue", a held key goes on past the end. That follows from the setting. Only "stop" is tested.
- **N-7.** Private finding: `app/main.cpp`. It goes to the lead directly.

## What I checked

| Question | Result by reading |
| --- | --- |
| Does a paste take the same checked way as any move? | Yes. It goes through `planTransfer` and the confirmed plan, with the identities taken at the cut, the checks and the journal |
| The clipboard changes while the question is open | The answer moves exactly the files that the question named. The newer clipboard isn't cleared |
| Cut files that were replaced, moved or deleted | Left out by the existing checks, and the dialog lists them. `aCutFileThatWasReplacedStays` covers a replaced one |
| A cut pasted twice, or into its own folder | It is used up once the plan is confirmed. In its own folder there is a notice and the cut stays |
| No, or a move that fails | The cut stays and still asks next time. What wasn't moved counts as cut again only if the clipboard is empty, so a newer copy stays |
| Explorer | Its cut and copied files aren't pasted, and a notice says so. A cut in Glancelot isn't offered to other programs. A copy is |
| The question itself | It names the files and both folders, and the spoken text has the folder they come from. Cancel leaves everything as it was. Checked in the source, not in a rendered window |
| A held key | One wish, never a queue. It ends at key up, another key or modifier, another window, a dialog, another pane and the end of the folder. One short press is one photo, and a slow photo piles up no work |
| Back pressed several times, or to a folder that is gone | The existing way of history moves handles both. Job numbers aren't used again, so an older answer doesn't count |
| The decoder, the packages | The decoder doesn't use the changed start of the program. A build with the system's Qt still finds its plugins |
| Changed expectations | The two keys that changed in `tests/grid_ui_tests.cpp` follow U-8 |
| Waits in the new tests | Deadlines of 15 s or more. The one fixed wait asserts that nothing happens, and the sleeps in helper threads stand in for a slow drive. All are marked |
| The faults | Each one in the patch takes back the line that the handoff names |

## What the runs have to show

These stay open for the next head too. The lead checks them.

- **`keys-097d1a70-plain`:** every target compiles. Green, except what the handoff names as red on the base: `own_plugins`, `keys_ui`, `clipboard_ui`, `grid_ui`, `input_ui`, `input_layout_ui`, `command_routing`, `command_handlers_ui`, `menu_target_ui`, `mark_filter_ui`, `asset_group_ui`, `operation_journal_ui`, the `b1_followup` programs, `compare_panes_ui`, `recovery_ux_ui`, `export_question_ui`, `lasting_notice_ui`, `rating_badge_ui`, `handed_paths`, `copy_move`. `diagnostics` too, because the library that the decoder links has a new file.
- **`keys-097d1a70-faults`:** red as in the handoff's table, except `backGoesBackWithoutTheNextFolder`, which I expect to be green (B-1). After the fix, that test has to be red with the old condition.

## Unverified

- Everything on Windows: the system's real clipboard, which the offscreen tests don't reach, the repeats of a real keyboard, and the lines that only Windows compiles. `clipboard_ui` and `keys_ui` need a run there.
- How the pale tiles and the question look, and what a screen reader says.
