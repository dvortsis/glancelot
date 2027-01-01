# C3 review, part 1: session, decoding and memory (PR 156)

**Verdict: CHANGES REQUIRED.** Three points block: a path that is read after its owner is destroyed, a row of the contract that holds only for the open photo, and missing tests for cases that the handoff calls covered. The first two fixes are small.

- **Reviewer:** a fresh-context Opus subagent that implemented none of this packet.
- **Reviewed:** `git diff 756a911f30cf770a1b2a19fa1d91eb8fe55d6cac bd9e802e32fe09088f07ebc1f00863feef53ab9f` on `claude/c3`: 20 files, +2254/-23. The base is exactly the merge base with `claude/e1b`.
- **Against:** `docs/contracts/COMPARE-PANES.md`, `include/glancelot/compare_panes.hpp`, RESOURCE-LEDGER, DECODE-TIER, the queue row, and the handoff on `claude/c3-view`. Part 2 (PR 157) has its own review. I looked there only for tests and callers that belong to part 1.
- **How:** by reading. Nothing was compiled or run, neither here nor on a test machine.

Line numbers are those of `bd9e802e`.

## Blocking

### B1. A path is read after the job that owns it is gone

`src/app/compare_controller.cpp:437-439`, in `handlers.decoded`:

```cpp
if (job->shown && (contents != job->photo.sourceToken || ...)) {
    m_session->setCandidate(paneOf(generation), job->path);
```

`CompareSession::setCandidate` (`compare_session.cpp:168`) takes the path as `const QString&` and first calls `clear(pane)`. That emits `cancelRequested`, and the controller's handler answers with `m_jobs.remove(generation)`. This destroys the job, and with it the string that `path` refers to. Then `assign(pane, path)` reads it.

Scenario: two photos are compared. Another program saves one of them, and the person zooms into that pane. The detail decode returns other contents, and this line runs. Often another copy of the string still keeps its characters alive, so it seems to work. It is undefined behaviour each time. If the photo was renamed while its detail was being decoded, `CompareController::renamed` gave the job a new string that may have no other owner. Then freed memory is read, which can crash the viewer or start a decode of a garbled path.

Fix: copy the path in `CompareSession::setCandidate` before `clear`, which makes every caller safe. `replaceActive` passes through there too.

No test reaches this line. Add one in which a file's contents change between the first step and the detail: the pane starts again and shows the new photo. Include a rename while the detail is being decoded.

### B2. A compared photo that vanishes by itself is noticed only if it is the open one

The contract says under failures: "A candidate file disappears: its pane is `Failed` ('no longer available') and the session continues." The handoff says the same (decision 8, and "gone by itself" under the covered cases).

`reconcileObservation` (`viewer_controller.cpp:1230-1236`) checks only the viewer's own `path` against the folder's entries. Nothing compares the paths of the other panes with them. `compare.removed` is called only from `reconcileRemovedPaths`, so it hears of the app's own removals, of the open photo and of the whole folder. Nothing in part 2 (`CompareFlow.qml`, `CompareView.qml`, `Main.qml`) makes up for it.

Scenario: A is open and is compared with B. Another program deletes B. B's pane stays `ready`, and `activePath` names a file that is gone. Rename, copy and delete are then offered for it.

Fix: when a complete observation of the folder no longer holds a pane's path, report it through `removed(..., asked = false)`. That path exists. If the lead prefers to leave it out, the contract row and the handoff have to say that only the open photo is watched.

No test covers `asked == false`, not even for the open photo. `aDeletedPhotoLeavesItsPane` calls `reconcileRemovedPaths` itself, which is the other branch.

### B3. Cases that the handoff calls covered, or that the contract asks for, have no test

I searched both test programs, `compare_panes_tests.cpp` and `compare_panes_ui_tests.cpp` on `claude/c3-view`.

| Case | Asked for by | Found |
| --- | --- | --- |
| A worker that hangs (`handlers.timedOut`) | handoff, "covered" | none; no test sets `foregroundDeadlineMs` |
| A missing worker (`FailedToStart`) | handoff, "covered" | none |
| A file gone by itself | handoff, "covered" | none, see B2 |
| The recovery checkpoint holds no compare state | contract, acceptance list | partly: `theModeIsNeverStored` checks `PaneLayout::snapshot()`. No test reads a checkpoint, and `nothingIsSavedByIt` leaves out the session and recovery files |
| Two windows (two processes) compare the same files | contract, acceptance list | none |

By reading, the first two paths are right (a decode ends after the client's 15 s), and so is the checkpoint's layout. So this is about the evidence. The means are there: `foregroundDeadlineMs` already reaches the comparison's client, the fixture decoder can wait, and `decoderProgram` can name a file that doesn't exist. For the two processes, a test or a line in the handoff that says it isn't tested will do.

## Not blocking

1. **Swapping a pane that still loads, after a rename.** `CompareController::renamed` changes only the job's path. `CompareSession::swap` asks again with its own, old path (`compare_session.cpp:83`). The pane then says "no longer available" about a photo that exists. Trying again doesn't help, because it takes the same old name. Let the session learn the new name, or let the controller carry it over.
2. **Detail that the ledger refuses is given up for good.** `give()` sets `noDetail` (`compare_controller.cpp:317`), while the same lack of memory before the decode is tried again after 2 s, doubling to a minute. Decision 6 of the handoff promises the second for both.
3. **The open photo can lose against a pane.** The viewer gives a refused read 5 s, on the ground that other large jobs "end soon, or give way" (`viewer_controller.cpp:216`, `:1796`). A pane's decode does neither: a large progressive JPEG can book nearly all of the shared room, for up to 15 s. Opening another photo ends the comparison, so this is about the open photo itself: it is read again because another program saved it, the comparison starts while it still loads, or the viewer goes on to the next photo after the open one was deleted. Then a memory message can come first. Better: no pane starts while the viewer is loading, and a running one gives way.
4. **The container limit is skipped for first pictures.** `fits` passes `first = true` to `DecodeLadder::allowance` (`compare_controller.cpp:395`). That exception is for the one photo that somebody opened, and here it applies to up to four.
5. **Look-ahead isn't taken up again.** `startPrefetch` returns while a pane decodes (`viewer_controller.cpp:967`), and nothing calls it afterwards. The neighbours are read only after the next step.
6. **A short refusal can become a lasting one.** `failed()` asks `hasRoom` after the refusal. If the other read ends between the two, the pane says "not enough memory" instead of trying again.
7. **A worker that can't be ended holds up all panes.** `m_stopping` waits for its process, for example on a network drive that hangs. One worker at a time is right; after some seconds the other panes should say why nothing comes.

8. **A line of the contract is out of date.** Its acceptance list still wants `TooLarge` for four 60 megapixel photos. With the ladder they are shown scaled, as the same contract says under "Tiers" and the queue row asks. `aPhotoThatIsTooLargeSaysSo` checks both. The lead may correct the line.

## Shared files with other open PRs

For the order of landing; no finding.

- `src/render/image_canvas.*`: `claude/view-05-07`, `claude/background-preset-keep` and `claude/e5-req`.
- `src/app/viewer_controller.*`: most open code PRs, `lead/integrate-19` among them.
- `cmake/ViewerSources.cmake`: `claude/d2-capability`, `claude/b9-restore-ui` and `claude/f3-gps-handoff`.
- `pane_layout.*` and the compare files: none besides part 2.

## Checked and in order

| Question | Result |
| --- | --- |
| Late results | Each decode is fenced by the session's own counter and the process. Replace, swap, remove and end retire the generation before the next request. The viewer's generation is never touched |
| Ledger | One reservation per pane, shared by the picture's key, so the open photo's pixels count once. Every way out releases it. A refused better picture puts the former reservation back |
| Steps of the ladder | The pane's size in physical pixels chooses the first step, up to 4096. Detail is asked for once per picture and is bounded by `canRefine`, `noDetail`, `probed` and `whole`. I found no circle of decodes. 24 and 60 megapixel photos take the scaled step in both layouts |
| Nothing is saved | `snapshot`, `savePreset`, `persist`, `persistWhole`, `restoreSnapshot` and `applyPreset` all use the base mode. A hand-made `compare2` loads as `preview` |
| Bounds | At most four panes, one job per pane and one worker |
| Lifetime | Apart from B1: the session goes before its surface, late canvases are held by guarded pointers, and the window can close in the middle of a decode |
| UI thread | No file access and no decoding in the session, the surface or the controller. It uses the viewer's cache and has none of its own |
| Tests | Deadlines of 20 s and more, no fixed sleeps, no measured speed. Files only in temporary folders |
| Compile errors | None found by reading, for MSVC and GCC |
| Grant | The 20 files are those of the row or of the lead's additions that the handoff lists |

## Unverified

- Everything that needs a build or a run: the compile on both systems, all tests, and the handoff's run that takes out one rule at a time.
- Real memory use with four large photos, the textures on a graphics card, and how smooth linked zoom is.
