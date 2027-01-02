# Batch 26: the join

Branch `lead/integrate-26`, PR 198 (draft), on `lead/integrate-25` at `0c2497aa`, later merged in up to `e8fba10f`. Merged in this order, each with `--no-ff`:

| Packet | Tip | Merge |
|---|---|---|
| D3 with VIEW-05-07 (PRs 163 and 141) | `8905695b` | `b8243a07` |
| ICO (PR 169) | `2652790b` | `71ff55be`, no conflict |
| Cloud files (PR 166) | `730c8170` | `38c5307f` |

The packets have their own reviews. This lists what was written for the join, for the reviewer. Where only include lines, lists or tables of both sides stand one after the other, nothing is listed.

**The first runs were red.** Their causes and fixes are in "Red runs and their causes"; the runs of the fixed head are queued.

## D3 with what batch 25 brought

| Place | What both sides wanted | Now |
|---|---|---|
| `ui/Main.qml`, `onClosing` | C2A waits for marks, B2 for names and new folders; D3 closes a window that can't show a question | The usual questions first. In a window that can show nothing, `unseenClosing.mayClose()` and `mayCloseMarks()` answer instead |
| `ui/UnseenClosing.qml` | D3 knew files only; renames, new folders, a checked paste and marks came later | Written anew: it says what closing stops or waits for, for each of them, and names what is still to be read |
| `ui/SavingMarks.qml` | C2A's dialog after a second of patience; no timer runs reliably in a window that draws nothing | `mayCloseUnseen()` shows the question at once. Closing again counts after one second, so a key that is held or pressed twice closes nothing |
| `ui/Main.qml`, `commandBlockedReason()`, `heldBack`, `heldBackText` | D3 holds back commands on a photo that nobody sees; C2A added marks | Marks are held back too |
| `ui/CullingBar.qml`, `mark()` | The bar's buttons don't go through that check | They ask `host.heldBack` themselves |
| `ui/Main.qml`, `focusAfterLeftOut()`, `focusBackToPhoto()`, `focusBeforeNotice()` | D3 puts the button of a left-out photo after the photo; E4 puts its own buttons there | Photo, left-out photo, E4's buttons, the rest; the same way back |
| `ui/LeftOutPhoto.qml` | D3 knew the photo's own view and the reference window; C3 has panes | Also for a pane: where it stands, whether Tab stops there, smaller in a small pane, without a view. `covered` while the next photo is downloaded |
| `ui/CompareView.qml`, `ui/CompareFlow.qml` | C3's panes show no reason for a photo that the card left out | Each pane has the notice. Enter tries the photo again, and file commands wait while it is held back |
| `src/render/graphics_watch.hpp`, `enter()`, `forget()` | The countdown of "Try again", and a message whose window goes | A further loss doesn't restart the countdown. A window that goes reports after it is no longer the one that tells |
| `tests/path_writes_tests.cpp` | F6's list of places that write | Two entries for the file with the times of the losses |

## Cloud files with what batch 25 brought

| Place | What both sides wanted | Now |
|---|---|---|
| `src/worker/decode_protocol.hpp` | The ready decoder and the download each raised the number | 7 |
| `src/worker/main.cpp`, thumbnails | The request number, and no reading of a photo that is only online | Both |
| `src/worker/main.cpp`, `decodeAhead()` | A ready decoder gets its photo later; a photo that a person has opened comes with `--opened version` | It takes that word, as `readOpened()` does |
| `src/app/sidecar_service.cpp` | META's own check for a remote file | `isOnlineOnly()`, the one check |
| `src/app/metadata_parser.cpp` | Unbuffered reading; no reading of what is online | The check first, then the unbuffered read |
| `src/app/file_operation_service.cpp`, `src/core/file_operations.cpp`, `src/core/read_target.hpp` | The journal and its creation times; links that are only names for something else | Both facts in one look |
| `src/core/navigation.cpp`, `link()` and the check of a photo | Hidden files; a photo that is online counts as readable without being opened | Both |
| `viewer_controller.cpp`, `contentIsOnline()`, `offerContent()`, `fail()` | E4 says what helps when a photo fails; an offered photo is no failure of its format | It blames no format, and E4's "Try again" is there and downloads |
| `viewer_controller.cpp`, `retryFailed()`, `photoAnswered()` | E4 opens both as moves of the app, and the app never downloads | The person asked for it, so it is downloaded: F5 and "Try again" at once, Back and Forward after the usual short rest |
| `viewer_controller.cpp`, a step of a held key | `result.step` (E4's moves) | `Wish::Stay`, as for every step |
| `viewer_controller.cpp`, `reconcileObservation()` | E4's forced look again; a file that changes because its content comes in | The change that a download makes reopens nothing. F5 does |
| `viewer_controller.cpp`, `preview()` | A pick while E4 waits for a folder | The offered photo that is open is only asked for when no move is open |
| `viewer_controller.cpp`, `reconcileRenamedPath()` | The app follows a new name by opening it | That is no wish for the content, and a download that runs goes on under the new name |
| `viewer_controller.cpp`, culling's `shown()` | During a load the marks were for the picture still on screen; a download covers that picture | They are for the photo that is downloaded, which the window names |
| `src/app/compare_controller.{hpp,cpp}` | C3 reads for its panes itself and didn't know of online photos | What the person puts into a pane is downloaded, one photo at a time. What a pane reads again by itself is offered |
| `ui/CompareView.qml` | | "Downloading…", and the button "Download" for an offered photo |
| `src/app/online_fetch.hpp` | The reasons ended with "press F5" | "then try again", because E4 and the panes have a button |
| `ui/CullingBar.qml`, next unreviewed | C2A opens it, as a step would | `preview(path, true)`: downloaded after the short rest |
| `ui/DeleteFlow.qml` | B1's kept notices; the look into a folder before it goes; the place above a download | All three |
| `ui/PhotoGrid.qml` | Marks, and "online only", in the name that is spoken and in the preview's state | Both |
| `ui/Main.qml`, `escapeContent()` and `onDismissed` of the grid and the tree; `ui/PhotoGrid.qml`, its key handler and the field for the filter | Esc ends the waiting for a folder (E4), or the download | The download first, wherever the keys are |
| `ui/Main.qml`, `cursorPhoto()`, `pickPreview()`, `schedulePreview()` | E4 opens nothing while a folder is waited for; a pick is a wish | The pick is remembered, and counts if the view stays here |
| `ui/Main.qml`, `progressBox`, `statusToast`, `cullingBar`, navigator | The culling bar, the download, a copy and notices each want the lower edge | From below: the progress of a copy, the culling bar, the download, notices. In a low window the bar goes while the download needs its place |
| `ui/Main.qml`, `stopDownload()`, `previewLoading` | While photos are compared, neither can be seen | They stand back there |
| `docs/contracts/COMPARE-PANES.md` | | A line for a photo that is only online |
| `tests/persisted_format_tests.cpp` | F6 noted that "nearest" isn't read; VIEW-07 reads it | It is checked like the other settings |

## New tests

`tests/batch26_join_tests.cpp` (`cmake/Batch26JoinTests.cmake`): one window of the shipped `Main.qml`, eleven functions, fifteen cases. Back, Forward, F5, "Try again", a pick while a folder is waited for and a compared photo each download; a new name starts none and ends none; Esc in the tree and a mark during a download; a ready decoder with `--opened`; a compared photo that was left out; marks while a photo is held back; closing unseen while marks are written. `nothingLiesOverTheDownload` in `tests/cloud_files_ui_tests.cpp` now looks at the culling bar too.

## Decisions taken

- **A photo in a comparison is downloaded when the person puts it there.** The alternative was to offer it each time. Choosing it for the comparison is as clear a wish as opening it.
- **Marks during a download go to the photo that is downloaded.** The one before it is covered, and the window names the new one.
- **An offered photo has "Try again" in the photo view and "Download" in a pane.** E4's button kept its one text, to stay out of its layout and its tests.
- **The list of shortcuts doesn't have `exact-pixels`.** Its test counts the rows; command search and Settings have it.
- **The protocol stays at 7.** `claude/honest` also has 7, with another field. The batch that joins it takes 8.

The ui-design-skills (application-interface-design, layout-spacing, component-geometry) were read only after the joined QML was written, and the places above were then checked against them. One change came of it: the notice of a left-out photo shrinks to 70% at most, so that its button stays at least 24 pixels high.

## Known and left

- When another program renames a photo while it is downloaded, the photo is offered under its new name. A rename in Glancelot goes on with the download.
- A sidecar that is only online is downloaded when a mark is written into it. Writing needs its content.
- `claude/marks-exit`, a later batch, also changes the patience of `SavingMarks.qml`. What it does there has to stay in the handler of the timer, because `mayCloseUnseen()` calls that handler in a window that shows nothing.

## Fixes after the review (`536ea72e..` this head)

For `docs/verification/BATCH-26-JOIN-REVIEW.md` on `claude/review-batch-26`. `lead/integrate-25` is merged in at `8a2e2973`, without a conflict.

| Finding | Now | Test in `batch26_join` |
|---|---|---|
| 1. A compared photo is downloaded again | Once its download has ended, whatever came of it, a photo isn't asked for any more. A later change on disk only offers it | `aDownloadThatEndedIsNoWishAnyMore`, with a damaged photo. The other case, a photo that is only online again right after its download, goes through the same line and has no test |
| 2. A double press on a drive that doesn't answer | The second press counts a second after the warning, and then also when the card is back | `closingUnseenWaitsForTheMarks`, rows "no answer, …" |
| 3. The other questions | The same second for a rename, a new folder, a paste that is being checked and everything that is still to be read | `closingUnseenCanBeReadFirst`, five rows, and the row "they fail" of the test above |

- **The second of finding 3 is asked for in `onClosing`** (`UnseenClosing.tooSoon()`), not at the two lines that the review names. `TransferFlow.mayClose()` runs before them. It lets the second press through by itself when its question "waiting" is open, and after a rename that failed.
- **It also covers "Some marks couldn't be saved"**, which is a message to be read like the others, and a message that comes by itself: the second begins when it is said.
- What closes the window by itself isn't held up: `asked` is taken back before `TransferFlow` closes it.
- `closingWhileFilesAreMoved` in `tests/render_reuse_tests.cpp` closed the window right after a message came. It now closes it until it is gone.
- All four cases of finding 2, a stuck drive each time: too soon without a picture, later without one, too soon with the card back, later with the card back. Without a loss (`askedUnseen` is 0) closing once more is enough, as before; `aDriveThatDoesntAnswerLetsTheWindowClose` in `culling_ui` has that.

### For 1.1

1. **One stuck download holds up the other panes** (note 6). Panes download one photo at a time, without a limit to how long.
2. For a moment after a download, a mark goes to the photo before it (note 4).
3. Esc in the tree's address field stops a download only at the second press (note 5).
4. Two rare cases in which a photo is offered instead of downloaded (note 7): another program renames it meanwhile, or `previewDebounce` ends when the picked photo is open already.
5. `aReadyDecoderTakesTheWord` doesn't show that the version is used (note 8).
6. Found with these fixes: while files are being copied or moved and nothing can be drawn, the first press stops, the second warns, and a third counts at once, so a held key can leave an unfinished copy. The same second belongs there.
7. Found with these fixes: a damaged photo that was on the drive when it was compared had no download. If its space is freed during the comparison, it is downloaded once without a press.

## Red runs and their causes

The first runs of the joined head (`536ea72e` on Linux, `ae5d83d2` on Windows) were red. `lead/integrate-25` is merged in at `e8fba10f`, as `606b830c`, without a conflict. The fixes are the commits after that merge.

| Red | Cause | Now |
|---|---|---|
| `cloud_files`, `cloud_files_ui`, `batch26_join` (`tryingAgainDownloads`, `aNewNameIsNoWish`): an offered photo was never found | **The app and the tests.** `isCurrentImage()` is false until a photo shows. They asked it of a photo that is open and doesn't show | `isOpenPhoto()` says which photo is open. `isCurrentImage()` means what it did |
| `cloud_files_ui`, everything that waited in the photo view | **The test.** `settled()` waited for the grid to place its cursor. The grid does that only while it is on screen, so that it scrolls to the right place when it comes | It asks only while the grid shows. Where the grid has just been opened, `gridSettled()` also asks that it shows |
| `batch26_join`, `nobodyMarksAPhotoThatIsHeldBack`: the key said nothing | **The app.** A command that is held back switched its shortcut off, so its key was silent. Its button said why | The key gives the button's answer, in the same place, once for each press |
| `cloud_files`, `cloud_files_ui` ran into their time limit | Each of these failures waited 30 seconds | 15 seconds, and 30 only where the sync program of the test takes part |
| `render_reuse`, `render_reuse_app`, on Windows only | **The run.** It was started over SSH, where Windows shows no window, so nothing is drawn in one | Tests that need a shown window skip there and say why. They ask for the session, not whether something was drawn, so an empty window on the desktop stays a failure |
| `culling_question_ui`, `theQuestionInALargeFolder`, on Linux only | **Open.** When the wait of 120 seconds ended, 3520 of 19900 rows were there. That is exactly nine portions of the .xmp files, so their reading was slow. What made it slow isn't known | The limit is as it was. The failure now says what was still being read, how the rows came, and how long the interface thread was held |

**What a person would have noticed.** In the Both view, with a photo that is only online:

- A click on the photo that is open already opened it again: its message blinked, and the download began only after the short rest that is meant for steps.
- When the grid put its cursor on the open photo, as in a folder that opens, the photo was opened a second time, and the reason why a download had failed was gone.
- Enter on a photo that was being downloaded began the download anew.

After the graphics card had stopped: a key for a mark, a copy, a rename or a delete did nothing and didn't say why.

`preview()` in `viewer_controller.cpp` and `activate()` in `ui/PhotoGrid.qml` were the two wrong places. The other callers, `openAlone()` in `ui/CompareFlow.qml` and `perf_replay.hpp`, ask for a photo that shows, and are right.

**Decisions**

- **A shared header has one more function**, `isOpenPhoto()` in `viewer_controller.hpp`. The alternative, a wider `isCurrentImage()`, would have changed its older callers.
- **Enter on a photo that failed reads it again**, as it did. Enter on one that is still being read opens it as before.
- **All commands that are held back answer, not only the marks.** In menus they stay grey. If another command that can run has the same key, it gets the key.
- **Skips instead of a list of tests to leave out.** In the evidence of a gate neither `render_reuse` nor `render_reuse_app` may have a skip with "No window can be shown in this session".

**Runs.** Nothing of these fixes has been compiled yet. Queued for this head:

| Run | What it has to show |
|---|---|
| `b26-reds`, plain | The red programs, what the fixes touch, and `diagnostics`: all green |
| `b26-reds`, faults | The wrong question back in both places, a shortcut that repeats, and the four faults of `fix-faults` below. Red: in `cloud_files` `anOfferedPhotoIsNotOpenedAgain`; in `cloud_files_ui` `aClickOnTheOfferedPhotoDownloadsIt` and `enterTakesTheOpenPhoto`; in `batch26_join` `nobodyMarksAPhotoThatIsHeldBack`, and what "Runs" names for `fix-faults` |
| `b26-reds`, join faults | The thirteen faults of the join, as in "Runs" |
| `b26-reds`, question | `culling_question_ui` alone, for its time without other programs beside it |

That the key was silent, and that the old `settled()` never ended, is shown by the red run of `536ea72e`.

**Never executed so far**, because a failure came before them: in `cloud_files` most rows of `aFailureSaysWhatHelps`, `aLateChangeKeepsTheReason`, `whatWasOpenedCountsAsHere` and the cases with a real sync program on Windows; in `cloud_files_ui` all that comes after the Both view is set up, `nothingLiesOverTheDownload` and the slideshow; in `batch26_join` the button's half of `nobodyMarksAPhotoThatIsHeldBack` and the ends of `tryingAgainDownloads` and `aNewNameIsNoWish`. A red there can be a new cause.

## Runs

This was the plan for the first runs; the section above says what is queued now. The full Linux suite, and a run with thirteen faults in the joined code. In that one each function of the new test has to fail, and so do `nothingLiesOverTheDownload` and `thePreferencesAreRead`. Two things have no fail-before run: `retryHelps` in `aFailureSaysWhatHelps`, and Esc in the grid while both a folder and a download are waited for, which has no test. Not known until then: everything here. Only Windows can show the files of a real sync program, the creation times in `file_operations.cpp`, and whether a freed file is another version (`aFreedFileIsAnotherVersion`, and its line "ALLOCATED"). What a real loss of the graphics card does stays with the physical runbook.

For the fixes two more are queued, `fix-plain` and `fix-faults`. Nothing of them has been compiled yet. In the plain run everything has to be green. With the faults only `batch26_join` runs, and red are `aDownloadThatEndedIsNoWishAnyMore`, all five of `closingUnseenCanBeReadFirst`, and of `closingUnseenWaitsForTheMarks` the rows "they fail" and the two with "no answer". All other functions stay green. The faults of a row show that the early press is refused. That a later press closes the window is checked in the plain run only.
