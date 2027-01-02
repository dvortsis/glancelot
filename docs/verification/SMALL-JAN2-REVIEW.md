# Review: eight small points (D3, CLOUD-FILES, PERF-TRACE-LAZY, SIDECARS-NOT-TILES, MARKS-AT-FORCED-EXIT)

**Verdict: APPROVED,** by reading. It counts once the head has been compiled and the rows under "Runs" are as listed there. When this was written there was no result of a build or a test.

| | |
|---|---|
| Reviewed | `claude/small-jan2` at `618816b8dfc576c8fde7cd4d6d14af1a59eed577` (PR 205); the last code commit is `66a35d83` |
| Base | `d7e6949156dfcaaf54f82d639bb47c9680eb2235`. Trial merges with `claude/marks-portions` and with `lead/integrate-27` at `3d44b86c` (by its author) have no conflict |

## Blocking

Nothing.

## Not blocking

1. **The icon in `RestartReport.qml` does stay tilted.** The author's suspicion is right, by reading and not seen: by the code and by how Qt's animators work, one that is stopped writes the angle that it has reached into `rotation`, and nobody sets that back. `RotationAnimation` leaves its last value as well. It isn't only that window. An icon that is a spinner first and something else later is also in `PhotoGrid.qml` (line 1569: `loading` and `marks` become a magnifier, a lock or a folder) and in the preview's message in `Main.qml` (line 1419: `loading-folder`). There the angle is also kept while the message is hidden, so a later "This folder is empty" can have a tilted folder. It was so before this packet, and it is only looks. All three are cured in one place, in `SpinnerMotion.qml`, when each of the two animations has stopped: `onRunningChanged: if (!running) turning.icon.rotation = 0`. Not in `onMotionChanged` of `UiIcon.qml`: by reading, that runs before the animator stops, which then writes its angle over it. A test can set the rotation of a spinner to 90, give it another name and compare with 0. Better now than in a packet of its own.
2. `anIconTurnsWhileItIsASpinner` asks for `running`, in an icon without a window. That doesn't show that something turns on the screen. An animator finds its window through its parents, and by reading it does here: the animation belongs to `SpinnerMotion`, and that to the icon before it is completed. One look at a real spinner settles it.

## What was checked

**1, spinners.** The animations are made once, when an icon is first to turn, also if it is a spinner from the start. Hiding, showing and the change after a lost graphics card go through the same `motion` as before. The new file is in the program through the list that `LeftOutPhoto.qml` uses, beside `UiIcon.qml`.

**2, a click in the filmstrip.** `openPicked()` is the grid's rule, word for word. Nothing is downloaded without a click or a key on that very photo: one that is only offered is downloaded by it, as in the grid, and one that is under way goes on. What a second opening of the shown photo did besides is not missed: the strip shows only in the Photo view, never beside the grid or in a comparison, so there is no other item in the preview to come back from.

**3, where the answer shows.** `say()` uses the window that has the keys, and the main window otherwise. The line of a detached window prefers what was just said, which ends after five seconds.

**4, what is held back.** Each command of the list was followed to the place where it takes its target:

| Command | Takes | Held back | Right |
|---|---|---|---|
| Move current photo to the bin, Copy image | the open photo | always | yes |
| Copy file, Copy path | `namedTarget()` | if `namingPane()` is the preview, so also from a grid or a tree in which nothing is chosen | yes, the same function decides both |
| Delete, Rename, Cut, Copy selected files | `actionTarget()` | if `actionPane` is the preview | yes, the same property decides both |
| Marks | the grid's selection with `gridScope`, else the open photo | without `gridScope`, now also with the keys in the tree | yes, and this closes a gap: from a menu they could mark the unseen photo then |
| Anything from the grid's menu | `menuChoice` | never, but for the first row and marks outside the grid | yes |

Commands that act on the photos that the grid shows, on a folder or on tabs take nothing from the preview. In a comparison `CompareFlow` has its own check, which is unchanged. Show in folder and Export were never held back; they change no file.

**5, the words about the runners.** They agree with `docs/CI-GATE-RUNNER.md`.

**6, the trace and threads.** The memory is made and the trace switched on under the lock that `record()` and `drain()` take. A thread that sees the trace on takes that lock before it touches the memory, and so sees it. Switching it on twice makes it once. It is never given back, so a late thread is safe, also at the end of the program. Without memory the trace stays off. The start with `GLANCELOT_PERF_TRACE=1` happens before there is a second thread.

**7, the reasons.** `copy` without a name in `neededBy` happens only when the folder couldn't be read, so the new text is said only then.

**8, kept marks.** Only a notice that is still there changes. One that was closed or has led to the dialog stays away, and the buttons act on the present marks.

**Tests.** Each can fail for the reason that it names, and each part of the fault patch is aimed at its row. No fixed sleep, no deadline under 10 seconds. No compile error was found by reading, in the line that only Windows compiles either. The files are those of the eight points.

## Runs

**Green,** `small-jan2-618816b8.log` on Linux and the plain part of `win-small-jan2`: all of `window_start_ui` (with both new functions), `cloud_files_ui` (with `aClickInTheFilmstripTakesTheOpenPhoto`), `batch26_join` (with `nobodyMarksAPhotoThatIsHeldBack`, `onlyCommandsForThePhotoThatIsHeldBackWait`, `aPanelsOwnWindowSaysThatAPhotoIsHeldBack`), `batch27_join` (with `aKeptMarkFollowsARename`), `perf_trace`, `kept_marks_ui`, `command_routing`, `translation_coverage_ui`, both rows of `sidecar_move` `aRenameSaysWhyItNeedsACopy`; on Linux also `render_reuse` and `literal_text_ui`; on Windows also `cloud_files` with `aSyncedPhotoIsNotDeletedOutright`, not skipped, `compare_panes_ui`, `monitor_customization_ui`, `layout_presets_ui`, `file_operation_service` and `mutation`. `render_reuse` on Windows counts only from a desktop session.

The Linux rows come from the packet's handoff and the lead's brief, because the list of the queued run wasn't at hand. `compare_panes_ui` and `monitor_customization_ui` cover code that points 3 and 4 touch, so they need one green run, on either system.

**Known from the base, neither for nor against it:** what `3d44b86c` repairs, above all `sidecar_move` `theJournalTellsACopyFromAMove`, and `sidecar_default_ui` and `mark_filter_ui` if they are in the run.

**Red,** `small-jan2-618816b8-faults.log`, and nothing else but the lines above:

- `window_start_ui`: `onlyASpinnerHasAnAnimation`, `anIconTurnsWhileItIsASpinner`
- `cloud_files_ui`: `aClickInTheFilmstripTakesTheOpenPhoto`
- `batch26_join`: `onlyCommandsForThePhotoThatIsHeldBackWait`, `aPanelsOwnWindowSaysThatAPhotoIsHeldBack`
- `batch27_join`: `aKeptMarkFollowsARename`
- `perf_trace`: "memory was set aside while the trace was off"
- `sidecar_move`: `aRenameSaysWhyItNeedsACopy(the folder couldn't be read)`
- Windows only, `cloud_files`: `aSyncedPhotoIsNotDeletedOutright`

`theWindowIsMadeOfALimitedNumberOfObjects` prints the number of objects in both runs. In the faults run it is the number before, and that may be over the limit.

## Unverified

Every run, real windows, the time of a start, and the detached line's order of messages, which has no test.
