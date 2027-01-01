# CLOUD-FILES handoff: photos in synchronised folders

- **Branch:** `claude/cloud-files`, PR [dvortsis/glancelot#166](https://github.com/dvortsis/glancelot/pull/166) (draft), against `claude/file-safety-02`
- **Exact base:** `7bf51f3e1c87f1949477334fb7d0fccbc740f58a`, the tip of PR 155, which is based on `lead/integrate-19`. **PR 155 lands first**
- **Code tip:** `ede359bf54c975b96c02bee36289f384e427c351`. Later commits change only documents unless they say otherwise. The queued runs have this commit
- **State:** nothing has been compiled or tested yet. Two Linux runs are queued, and the Windows runs are planned. See "Tests"
- **Review:** `docs/verification/CLOUD-FILES-REVIEW.md` on `claude/review-cloud-r1` read `335a3837`, and `CLOUD-FILES-REVIEW-R2.md` on `claude/review-cloud-r2` read `aa72d91c`. Both asked for changes. The next two sections say what has changed

## Since the second review

The range is `aa72d91c..ede359bf`.

| Point | Now | Small? |
|---|---|---|
| `whatWasOpenedCountsAsHere` couldn't pass | The test hook `contentHookForTesting` says what `contentOf()` answers, on both systems | yes |
| The status lay over the download's box and its button | The status is hidden while the box shows the download in that window. The box moves above the progress of a copy, and notices move above the box. Its sentence wraps, and the button goes below it where there is little room | **no**, new geometry in `Main.qml` and `DeleteFlow.qml` |
| Also hidden during a download, which nobody asked for | The animation's controls and the zoom navigator. They belong to the photo before it and would lie over the box | **no**, a choice of mine |
| Stop with the preview in a window of its own beside the grid | The button and Esc work there too | yes |
| An opened file that is freed up later | `contentVersion()` also has the room that the file takes on the drive, on Windows | **no**, and open until the numbers are in, see "Tests" |
| `--clean` and links | Asks for the link bit of the tag at the sync folder, its subfolder and each entry, and leaves a run with a link in its folders alone. An empty folder `run-...` goes | **no**, new logic in the test's sync program |
| Margins right to left | The wide margin is where the sentence begins | yes |
| `META-ROLES.md` point 7, runbook | One line; the new step 4, with steps 2 and 3 joined | yes |

New tests: `nothingLiesOverTheDownload` (16 cases in one window: both views; a copy, a notice, both; right to left; narrow; 200 percent), a third row of `aButtonStopsTheDownload`, and on Windows `aFreedFileIsAnotherVersion` and `clearingFollowsNoLink`. `coverOf()` looks at what is drawn over the four corners of the button.

## Since the first review

| Point | Now | Small? |
|---|---|---|
| A wait that takes what it waits for (`cloud_files_ui_tests.cpp`) | It waits for `available()` and then acquires. The other calls are outside such a wait | yes |
| A sync folder left by a broken-off run wasn't found | One fixed place, an identity in the registration, and a file that is open while a run goes on. See "Tests" | **no**, new logic in the test's sync program |
| "Not enough resources" of the sync program counted as a full disk | Counts as "couldn't be downloaded" | yes |
| A file whose mark can't be read went to the Recycle Bin | It stays, with a message (`Content::Unknown`) | yes |
| "Recall on open" has the bit of extended attributes | No longer asked for, anywhere | yes |
| Files that keep their mark after a download | What a person has opened counts as here until the app ends, by path and version | **no**, it touches the worker, thumbnails, animations, details and look-ahead |
| `fetchPath`, late watcher event | Cleared when nothing loads any more. The reason of a failed or stopped download stays until somebody asks again | `fetchPath` yes, the reason **no** |
| Stop for mouse and touch | A button beside the progress, in the Both view and the Photo view | **no**, new in the window |

## What a person sees

- Photos in a OneDrive folder are listed, stepped through, copied and moved like all others. Only symbolic links, junctions and mounted folders are links.
- A photo whose content is only online has a tile with a picture glyph and "Online only". Screen readers hear "online only" after the name. If Glancelot still has a preview from before, it shows that.
- Browsing downloads nothing: no previews, no look-ahead, no dates, ratings or details.
- Opening such a photo downloads it. The photo before it goes away, and the status says "Downloading this photo: 3 of 8 MB. Press Esc to stop." The app stays usable. Esc stops only the download, and so does the button "Stop" beside the message on the canvas (44 pixels high, "Stop the download" for screen readers).
- Holding Next downloads only the photo where the person stops, after 0.6 seconds of rest. The same goes for the grid's cursor in the Both view.
- A photo that the app itself has gone to (the first one of a folder, after a delete, at the start, another tab) isn't downloaded. It says "This photo is only online. Press F5 to download it."
- A failure names its cause (no connection, sync program not running, not signed in, too long, not allowed, no space) and what helps, then "press F5 to try again". That message stays when something about the file changes on disk meanwhile.
- A photo that was opened counts as being here until the app ends, also if the sync program leaves its mark on it.
- Deleting one is refused: the photo stays, and the message says to open it first or to delete it with the app or website that syncs it. If Windows can't say where the content is, the photo stays too.
- The same rule for a folder's contents (Windows): the folder stays, and the message names one file in it that is only online. If a part of the folder can't be read, it stays too, and the message says so. While Glancelot looks through a folder, the dialog says that it is being checked and offers Stop.
- A slideshow downloads the photos that it shows, one at a time. If one isn't there after the slide's own time plus three seconds, or fails, it goes on.
- If the content of the photo on screen leaves this computer, the picture stays.

## How it works

- **One rule.** `tagLeadsElsewhere()` in `src/core/link_policy.hpp` is PR 155's, unchanged. Lists, steps, the tree, copy, delete, the journal and the file identity use it.
- **One refusal.** The worker answers "only online" for such a file before it opens it, unless the request names the version of the file that a person has opened (`--opened`, or `opened` for a thumbnail) and the file still is that version.
- **Opened files that keep their mark** are in `src/app/opened_online.hpp`, by path, size and time, and on Windows also by the room that the file takes on the drive. After a download the worker says whether the mark is still there; only then is the file remembered. A file that is freed up again takes no room, so it is another version. When the viewer reads the details and the mark has gone, it forgets the file. The look-ahead, the details, tiles, comparison and the other pictures of an animation or a document all ask there.
- **The download** is a worker of its own (`--fetch`, `src/app/online_fetch.hpp`) that reads the file from start to end. Ending that process is how it is cancelled. It holds no memory lease and has no time limit of ours.
- **A folder before it is moved to the Recycle Bin** is looked through by `lookAgain()` in `src/core/file_operations.cpp`, on the worker thread and right before the shell gets it. That look existed already, for long paths. It now also ends at the first file whose content is only online. It reads names and marks only, opens no file, enters no link and hears Stop. The confirmation doesn't say it beforehand, because the look runs as late as possible.
- Both programs tell Windows at their start that they want to see these marks (`showOnlineOnlyFiles()`). Windows can hide them otherwise.

Who reads what, and where it is refused:

| Reader | Refused by | Test row (`nobodyReadsAMarkedFile`) |
|---|---|---|
| Preview tiles and filmstrip | the worker | preview tile |
| Look-ahead | the viewer doesn't ask; the worker would refuse | look-ahead, look-ahead of a RAW preview; also `theViewerLooksAheadOnlyAtPhotosThatAreHere` |
| Comparison (PR 156, not on this branch) | the worker, as for every request | comparison, comparison in full: the same kind of request through `DecodeClient` |
| Details | **not the worker:** the viewer reads them itself, with a check by the same rule in `readMetadata()` | details |
| Dates and ratings for sorting and filters | the existing rule "not known" (`metadata_keys.cpp`) | none of its own here; `meta_roles` has the rule |

## Contract change, granted by the lead

`include/glancelot/viewer_controller.hpp`: `Q_INVOKABLE void preview(const QString& file, bool wanted)`. `open()` keeps its meaning for every caller. For a photo that is here, `preview()` is `open()`, whoever put the cursor there: `aPreviewOfALocalPhotoIsAnOpen` compares both, with four rows. The comment at `link` in `include/glancelot/file_operations.hpp` was granted too.

## Where it meets other pull requests

`git merge-tree` of this branch with each of them:

| PR | Conflicts | What to do |
|---|---|---|
| 155 | is the base | Lands first |
| all with a message at the bottom | | **While `app.downloadRect` isn't null, whatever has its place at the bottom of the preview is above it or hidden** |
| 162 | `CMakeLists.txt`, `file_operations.cpp`, `read_target.hpp`, `decode_protocol.hpp`, `PhotoGrid.qml`, translations | In `PhotoGrid.qml`, at the tile's `onStatusChanged`, both parts are needed: `previewFailed` with `!online`, and `pictureShown`. In `read_target.hpp`, keep both additions. It changes other lines of `DeleteFlow.qml`, without a conflict. Both set protocol 4. **Whoever lands later takes the next free number**, also against 158. It is in one place, `kDecodeProtocolVersion`; the tests read it from there |
| 159 (E4) | `viewer_controller.cpp`, `Main.qml`, translations | See below |
| 153 | none | |
| 156, 157 (C3) | `CMakeLists.txt`, not caused by this packet; 157 also `Main.qml` and translations | `Main.qml`, in `escapeContent()`: both lines stay, `stopDownload()` first. The new `viewer.open(row.path)` in `CompareFlow.qml` is right as it is. A pane gets the worker's `kOnlineOnly` and would show its general message. **Rule for the join (lead, January 1, 2027):** a pane downloads the photo that the person put into it. A pane that follows by itself doesn't; it says "Online only" and offers the download |
| 134 (C2A) | `CMakeLists.txt`, `worker/main.cpp`, `Main.qml`, `DeleteFlow.qml`, `PhotoGrid.qml`, translations | "Next unreviewed" calls `viewer.open()`, which counts as opening by hand. It becomes `preview(path, true)`, with the rest time of a step. Its `isRemote()`, which it asks about the sidecar, becomes `isOnlineOnly()`. An online-only sidecar still counts as one that can't be read now. **New in this round:** also `Main.qml` and `DeleteFlow.qml`, because its culling bar has a place at the bottom as well. The order from below is: bar, progress of a copy, download, notice or status. So `lowest` of `progressBox` also gets the bar's upper edge as a limit, `lowest` of the notice is 134's and the rest of it this packet's, and the status is hidden for either reason |
| 144 | `navigation.cpp` | `link()` keeps 144's third argument (`hidden`) and this packet's comment. `isLink()` joins without a conflict and then has both parts |
| 158 | `Main.qml`, translations | In the status, both conditions are needed: `downloadRect` and `rawPreviewShown`. The protocol number too |

**E4 and `preview()`.** In PR 159 an opened photo is a move of the kind `Photo`. `wanted` belongs to that move:

1. `RecoveryUx::Move` gets `bool wanted`. `open()` by a person sets it. `preview()` passes its argument, a step sets it with the rest time. The controller's `nextWish` goes away, because the newest move answers the question. What the app does by itself is no move, so it wants nothing.
2. `cursorWaits()` stays as it is: while a move is open, the cursor opens nothing, so `preview()` isn't called.
3. When that move ends without arriving, `onStayed` calls `schedulePreview()`. `pickedPath` must still be there then, so `previewDebounce` clears it only when it really calls `preview()`.
4. A newer move ends a download that is running, as `cancel()` does now.
5. An offered photo and a failed download set `retryHelps`, so E4's "Try again" button takes the place of "press F5" in these texts.

## Decisions taken

- **Rest time 600 ms.** Longer than the usual delay before a held key repeats. 300 ms would download the first photo of each held run.
- **No Windows thumbnail.** Asking Windows even for a cached one loads the sync program's shell extension into Glancelot. That isn't cheap or safe enough. The tile says "Online only".
- **A process for the download,** not a thread. A blocked read can't be cancelled safely in a thread, and closing the app would wait for it.
- **Delete is refused before the shell is asked.** According to Microsoft, such a file doesn't come into the Recycle Bin of this computer. The lead agreed to this for 1.0. `whatTheShellDoesByItself` reports what the shell does when it is asked, so that the rule can be judged later.
- **"Recall on open" isn't asked for.** It has the same bit as "has extended attributes", which ordinary files can have. What a sync program keeps online has "recall on data access". The alternative, to trust the bit in directory listings only, would have needed two rules. Folders of other programs that show files which don't exist at all (ProjFS) count as ordinary ones.
- **Opened files are remembered only while they keep their mark,** and only in memory. To remember all would have had a photo downloaded in the background after "Free up space".
- **The Stop button takes no keyboard focus.** Esc does the same, and the keys stay where they are.
- **The words for a folder** are those for a photo: "Download such files first, or delete the folder with the app or website that syncs it".
- **The dialog stays open for a single folder on Windows,** as it already does for several items, so that Stop is there from the start. For a small folder it closes at once. The alternative, to open it again after a moment, would flicker and move the focus.
- **F5 is a wish.** Known limit: F5 in the grid also downloads the photo that is open, if that one is only online.
- **Steps of the slideshow** count as steps, so it downloads what it shows (agreed by the lead). It fetches nothing ahead. A photo that it leaves counts as one that couldn't be opened: after five in a row the slideshow ends with the usual notice.
- **A photo that changed on disk** and whose new version is only online keeps its old picture, with the usual message.

Known limits: the filmstrip shows such a photo by its name, as for a failed preview. In the grid's details mode only the tooltip and the screen reader text say "online only". A symbolic link to an online-only file isn't recognised as one. Cancelling a copy is noticed only between two reads; closing the app waits at most five seconds for it. The tile of an opened file that keeps its mark goes on saying "Online only". Whether an opened file that is freed up again is noticed depends on the numbers named under "Tests". The tags of DFS and NFS go to the follow-up of PR 155.

## Files outside the grant

All granted by the lead on January 1, 2027, with the lines needed now. `read_target.hpp` and `DeleteFlow.qml` came with the lead's later request about folders:

| File | Why |
|---|---|
| `src/worker/main.cpp`, `decode_protocol.hpp` | The refusal, `--fetch`, `--opened`, the protocol number |
| `src/app/online_fetch.hpp` (new) | The download |
| `src/app/opened_online.hpp` (new) | Files that a person has opened and that keep their mark (after the review) |
| `src/app/decode_client.cpp`, `animation_stream.hpp`, `thumbnail_service.cpp` | The opened version goes with the request; two or three lines each |
| `src/app/fs_revision.hpp` | `contentVersion()`: the size and time of a file as text, and on Windows its room on the drive |
| `src/app/viewer_controller.cpp` | Who wished for what; rest, download, stop, messages; look-ahead |
| `src/app/directory_entry_model.cpp` | The role for the tile |
| `src/app/metadata_parser.cpp`, `app/main.cpp` | A few lines, and one |
| `tests/meta_roles_tests.cpp` | Two lines: "recall on open" no longer means online |
| `src/app/file_operation_service.cpp` | The messages for delete |
| `src/core/file_operations.cpp`, `read_target.hpp` | The look through a folder, and a hook for its tests |
| `ui/DeleteFlow.qml` | The dialog says that a folder is being checked. The notice stays above the download |
| `ui/Main.qml` | Esc, the panel in the preview, the Stop button, who moved the cursor, the slideshow's wait. During a download the status, the Both view's notice, the animation's controls and the zoom navigator make room |
| `docs/contracts/META-ROLES.md` | One line: which marks count |
| `docs/runbooks/README.md` | One row |

## Tests

New: `cloud_files` (rule, worker, viewer; on Windows also files with the system's own mark, and a folder that a small sync program of the test keeps online) and `cloud_files_ui` (the shipped window). On Linux a worker in the test plays the sync program's part.

Nothing has run yet, so there is no `ctest` output:

| Run | What | Log |
|---|---|---|
| Linux, main | 40 test programs, now also `animation` | `cloud-ede359bf.log`, queued |
| Linux, faults | 29 faults that must fail, 2 controls that must pass | `cloud-ede359bf-faults.log`, queued |
| Windows, main | The same and `long_paths_ui` | planned, in the lead's `win-cloud` folder |
| Windows, faults | 52 faults, 2 controls | planned, same folder |

Earlier runs of `e9617eb5`, `543ab4ab` and `542f0450` were taken out of the queue before they started.

**Does the room on the drive tell a freed file?** `aFreedFileIsAnotherVersion` writes a line `ALLOCATED ...` with the size, time and room of one file while it is online, downloaded and freed up. If the numbers for "downloaded" and "freed up" are the same, the test fails. Then the lead's rule is to take the room out of `contentVersion()` again and to name the case as a limit. A SKIP that says "couldn't free the file" means that it is undecided.

**The shell's own answer** is a line `SHELL-ONLINE-ONLY: ...` for a file and one for a folder that holds such a file. It decides nothing. The test needs `GLANCELOT_TRASH_SMOKE=1`, like the other tests with the real Recycle Bin. In the Windows faults run, `cf_control_core` sets it, so the lines are in `cf-control-core.txt`; the hosted Windows job sets it too. The shell may put two small generated items into the Recycle Bin of that machine.

**Fail-before evidence** comes from the faults run. Each fault takes one part of the packet away (`CF_FAULT`), in one build. A red fault counts only when its log shows that the intended check failed. A wrong name, a crash or a timeout is red too. No fault covers the tile's second request for a preview when the content has come (`askAgain`): the folder watcher asks again as well, so the test passes without it.

**What the Windows test machine can show.** Not known until the run. `cloud_files_provider` registers a folder of the test's own with `CfRegisterSyncRoot` and makes placeholders in it. If Windows refuses that, nine tests are skipped with the error code, and the program still passes. **Look for SKIP lines in the results.** In that case the files with the `OFFLINE` mark remain. 

**The sync folder of the tests** is `glancelot-cloud-files-test` in the user's local application data. It can't be in the folder for temporary files, because each run of `ctest_report.py` has a new one. It is the one place outside a `QTemporaryDir` that the tests write to, and it has a marker file of its own.

- Each run has its own folder in it, with a file that stays open while the run goes on. The provider unregisters the sync root when its input ends, also when the test dies.
- If the provider itself was broken off, the next run clears the folder. It unregisters only a root that carries the test's own identity, and it leaves alone a run that goes on, a root with another identity, a folder of which Windows doesn't say whose it is, and a run with a link in its folders. An empty folder `run-...` goes, and any other folder stays. `aBrokenOffRunIsClearedByTheNext` and `clearingFollowsNoLink` cover this.
- By hand: `cloud_files_provider --clean <that folder>`.

**What it can't show:** the real OneDrive. That is `docs/runbooks/ONEDRIVE.md`, ten steps for the user.

Failure and cancellation cases covered: each reason of a failed download, and a retry; stop; a step during a download; a worker that ends; content that leaves while the photo is shown; refused delete; a folder with such a file at the top and deep down, a stopped look, a part that can't be read; a slideshow past a photo that doesn't come or fails; a file whose mark can't be read; a change on disk after a failed or stopped download; a sync program that was broken off.

## Unverified

- Everything until the runs are in.
- Whether Windows still changes the room of a file shortly after a download, for a file that keeps its mark. Then the photo that was just downloaded would be offered once more. The worker closes the file before it notes the room. No test has such a file with a real download: files with the `OFFLINE` mark aren't downloaded, and files in the test's sync folder lose their mark.
- Known only from memory: how Microsoft's `symlink_status` treats these tags (the code doesn't rely on it for them); what unregistering does to the placeholders; that ending the worker cancels the request (`aSyncedDownloadCanBeStopped` asks); the 4 KB steps in which a provider hands data over.
- Microsoft's documentation contradicts itself on whether Windows shows a program these marks by default. So both programs ask for them.
- Right after a download, Windows may change the file's change time while it is decoded. The decode then says "changed while decoding", and the watcher opens the photo again.
- Whether the test's sync program can make a folder with a file in it. If not, two checks say so and the rest goes on.
- What `CfGetSyncRootInfoByPath` answers for a folder that no sync program manages. Two codes are expected. With another one the tests still run, and a left folder that isn't empty would stay.
- Colours, sizes and words of the tile, of the Stop button and of the delete dialog on a real screen.

The ui-design-skills for application interfaces, layout and spacing, typography and icons were read before the QML changes, and the one for component geometry before the Stop button.

## Other failures

One slip of my own: commit `6c7874db` was pushed although `pr_guard.py` had found an error, because the command behind it hid its exit code. The finding was harmless (a check on a line that the guard reads as a short deadline) and is fixed in `4f5af853`. Lesson: don't pipe the guard into `tail` before a push.

## Open questions for the lead

None. The questions about the slideshow and the comparison pane are answered and written in above.
