# Review: the fixes of batch 26, and the newest joins

Read only, by a fresh reviewer, who compiled and ran nothing. One run had ended when this was written: the plain Linux run on `2ba5221f`. So part 1 is known to compile with GCC. The joins `240ce64e` and `5952c9a4` have no compile log, and nothing here has been compiled on Windows. The verdict counts only with the runs under "What has to be seen".

## Scope

| Part | Commits |
|---|---|
| 1. Fixes on `lead/integrate-26` (PR 198) | `9b6bfb2b`, `f1863364`, `8fda4949`, `20ea92d1`, `cc676fb3`, `2ba5221f`, after `ae5d83d2` and the merge `606b830c` |
| 2. Joins | `240ce64e` (25 into 26), `5952c9a4` (26 into 27), and `c0cb4a6e` before it |

`606b830c` has nothing written by hand. While this was written, 26 moved to `b3a299e9` and 27 to `d7e69491`. The one new commit waits for the place of the Stop button in one test. It was read and is right; the merge has nothing written by hand.

## Verdict: APPROVED, on the condition of the runs below

No blocking point was found by reading.

## Part 1

**The download of an offered photo**

- `isCurrentImage()` keeps its meaning: a photo shows and has this path. Its other callers (`openAlone()` in `ui/CompareFlow.qml`, `perf_replay.hpp`) want that.
- It starts only when a person asks. A cursor that the app places reaches `preview(path, false)`, which now returns without a change. A click goes through `pickPreview()` to `preview(path, true)` and `wantContent()`, and Enter goes there from `activate()`. F5 opens again with a wish, as before.
- It starts once. After a click the photo loads, so `previewHolds()` stops the timer of a second one. Enter during the download does nothing but move the keyboard. Enter between the wish and the start of the download opens the photo again, before anything was fetched.
- The reason of a failed download stays when the cursor is put on that photo. It goes when a person asks again, or opens the photo anew.

**Keys of a command that is held back**

- `holdsBack()` is the old condition, word for word. `invoke()` returns before `viewer.trigger()`, so no file is touched. In menus the rows stay grey, because `scopeAllows()` still says no.
- A command that can run wins over one that is held back, whatever their order in the list.
- In a comparison the canvas behind it has no photo, so it holds nothing back there, and each pane answers for itself.
- A held key says it once: the shortcuts don't repeat, in the main window and in a detached one.

**Tests**

- `settled()` asks for the grid's cursor only while the grid is on screen. Every place that has just opened the grid uses `gridSettled()`, which also asks that it shows.
- All deadlines are at least 10 seconds, and there is no fixed sleep.
- Each fault is aimed at the line that its test names. With the old question back, `anOfferedPhotoIsNotOpenedAgain` finds the photo loading again and its reason gone, `aClickOnTheOfferedPhotoDownloadsIt` waits in vain because the rest never ends, and `enterTakesTheOpenPhoto` counts a second download.

**Skips.** All 24 functions of `render_reuse` that make a shown window have the skip, and none of the others; `render_reuse_app` skips as a whole. The question is about the session and not about what was drawn, so an empty window on a desktop stays a failure. A gate without a desktop would not pass unseen: `recovery_process` fails there. Still, a green line of `render_reuse` alone proves nothing on Windows.

## Part 2

- **`CMakeLists.txt`**, both joins: each list is there once, and the order that two comments ask for is kept (`KeysTests` before `ClipboardUiTests`).
- **`app/main.cpp`**: the two QV4 variables are set before the first thread, and the engine is made while they are set. `useOwnModules()` only sets paths of the engine, and what the engine was made with is read after it and before the variables go. `own_parts::forTheRun()` handles other variables, so neither puts back what the other took out. No program is opened in between.
- **`commandBlockedReason()`**: `holdsBack()` first, then `kept-marks`. The two can't meet, because `kept-marks` isn't a command that is held back.
- **`c0cb4a6e`**: the `using` lines name the right namespace. The pattern `\breset` still finds the word and no longer "presets". The new window after a failed row can't hide that failure.

## Not blocking

1. **The limit of 30,000 objects in `window_start_ui` may be reached.** It had 27,985 on 25. D3 gives each `UiIcon` a second animation, and there are about 1,240 icons (the fault of that packet added 12 items to each and counted 14,880 more). That alone makes about 29,200, before two more commands with their rows in Settings, and the new notices and dialog. If the row is red, one animation for each icon that only exists while it is a spinner is better than a higher limit.
2. `ui/Filmstrip.qml:128`: a click on the photo that is being downloaded opens it again, so its download begins anew. This is what Enter in the grid did before the fix.
3. `ui/Main.qml`, `invoke()`: the answer for a held-back command is a notice of the main window only. With the preview in a window of its own, a key pressed there seems to do nothing. `say()` in `ui/CompareFlow.qml` has the rule for that. The button of a mark has the same gap.
4. `holdsBack()` also refuses `copy-path`, `copy-file` and `delete-current-file` while the grid or the tree has the keys. In the Both view Ctrl+C on files chosen in the grid now says "Wait until the photo is shown again.", although those files aren't the photo. It was refused before, too, without a word.
5. `docs/RED-RUNS.yaml`, `machine-stopped`, says that the test machine runs its runner as a service. `docs/CI-GATE-RUNNER.md` forbids that, and since these skips it matters more. The sentence should go.

## What has to be seen

| Run | Rows |
|---|---|
| `b26-reds` on `2ba5221f`, plain | **Seen.** 20 of 21 programs green, among them `cloud_files`, `batch26_join`, `render_reuse`, `render_reuse_app`, `compare_panes_ui`, `command_routing` and `diagnostics`. Red: `cloud_files_ui` `aButtonStopsTheDownload(both)`, only because the test looked at the button's place once, before the layout had set it. `b3a299e9` waits for that, and has to be seen green. Its second part, `folder_grid` and `input_ui`, is green |
| the same, faults | Red: `cloud_files` `anOfferedPhotoIsNotOpenedAgain`; `cloud_files_ui` `aClickOnTheOfferedPhotoDownloadsIt` and `enterTakesTheOpenPhoto`; `batch26_join` `nobodyMarksAPhotoThatIsHeldBack`, `aDownloadThatEndedIsNoWishAnyMore`, all five rows of `closingUnseenCanBeReadFirst`, and of `closingUnseenWaitsForTheMarks` "they fail" and the two with "no answer" |
| the same, join faults | Red: each function that "Runs" in the handoff names for the thirteen faults, `nothingLiesOverTheDownload` and `thePreferencesAreRead` among them |
| the same, question | Green: `culling_question_ui` `theQuestionInALargeFolder`. Its cause is open. A red here doesn't touch this verdict, because the change only made the message say more, but it has to be traced before the gate |
| 26 at `b3a299e9` | No run was named for it. It needs a compile, and green `cloud_files_ui`, `window_start_ui`, `qml_memory_start` and `command_routing`, before its full gate. The runs above are without the last commits of 25 |
| `b27` on `5952c9a4`, or better on `d7e69491`, all | Green: everything, above all `batch27_join`, `batch26_join`, `cloud_files_ui`, `qml_memory_start` (all three rows), `window_start_ui` `theWindowIsMadeOfALimitedNumberOfObjects`, `sidecar_move`, `sidecar_default_ui`, `unreadable_presets`, `own_plugins`, `platform_integration`, `keys_ui`, `command_routing`, `input_ui` |
| Windows, 27 | The build, and green: the same rows, `cloud_files` with the real sync program among them. In a remote session `render_reuse` and `render_reuse_app` now skip, which proves nothing, and `recovery_process` is red, which is known and doesn't count. All three have to be green on the desktop, the first two without a skip for want of one |

## Unverified

That the joins compile, and anything on Windows. What a real loss of the graphics card does, and a real sync program. The number of objects in the joined window is an estimate.
