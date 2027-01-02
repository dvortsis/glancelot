# Eight small points from the reviews of batches 26 and 27

Tasks: D3, CLOUD-FILES, PERF-TRACE-LAZY, SIDECARS-NOT-TILES, MARKS-AT-FORCED-EXIT. Branch `claude/small-jan2`, cut from `lead/integrate-27` at `d7e6949156dfcaaf54f82d639bb47c9680eb2235`. The last code commit is `66a35d83`; after it come only this document and one comment in a test. The base has moved on to `3d44b86c` since, and a trial merge with that has no conflict. Pull request 205 (draft, base `lead/integrate-27`).

All eight points were still open in the code of the base.

## What changed

| Point | Task | Before | Now | Commit |
| --- | --- | --- | --- | --- |
| 1 | D3 | Every icon made the two animations of a spinner | `ui/SpinnerMotion.qml` has them, and `ui/UiIcon.qml` makes one when an icon is first to turn. The limit of 30,000 objects stays | `46bb6ad4` |
| 2 | CLOUD-FILES | A click in the filmstrip on the photo that was being downloaded started the download anew | The grid and the filmstrip have one rule, `openPicked()` in `ui/Main.qml`. What shows or is being downloaded goes on, what is only offered is downloaded at once, what failed is read again | `efa4d1a2` |
| 3 | D3 | "Wait until the photo is shown again." showed only in the main window | It shows in the window where the key was pressed (`compareFlow.say()`, which had that rule already). The button of a mark uses the same way | `18838bbb` |
| 4 | D3 | Copy file and Copy path were refused for files in the grid and for a folder in the tree too | See the table below | `66a35d83` |
| 5 | D3 | The list of red runs called both runners a service | The one with Linux is a service, the one with Windows starts with its desktop session | `aa278169` |
| 6 | PERF-TRACE-LAZY | 2.5 MB were filled at every start | They are set aside when the trace is first switched on, and then kept | `3f4b1165` |
| 7 | SIDECARS-NOT-TILES | "also belong to another file", though the folder couldn't be read; "Open it first" for an .xmp file; one header included twice | The first text names the folder that couldn't be read, the second says "Download it first", and the header is included once | `925d6840` |
| 8 | MARKS-AT-FORCED-EXIT | After a rename the notice still showed the old name | It changes in its place, with its button, and isn't spoken again. One that was closed stays closed | `d0eacdad` |

Point 4, while the photo is held back:

| Command | It acts on | Held back |
| --- | --- | --- |
| Move current photo to the bin, Copy image | always the open photo | always |
| Marks | the open photo, or the grid's selection | unless the keys are in the grid |
| Copy file, Copy path | `namedTarget()` | only if that is the open photo |
| Delete, Rename, Cut, Copy selected files | `actionTarget()` | only if that is the open photo |

What is chosen in the grid's menu is never held back, apart from the first row.

## Runs

Nothing was built or run when this was written. Two runs are queued on the Linux machine. Their logs are named `small-jan2-<first 8 of the tip>.log` and `small-jan2-<first 8 of the tip>-faults.log`.

**Green in the first:** all of it.

**The number of objects** for point 1 is in the lines "… objects, at most 30000: …" and "… icons, and those that aren't a spinner have … animations" of `window_start_ui`. The first run has the numbers after, the faults run those before, on the same base.

**Red in the faults run,** each in a function of its own:

| Fix taken back | Red |
| --- | --- |
| 1 | `window_start_ui`: `onlyASpinnerHasAnAnimation`, `anIconTurnsWhileItIsASpinner` |
| 2 | `cloud_files_ui`: `aClickInTheFilmstripTakesTheOpenPhoto` |
| 3 | `batch26_join`: `aPanelsOwnWindowSaysThatAPhotoIsHeldBack` |
| 4 | `batch26_join`: `onlyCommandsForThePhotoThatIsHeldBackWait` |
| 6 | `perf_trace`: "memory was set aside while the trace was off" |
| 7, rename | `sidecar_move`: `aRenameSaysWhyItNeedsACopy(the folder couldn't be read)` |
| 7, Recycle Bin | only on Windows, `cloud_files`: `aSyncedPhotoIsNotDeletedOutright` |
| 8 | `batch27_join`: `aKeptMarkFollowsARename` |

Every other function in those programs stays green. Point 5 changes only text.

## Cases covered

- An icon that becomes a spinner, is one from the start, is hidden and shown again, and stops being one.
- A click on a photo that is being downloaded, and on a damaged one. The second half of that test was green before too: it guards the rule.
- A panel in its own window; the photo view, the grid, the photo and the tree in the Both view; a real key for Copy path.
- A rename with a known second owner, and with a folder that can't be read.

## Decisions taken

- **One text for every file that the Recycle Bin refuses,** not a second one for .xmp files. "Download it first" is right for each of them, and the text for a folder says the same.
- **The message line of a detached pane** shows what was just said before the older message about the displays. Otherwise an old message could hide the answer to a key.
- **The memory of the trace isn't given back** when the trace is switched off, because a thread that ends late may still have a span. Without memory the trace stays off.
- **The public header of the trace is frozen,** so the test asks `roomForSpans()` in the private `src/core/perf_context.hpp`.
- **The filmstrip** gets the rule from its host, and without a host it opens the photo as before.

## Open questions for the lead

None.

## Noticed, not changed

- "Open a photo first." and "The photo is still loading…" (`reasonForNone()` in `ui/CullingBar.qml`) also show only in the main window.
- In `ui/RestartReport.qml` one icon turns from a spinner into a check mark. It may keep the angle at which it stopped. This was so before, and it is read from the code, not seen.

## Unverified

- Everything until the runs are through. The Recycle Bin's text is compiled only on Windows.
- That the message line of a detached pane prefers the newer text has no test of its own.
- The photo itself in a window of its own. It takes the same way as a panel, but the test for point 3 has only the information panel.
- No look at real windows, and no measurement of the start.

## Pre-handoff checklist

1. Fail-before: the faults run above.
2. Grant: every file belongs to one of the eight points. `cmake/RenderReuseTests.cmake` names the new QML file, so root `CMakeLists.txt` is unchanged. No shared header, workflow or queue row was touched. `docs/handoff/D3-HANDOFF.md` has one corrected sentence.
3. Base: as above, not stacked on anything else.
4. Targeted tests: the first run above.
5. `translations/glancelot_en_XA.ts`: one new text and one changed one, through `translations/pseudolocalize.py`.

UI skills read: application-interface-design, motion-ui.

Conflicts: none in trial merges with `claude/f3-gps-handoff` (`0add5973`) and `claude/marks-waiting` (`128ef2e6`). The second one doesn't touch `ui/KeptMarks.qml` or `ui/DeleteFlow.qml`.

## After the review

An icon that stops turning stands upright again (`ui/SpinnerMotion.qml`): a check mark that took the place of a spinner could stay tilted. `anIconTurnsWhileItIsASpinner` checks it; the run `tilt` takes the line away and must be red at the rotation. `lead/integrate-27` is merged in at `02ea8a22`.

The first Linux run (`cf67543d`) was green in 29 of 31 programs. `cloud_files_ui` was red for the fault of batch 27 that `b7fac684` repairs (the Stop button). `window_start_ui` was red in `anIconTurnsWhileItIsASpinner`, a mistake of the test: its icon had no parent, and Qt never counts such an item as visible again once it was hidden. It has one now. The window is made of 28,011 objects.
