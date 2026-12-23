# F5A handoff: runbooks for features already built

Docs only. Branch `claude/f5a-runbooks`, base `ae63f0558cf7a29762f4fbb64b61e964b8cfbe45` (`main`). The tip is the head of its pull request.

**Added:** `docs/runbooks/` with `README.md` and eight runbooks, and this file. The queue row is unchanged.

| Runbook | Covers from the row | Time |
| --- | --- | --- |
| `second-monitor.md` | MONITOR-VERIFY-01 | 15 min, plus 15 optional |
| `pixels-and-scaling.md` | CANVAS-UI | 15 min |
| `decoding.md` | DECODE-01 | 10 min |
| `screen-reader.md` | NVDA and Orca | 15 min |
| `text-size.md` | text scale | 10 min |
| `trackpad.md` | trackpad wheel and pan | 10 min |
| `storage.md` | hard disk and SMB, disconnected drive | 10 min with a stick, 10 more each for disk and share |
| `windows-integration.md` | Explorer, clipboard, Recycle Bin, no network traffic (SYS-01) | 20 min |

The times are estimates. Nobody has timed a run.

## Checks

- **Test-file block in the README:** run in Windows PowerShell 5.1 as it stands in the README, with only the target folder changed to a scratch folder. It finished with "Done." and made all seven folders. An earlier version without the `set` folder also ran in PowerShell 7, and refused to run when the folder already existed.
- **Test pictures:** `photo-01`, `photo-20` and the pixel grid were looked at or read back. The numbers fit, the dots alternate and the edge is red.
- **Labels and keys:** names in bold were searched for in `ui/` and `src/app/`; the ones not found there are Windows' own, launcher files or put together at run time.
- **Grant check:** `git diff --name-only ae63f05..HEAD` lists only `docs/runbooks/*` and this file.
- **`ctest` and fail-before evidence:** not applicable. No code or test changed, and nothing was built.

- **Order of steps:** each runbook was read against the code for the view, window and monitor that a step leaves behind. That found steps that began in the wrong place, now fixed.

## Unverified

- No runbook was followed in a running app or on hardware. The expected results come from the code. The row asks a fresh reviewer to follow each one on a built viewer.
- What NVDA, Orca, a trackpad driver or a USB stick really does is unknown until the user's run.
- Steps in Windows, Paint, Resource Monitor and NVDA were written from general knowledge. Names can differ between versions.

## Decisions taken

- An eighth file for Explorer, the clipboard and the Recycle Bin. It needs no special hardware, and storage would have become too long with it. The alternative was to spread the checks over the seven files.
- One pasted PowerShell block makes the test files, so no download and no photo of the user's is needed. It stops if its folder exists. The alternative was a script file in the repository, which this docs-only packet doesn't cover.
- Copy steps name the command beside the key, because the two copy keys will swap.
- Pinch on a trackpad, and Windows' own text size, are "note what happens", without pass or fail. No requirement or code promises a result.
- A sideways swipe in Pan mode has the correct result as its expectation, although the code suggests that it fails (below).

## Mismatches between documents and app

1. The decision file has Ctrl+C for the file and Ctrl+Shift+C for the path. `main` has the reverse until CLIPBOARD-FIX lands. Actual size is `1`, not Ctrl+1.
2. Dragging out of Glancelot isn't built, and files copied in Explorer can't be pasted into Glancelot. The runbook marks both as not built.
3. Holding an arrow key moves one photo only. `command_registry.cpp` marks Next and Previous as repeating, but the shortcuts in `ui/Main.qml` set `autoRepeat: false` and nothing reads the flag.
4. Suspected defect: in Pan mode, `handleWheel` in `ui/Main.qml` pans by `pixelDelta.x` only, and uses a sideways `angleDelta` as a vertical one. If Windows sends no `pixelDelta`, a sideways swipe moves the photo up or down. Trackpad check 1 tests it.
5. README, TESTING and SUPPORTED-CAPABILITIES say that paste never asks. It asks on a name clash and for companion files.
6. SUPPORTED-CAPABILITIES says that following the system's high contrast isn't delivered. The code has it.
7. Text size stops at 150%. E6-PART2's acceptance names 200%.
8. The Info button and the I key show nothing on a new profile (INFO-PANE-FIX, PR 79). The runbooks don't use them.
9. The Open dialog, About and the grid still say "JPEG and PNG" only (OPEN-FILTER-STRINGS).

## Answered by the lead

- Holding an arrow key will repeat in 1.0. The new row KEY-REPEAT-PAN covers it, with the sideways swipe (mismatches 3 and 4).
- Whoever changes a key updates the runbooks in the same PR: CLIPBOARD-FIX and C2. The keys are in `windows-integration.md`, `pixels-and-scaling.md`, `second-monitor.md` and `screen-reader.md`.

## After the review

`docs/verification/F5A-REVIEW.md` (on `claude/review-f5a`) asked for six changes at `005590e` and had nine notes. All are in. In addition, every step that deletes, cuts, moves or renames names its file and first has the user check the selection, and no clean-up step comes before a check that the user's own photos are still in their place.
