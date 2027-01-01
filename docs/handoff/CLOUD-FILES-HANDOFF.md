# CLOUD-FILES handoff: photos in synchronised folders

- **Branch:** `claude/cloud-files`, PR [dvortsis/glancelot#166](https://github.com/dvortsis/glancelot/pull/166) (draft), against `claude/file-safety-02`
- **Exact base:** `7bf51f3e1c87f1949477334fb7d0fccbc740f58a`, the tip of PR 155, which is based on `lead/integrate-19`. **PR 155 lands first**
- **Code tip:** `642ca52cdeb8587463e46d3873007a418f7abeee`. Later commits change only this document unless they say otherwise. The Linux runs have `e9617eb5`; after it only a test for Windows has changed
- **State:** nothing has been compiled or tested yet. Two Linux runs are queued, and the Windows runs are planned. See "Tests"

## What a person sees

- Photos in a OneDrive folder are listed, stepped through, copied and moved like all others. Only symbolic links, junctions and mounted folders are links.
- A photo whose content is only online has a tile with a picture glyph and "Online only". Screen readers hear "online only" after the name. If Glancelot still has a preview from before, it shows that.
- Browsing downloads nothing: no previews, no look-ahead, no dates, ratings or details.
- Opening such a photo downloads it. The photo before it goes away, and the status says "Downloading this photo: 3 of 8 MB. Press Esc to stop." The app stays usable. Esc stops only the download.
- Holding Next downloads only the photo where the person stops, after 0.6 seconds of rest. The same goes for the grid's cursor in the Both view.
- A photo that the app itself has gone to (the first one of a folder, after a delete, at the start, another tab) isn't downloaded. It says "This photo is only online. Press F5 to download it."
- A failure names its cause (no connection, sync program not running, not signed in, too long, not allowed, no space) and what helps, then "press F5 to try again".
- Deleting one is refused: the photo stays, and the message says to open it first or to delete it with the app or website that syncs it.
- If the content of the photo on screen leaves this computer, the picture stays.

## How it works

- **One rule.** `tagLeadsElsewhere()` in `src/core/link_policy.hpp` is PR 155's, unchanged. Lists, steps, the tree, copy, delete, the journal and the file identity use it.
- **One refusal.** The worker answers "only online" for such a file before it opens it, unless the request says `--fetched`. Only the viewer's decode after a download says so.
- **The download** is a worker of its own (`--fetch`, `src/app/online_fetch.hpp`) that reads the file from start to end. Ending that process is how it is cancelled. It holds no memory lease and has no time limit of ours.
- Both programs tell Windows at their start that they want to see these marks (`showOnlineOnlyFiles()`). Windows can hide them otherwise.

Who reads what, and where it is refused:

| Reader | Refused by | Test row (`nobodyReadsAMarkedFile`) |
|---|---|---|
| Preview tiles and filmstrip | the worker | preview tile |
| Look-ahead | the viewer doesn't ask; the worker would refuse | look-ahead, look-ahead of a RAW preview; also `theViewerLooksAheadOnlyAtPhotosThatAreHere` |
| Comparison (PR 156, not on this branch) | the worker: its request has no `--fetched` | comparison, comparison in full: the same kind of request through `DecodeClient` |
| Details | **not the worker:** the viewer reads them itself, with a check by the same rule in `readMetadata()` | details |
| Dates and ratings for sorting and filters | the existing rule "not known" (`metadata_keys.cpp`), now also for files marked "recall on open" | none of its own here; `meta_roles` has the rule |

## Contract change, granted by the lead

`include/glancelot/viewer_controller.hpp`: `Q_INVOKABLE void preview(const QString& file, bool wanted)`. `open()` keeps its meaning for every caller. For a photo that is here, `preview()` is `open()`, whoever put the cursor there: `aPreviewOfALocalPhotoIsAnOpen` compares both, with four rows. The comment at `link` in `include/glancelot/file_operations.hpp` was granted too.

## Where it meets other pull requests

`git merge-tree` of this branch with each of them:

| PR | Conflicts | What to do |
|---|---|---|
| 155 | is the base | Lands first |
| 162 | `CMakeLists.txt`, `file_operations.cpp`, `decode_protocol.hpp` | Both set protocol 4. **Whoever lands later takes the next free number**, also against 158. It is in one place, `kDecodeProtocolVersion`; the tests read it from there |
| 159 (E4) | `viewer_controller.cpp`, `Main.qml`, translations | See below |
| 153 | none | |
| 156, 157 (C3) | `CMakeLists.txt`, not caused by this packet | A pane gets the worker's `kOnlineOnly` and would show its general message. It should say "Online only" and offer the download |
| 134 (C2A) | `CMakeLists.txt`, `worker/main.cpp`, `PhotoGrid.qml`, translations | It asks `isRemote()` about the sidecar, not the photo. An online-only sidecar counts as one that can't be read now. Unchanged here |
| 144 | `navigation.cpp` | |
| 158 | translations | The protocol number too |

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
- **Delete is refused before the shell is asked.** According to Microsoft, such a file doesn't come into the Recycle Bin of this computer. This is stricter than the lead's answer, which was that the file stays if the shell wouldn't recycle it. So no test here shows what the shell itself would do.
- **F5 is a wish.** Known limit: F5 in the grid also downloads the photo that is open, if that one is only online.
- **Steps of the slideshow** count as steps, so it downloads what it shows. See the open questions.
- **A photo that changed on disk** and whose new version is only online keeps its old picture, with the usual message.

Known limits: the filmstrip shows such a photo by its name, as for a failed preview. In the grid's details mode only the tooltip and the screen reader text say "online only". A symbolic link to an online-only file isn't recognised as one.

## Files outside the grant

All granted by the lead on January 1, 2027, with the lines needed now:

| File | Why |
|---|---|
| `src/worker/main.cpp`, `decode_protocol.hpp` | The refusal, `--fetch`, `--fetched`, the protocol number |
| `src/app/online_fetch.hpp` (new) | The download |
| `src/app/decode_client.{hpp,cpp}` | `Request::fetched` |
| `src/app/viewer_controller.cpp` | Who wished for what; rest, download, stop, messages; look-ahead |
| `src/app/directory_entry_model.cpp` | The role for the tile |
| `src/app/metadata_parser.cpp`, `app/main.cpp` | One line each |
| `src/app/file_operation_service.cpp` | The message for delete |
| `ui/Main.qml` | Esc, the panel in the preview, who moved the cursor |
| `docs/runbooks/README.md` | One row |

## Tests

New: `cloud_files` (rule, worker, viewer; on Windows also files with the system's own mark, and a folder that a small sync program of the test keeps online) and `cloud_files_ui` (the shipped window). On Linux a worker in the test plays the sync program's part.

Nothing has run yet, so there is no `ctest` output:

| Run | What | Log |
|---|---|---|
| Linux, main | 31 test programs | `cloud-e9617eb5.log`, queued |
| Linux, faults | 16 faults that must fail, 2 controls that must pass | `cloud-e9617eb5-faults.log`, queued |
| Windows, both | The same, without one fault that only Linux has, and 8 more | planned, in the lead's `win-cloud` folder |

**Fail-before evidence** comes from the faults run. Each fault takes one part of the packet away (`CF_FAULT`), in one build. A red fault counts only when its log shows that the intended check failed. A wrong name, a crash or a timeout is red too. No fault covers the tile's second request for a preview when the content has come (`askAgain`): the folder watcher asks again as well, so the test passes without it.

**What the Windows test machine can show.** Not known until the run. `cloud_files_provider` registers a folder of the test's own with `CfRegisterSyncRoot` and makes placeholders in it. If Windows refuses that, six tests are skipped with the error code, and the program still passes. **Look for SKIP lines in the results.** In that case the files with the `OFFLINE` mark remain. The provider unregisters the folder when its input ends, also when the test dies, and the next run clears what a power cut left.

**What it can't show:** the real OneDrive. That is `docs/runbooks/ONEDRIVE.md`, ten steps for the user.

Failure and cancellation cases covered: each reason of a failed download, and a retry; stop; a step during a download; a worker that ends; content that leaves while the photo is shown; refused delete.

## Unverified

- Everything until the runs are in.
- Known only from memory: how Microsoft's `symlink_status` treats these tags (the code doesn't rely on it for them); what unregistering does to the placeholders; that ending the worker cancels the request (`aSyncedDownloadCanBeStopped` asks); the 4 KB steps in which a provider hands data over.
- Microsoft's documentation contradicts itself on whether Windows shows a program these marks by default. So both programs ask for them.
- Right after a download, Windows may change the file's change time while it is decoded. The decode then says "changed while decoding", and the watcher opens the photo again.
- Colours, sizes and words of the tile on a real screen.

The ui-design-skills for application interfaces, layout and spacing, typography and icons were read before the QML changes.

## Other failures

One slip of my own: commit `6c7874db` was pushed although `pr_guard.py` had found an error, because the command behind it hid its exit code. The finding was harmless (a check on a line that the guard reads as a short deadline) and is fixed in `4f5af853`. Lesson: don't pipe the guard into `tail` before a push.

## Open questions for the lead

1. The **slideshow** downloads each online-only photo that it reaches, although the app makes those steps. I recommend to keep that, because a person started it and wants to see the photos. The alternative is to pass over them.
2. After PR 156: should a comparison pane download the photo that is put into it? I'd say yes, because a person chose it.
