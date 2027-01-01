# C2A-C3-JOIN review (batch 24, PR 182)

**Current verdict: APPROVED by reading** at `b00fbeb8b96931e3ff33b4dda50512256800ddf2`, if the runs named in "Second round" are as they should be. See that section at the end.

**First round, at `45ff7e49`: CHANGES REQUIRED.** One blocking point, with a small fix. Four points don't block.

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

## Second round

**Verdict: APPROVED by reading.** Nothing blocks. Nothing was compiled or run for this round either, so the approval counts only with the runs below.

- Reviewed: the fix diff `45ff7e4962057aeec93ef0bb5bd2155adaf94059..da722727fad6d2fe52ddcd09572f6b2e24e5708f`.
- Head: `b00fbeb8b96931e3ff33b4dda50512256800ddf2`. After `da722727` only `docs/handoff/C2A-C3-JOIN-HANDOFF.md` changes.

### Point 1 is fixed

- **`stepJob` can't stop newer work.** Every call of `submitNavigation()` takes a new `navigationGeneration`, and `counts()` is true only for the latest number. So as soon as a folder, a tab's photo, a history move, a search, a listing or a new sort order has a job, `counts(stepJob)` is false. `navigate()` is the only place that sets `stepJob`, right after it has submitted the step.
- **A newer wish without a job yet:** a folder or history move that still waits for its drive is overtaken by the comparison anyway, which is the rule. A tab on its way is refused before anything is stopped. A folder from another instance has no job in the viewer until its drive has answered, and its own job then has a newer number.
- **Keeping the number is right.** After Next folder and then Next, the newest move has no job, so the fix that the first round proposed would have missed that case.
- **Listing:** a listing that runs isn't stopped. `listAgain()` starts none while one counts.
- **A refused comparison** returns before it changes a move, a job or a waiting press.
- **A tab that can't be reached** stays so, with its Retry, and the comparison still gets a number.

### Point 2 is fixed

- The limit uses the real width of the marks, which grows with the text, and the real width of the button. The name keeps at least 32 pixels times the text size. At 200 % the marks go earlier, and the name and the button stay.
- The widths don't depend on the direction, and the row mirrors as a whole, so right to left is the same.
- There is no binding loop: a `Row` leaves out children that are hidden themselves, but its implicit width doesn't change when the row itself is hidden. This is how Qt is understood to work; the rows "narrow" check it.

### Point 3 is fixed

Both objects still exist when `~Private` disconnects them.

### Tests

The new rows have no event loop between the older wish and the comparison, so the older wish can't arrive too early. The one fixed wait checks that nothing happens, and says so.

### Notes that don't block

1. "A comparison that is refused changes nothing" is true for navigation. But `begin()` in `ui/CompareFlow.qml:119` has by then stopped a slideshow, left layout editing and cleared the photos marked in the filmstrip. The notice asks the person to select them again. This is not new in the fix.
2. `press()` has the gap that the handoff names: Back doesn't stop a folder step that runs when a second press waits behind it. `counts(stepJob)` would close it. It belongs in a row of its own.

### What the approval depends on

- **`b24-b00fbeb8.log`:** it compiles, and every test that the handoff lists under "Joined Linux run" is green. The ones that check this fix are `recovery_ux` (`aStepAndAComparison`, `aFolderAndAComparison`, `aTabOnItsWayIsNotHeldUpByAComparison`), `recovery_moves` (every move after every other), `file_opening_ui` (`aFolderHandedBeforeAComparisonDoesNotEndIt`), `culling_ui` (`theMarksFitThePanes`) and `compare_panes_ui`.
- **`b24-b00fbeb8-faults.log`:** all 27 `b24_fault_*` are red in the function that the handoff names, and all 9 `b24_control_*` are green. For this fix: `waits`, `runs`, `behind`, `handed`, `dropped`, `older`, `tab`, `room` and `narrow`. If `failed` is green, its test proves nothing, but that doesn't block.
- **Windows:** the full gate, as nothing has been compiled there.
