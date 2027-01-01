# C2A-C3-JOIN review (batch 24, PR 182)

**Verdict: CHANGES REQUIRED.** One blocking point, with a small fix. Four points don't block.

## Scope

- Reviewed head: `45ff7e4962057aeec93ef0bb5bd2155adaf94059` (code tip `fb2c4ec5014304184638d6c6ceb2497962065b7c`) of `lead/integrate-24`.
- Base: `fa266d4ae24ca005d54405d4ccb0834b80e02284` (`lead/integrate-23`).
- Read in full: the conflict resolutions in `2a9a9d82` and `0a0ca5b5`, and the new code in `0a0ca5b5..45ff7e49`. Also how marks, file commands, folder recovery, keys, photo details and RAW panes work together where there was no text conflict.
- Not reviewed again: PR 156 and PR 157, which have their own reviews.
- This is a review by reading. Nothing was compiled or run, and the logs of the joined run were still empty.

## Blocking

### 1. A step, or a folder from another instance, that came before the comparison still ends it

`src/app/viewer_controller.cpp:475`, `staysHere()`.

The rule is that the newest wish counts: a comparison overtakes a folder that was asked for before it. `staysHere()` returns at once when `recoveryUx.moving()` is false. A `Step` is never "moving", because `RecoveryUx::begin()` gives it the phase `Over`. But its job can still run, and more presses can wait in `navigationIntents`. So three older wishes still win:

- **A step that waits.** Open a photo and press Next while its folder is still being listed. The press waits in `navigationIntents`. Begin a comparison. When the listing is done, `serveStep()` runs the press and the next photo opens. `CompareController::viewerChanged()` sees another photo and ends the comparison.
- **A step that runs.** Press Next folder on a slow drive, then begin a comparison. The job's token and sequence still match when it finishes, so its photo opens and the comparison ends.
- **A folder from another instance.** `OpenRequests` asks the drive whether the item is a folder, and compares move numbers to see if the person has gone on meanwhile. `staysHere()` takes no number when nothing is moving, so `overtaken()` (`src/app/open_requests.cpp:86`) is false. The folder opens and the comparison ends.

A rating key that is pressed at that moment marks the photo that has just opened, not the one in the selected pane.

`press()` (Back and Forward, line 496) already handles the two kinds of step.

Fix, inside the branch for "nothing is moving" only. A comparison that is refused because a tab is on its way must not drop a press that waits for that tab.

1. If the newest move is a `Step` and its job counts, call `stopJobs()`. This comes first, because the next move replaces the job number.
2. Clear `navigationIntents` in any case. A step that waits has no job yet.
3. Call `noteUserMove(Move::Kind::Step)` and `listAgain()`, emit `stateChanged`, and return true.

Tests: one row each for a step that runs, a step that waits behind a listing, and a folder from another instance. In each, the comparison and its panes stay. `aFolderAndAComparison` uses only `navigateDirectory()`, so it can't find these.

## Not blocking

### 2. In a pane of about 120 to 160 pixels the marks push out the name and the remove button

`ui/CompareView.qml:188`. The marks show from a width of 120 pixels (times the text size). Stars, pick and label need about 80 pixels. With the remove button, the margins and the spacing, the row needs about 140 to 160, and more with the conflict sign or large targets. So the name gets no width and the button leaves the pane. The handoff says that only the name stays when there is little room. `theMarksFitThePanes` uses two window sizes whose panes are wider than this. Raise the limit to about 180, or compute it from the widths in the row. These widths are calculated from the source, not measured.

### 3. Closing the program during a comparison calls the marks' controller while the viewer is being destroyed

`src/app/viewer_controller.cpp:895`. `~Private` calls `compare.end()`, which emits `changed`, and that calls `CullingController::follow()`. All members that it uses still exist, so it is safe today. But it can start new reads during the shutdown, and it relies on the order of destruction. Disconnect the two before `compare.end()`.

### 4. Marks show on a pane that takes no marks

`ui/CompareView.qml:133`. A pane whose photo is too large, or was refused for lack of memory, shows its marks, but the keys are refused there, with a notice. Nothing goes to a wrong file, and no change is needed now.

### 5. The fault `failed` may not prove its test

The handoff already says so: the panel can be hidden for another reason. Check in the fault run that the test fails at the line that names this.

## Checked, no problem found

- **Merges:** both sides are kept in the includes, CMake, the order of the members, the focus lists, Esc and the status message. The translation file holds every message of both sides, without duplicates.
- **Right file:** a mark goes to the selected pane's photo only, and only when that pane is ready. Delete, rename, cut, copy and export use the identity that the pane's picture was read from. It survives a rename and is replaced when the photo is read again.
- **No lost marks:** writing marks doesn't depend on the comparison, so its end or the program's end doesn't drop them.
- **Stale results:** the panes' jobs carry a generation, and an old result can't reach a newer comparison. A folder overtaken through `navigateDirectory()`, Back or Forward can't arrive later.
- **Work on the UI thread:** whether a drive's file numbers last is asked only on the watcher's worker.
- **Tests:** there are no new fixed sleeps, and no new deadline under 10 seconds.

## What the verdict still depends on

- The joined Linux run at the fixed head: it compiles, and the tests listed in the handoff pass.
- The fault run: every `b24_fault_*` fails for the reason it names, and every `b24_control_*` passes.
- A Windows build, which nothing here has checked.

A re-review needs only the fix diff.
