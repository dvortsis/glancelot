# E4 review, round 2: one rule for moves (F061, NAV-08)

- **Pull request:** #159, `claude/e4-recovery`
- **Reviewed:** `git diff 8db99fd4b98640c4a8cd4c4e7622992d1a437f60 991ede511fcbef8dd4bdb9762050464c81d9e48c` (last code `210f455d3d23368a8f19000ed1adab782be74099`), and as a whole `folder_history.cpp`, `folder_history_wiring.hpp`, `recovery_ux.*` and the moving parts of `viewer_controller.cpp`
- **How:** by reading only, by a new reviewer. Nothing was compiled or run.
- **Verdict: CHANGES REQUIRED**

The rule is right, and for a view that stands in a folder with a photo it holds: Back, Forward and a typed folder can wait, fail, be cancelled or be overtaken, and view, history, path bar, tree and grid agree afterwards. The first round's six points are fixed for that case. Four gaps are left. Three are about places the rule doesn't know: a tab that hasn't arrived yet, the slideshow, and the cursor of the Both view. The fourth is the click in the folder tree, which goes another way than the click that the tests use.

## Blocking

### 1. A tab or last folder that hasn't arrived is forgotten when a second move doesn't arrive either

`noteUserMove()` (`viewer_controller.cpp:357`) sets `settleAny` and ends the unavailable state as soon as the next move *begins*. If that move doesn't arrive, the tab's own state has to come back. `backToUnavailable()` (`:414`) does that only when nothing at all is on screen, and `step()` (`:382`) doesn't call it.

| | Before | Then | What happens |
| --- | --- | --- | --- |
| a | "photos is unavailable", with Retry | A click or Back that waits, then Next | `step()` ends the move, `blank()` stays true and nobody calls `backToUnavailable()`. The welcome appears, without Retry, and the status says "Folder boundary reached". With one tab there is no way back to Retry in this session. |
| b | A tab is switched to, and its photo is still asked for. The photo is gone, or its share is away. | Next, before the answer | The guard in `step()` covers only the folder route (`settleNavigation`), not `tabLook`. The question is dropped. `scan()` can't open the photo and gives back its `fallback` (`:2274`, `:2290`), which is the *previous* tab's folder. The step that waits is then taken there. This tab shows a photo of the other tab's folder, and `notePosition()` saves that as its place. |
| c | A tab without a photo waits for its folder, with the previous tab's photo still on screen | A click or Back, which then fails or is cancelled | `switchFailed` and `switchCancelled` need `!settleAny`, and `path` isn't empty. So the previous tab's photo is listed again and stays under the new tab's name, with no move open and no Retry. If Next overtakes the click, it goes on in the previous tab's folder, as in b. |

In c, when the tab's photo was found to be gone (`:441`), `path` is still that photo and its decode may have been stopped. After Esc only `scan()` runs, so "Opening NAME…" can stay.

A click or Back in the place of the Next in b, which then fails or is cancelled, ends nearly the same way: the tab shows the error of its photo, which is right, but `nav` is the previous tab's folder, so the next step goes there.

The common cause of b and of part of 4 is that `scan()` can hand back the list of another folder. A step should begin only when `nav` stands at the photo on screen, which is the check that `dropJobs()` (`:377`) already has.

b is new: on the base, the switch asked the drive first. c is on the base too, but the rule now promises otherwise.

Wanted: whether the tab has arrived is a state of its own. It ends when a move *arrives*, not when one begins. Every end without arrival shows the tab's state again (`showUnavailable()`, or its own route once more). Next and Previous do nothing while the tab hasn't arrived. For a photo that is being opened, that is until it has been read, its folder is listed, or the drive has answered.

### 2. The slideshow takes the person's Back away

`slideshowStep()` (`ui/Main.qml:804`) waits while `viewer.loading` or `viewer.navigating`. While Back asks whether its photo is there (`visit()`, `viewer_controller.cpp:395`), no folder job runs, so both are false. The next tick calls `viewer.next()`, and `step()` counts it as the person's newest move and drops the Back. `explicit-navigation` stops the slideshow only while one of its own steps runs.

A drive that has to spin up takes longer than one photo of the slideshow, so the press is lost without a word. On the base, Back was carried out at once, and the slideshow ended because the folder changed.

Wanted: the slideshow's step is a step of the app. It waits while a move is open, or the slideshow ends when the person begins one.

### 3. In the Both view, the cursor says "Loading…" for good

`ui/Main.qml:58` no longer covers the preview while a folder is asked for, so the grid can be used. But `cursorImage()` (`:189`) still gives nothing while `viewer.directoryPending`. That is the case for Back, for a folder opened from the grid or the address, and for a tab whose photo is asked for.

Example: Back to a drive that doesn't answer, then the arrow key from `a` to `b` in the grid. `previewState` is "loading", and the scrim says "Loading b…", over the picture of `a`. Nothing loads `b`. `previewItem` is `b`, so "Move current photo to the Recycle Bin" means `b` while `a` is what can be seen (it asks first, with the name). On the base the state was "loading-folder", and that command had no target.

After Esc, or when the folder fails, nobody calls `schedulePreview()`, so "Loading b…" stays until the cursor moves again.

Wanted: a cursor move by the person is a newer move and opens its photo. If it shall wait instead, the preview doesn't claim to load, and `schedulePreview()` runs when the move has ended. `enterFolder()` also calls `cursorMoved()` right after its own request, and that one must not overtake it.

### 4. The click in the folder tree and in the favourites isn't the click that was fixed

They call `openFolder()`, which goes through `searchFolder()` (`viewer_controller.cpp:2329`). Only `navigateDirectory()` was given the new ends, and the rows "a click" of `aMoveThatWaitsLeavesEverythingAsItWas` test only that one.

- **The place is wrong after a failure.** `searchFolder()` copies `nav` and stops the listing that runs. If a photo has just been opened from another folder and that folder isn't listed yet, the copy is still of the folder before. When the click finds nothing, `directoryFailed` is false, so the line that lists the photo's folder again (`:2148`) doesn't run, and `navigationReady` becomes true. Photo, path bar, grid and history stand in the new folder; tree, filmstrip and count stand in the old one, and Next goes on there, until a photo is opened again or the watcher reports a change. A large folder is enough, no slow drive is needed. The base has this too. `dropJobs()` (`:377`) has the right condition; use it for every move that ends without a destination.
- **The message is the old one.** A folder that can't be reached says "That folder cannot be read (missing or no access).", without its name. The handoff promises "Glancelot can't reach NAME" and "isn't allowed to read NAME" for this state. Use the same function for both.

### Tests that are missing

Rows that fail before the fix: a tab as the move that waits (photo gone with Next; folder only with a click that fails, is cancelled or is overtaken); an unavailable tab, a click that waits, and Next; `openFolder()` beside `navigateDirectory()`, and once while the photo's folder isn't listed yet; Back during a slideshow; the cursor in the Both view during Back, and after Esc.

## The table

Rows: the move that waits. Columns: what comes after it. "ok": only the newest counts, and the five places agree. A number is the finding above, a letter a note below.

| Waits | Tree click | Typed folder, grid folder | Back, Forward | Tab | Photo (link, drop, file) | Next, Previous | The app itself |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Tree click | ok | ok | ok (B) | ok | ok | ok | ok |
| Typed folder, grid folder | ok | ok | ok (B) | ok | ok | ok | ok |
| Back, Forward | ok | ok | ok (C) | ok | ok | ok | 2, 3, D |
| Tab, its photo is asked for | 1b | 1b | 1b, A | ok | ok | 1b | ok |
| Tab or last folder, its folder is asked for | 1c | 1c | 1c | ok | ok | does nothing, and says why | ok |
| Any, from an unavailable place | ok | ok | ok | ok | ok | 1a | ok |
| Next, Previous | ok | ok | ok | ok | ok | queued | ok |
| A photo's folder is being listed | 4 | ok | ok | ok | ok | queued | ok |

| Waits | Arrives | Fails | Cancelled | Never answers |
| --- | --- | --- | --- | --- |
| Tree click | ok | 4 | ok | waits and says so; each other move works |
| Typed folder, grid folder | ok | ok | ok | as above; 3 in the Both view |
| Back, Forward | ok | ok (C) | ok (E) | as above; 2 and 3 |
| Tab, its photo | ok | ok | no Esc (A) | the decoder's time limit ends it with an error |
| Tab or last folder, its folder | ok | ok | ok | waits and says so |

**Three in a row.** Going through them gave no cell that two don't have: each `begin()` clears the questions and the job of the one before, and the run number drops late jobs. With 1, the third move starts from the wrong place that the second one left. The limit of passed jobs is note F.

**Nothing stays open for good by a lost flag.** `generation` goes up in four places, and each of them asks for a new job or clears the tab state. A job of the app that takes the place of the move's job is followed by that job again, and the tab route by `retryTarget()`. A move stays open only as long as its drive doesn't answer.

**Delete, Rename and marks.** In the photo view they act on the file that the view names, and a step after a delete leaves the waiting move alone. The Both view is finding 3.

## The other questions

- **Speed.** A tab opens its photo at once, as before. Back to a warm folder costs the start of two short threads instead of two questions on the GUI thread. A held Next adds a few comparisons of text for each photo and, at the end of a folder, one or two questions on the worker. Nothing new shows before 600 ms, and no flicker was found in the photo view. From an unavailable tab or the welcome, a click clears the message at once, and the canvas is empty for up to 600 ms. That is fine.
- **600 and 800 ms.** Reasonable. Back reaches 800 ms only when the drive hasn't answered the history's question, and the press could start the clock (see "Simpler").
- **Next and Previous while a tab's or the start's folder is asked for.** It lasts as long as the drive is silent, and after 600 ms the person sees why: over the photo, in the empty state or in the status bar, with Esc. In the grid with hidden bars nothing says it. Before the recovery file has been read at the start, they do nothing either; that is local and short.
- **`skipStep()` on its own thread.** Sound. The job owns copies, and the answer counts only for the newest place. `skipPlace` keeps the list, so an address can't be reused. It is kept after the error is gone, though; clear it with `failure`.
- **Esc.** One press does one thing. While a folder waits for more than 600 ms, Esc cancels that first and does its old work with the next press; otherwise nothing changed. In the grid with a filter or a search, Esc clears that first, although the message says that it cancels.
- **Closing while a move waits.** The last place that was noted is saved, or the tab's stored place. Right, except after 1b and the Next of 1c, where the wrong place has been noted.
- **Compile, QML and MOC.** No error found for GCC or MSVC. Looked at in particular: the aggregates with default values, `optional` with `nullopt` in a conditional, static calls from the worker lambdas, captures of members, the static `READ` function, the order of private members, and the programs that compile `folder_history.cpp` without the viewer.

## Not blocking

- **A. Back while a tab's photo is asked for on a silent drive.** View, path bar and grid are in the tab's folder, and the history isn't until the answer. Back then goes one folder too far. Esc can't cancel that question, because `waitingFolder` is empty.
- **B. Back has no number for up to 200 ms.** An older click can still arrive in that time; the press then counts from there. Esc doesn't reach it.
- **C. Two presses of Back, and the first folder fails while the second is being asked for.** `ended()` drops both. The second one is newer and should still count.
- **D. The shown photo is deleted or renamed by the app while Back waits.** `arrived()` returns early, so the history keeps the old photo for that folder, and Forward opens the folder's first photo.
- **E. Esc in an empty folder while Back waits.** No job runs and `ended` isn't emitted, so news from the watcher that was held back waits for the next event.
- **F. After three passed jobs that hang**, a local folder waits too. Next is then queued without a message, because a step is no open move. Four clicks on the same silent share are enough. A second request for the same folder doesn't need another thread.
- **G. `look()` takes an error for "gone".** If a share answers with an error and is back when its folder is listed, the first photo opens, and the remembered one is lost.
- **H. An older cursor move can overtake a click.** The preview's 120 ms in the Both view aren't stopped by a tree click, or by Back before its request. The base has the first part.
- **I. The Forward button is disabled while it could take a Back back.** Only the key works then.
- **J.** `visitLook` is written and never read.

## Simpler

The rule is one sentence; the code keeps its state in about ten places (`m_move`, `m_moving`, `tabLook`, `visitLook`, `moveNavigation`, `settleNavigation`, `restoreNavigation`, `directoryPending`, `settleAny`, `state->own`, `Request::sent`). As advice, not a condition:

1. `RecoveryUx` holds one record, the newest move: number, kind, folder, photo, phase (asks, lists, opens) and its job.
2. It gets its number at the press, Back and Forward included. The history only says where they lead.
3. `directoryPending`, `waitingFolder` and "who may step" are read from it, and aren't set anywhere else.
4. One function ends it, with arrived, failed, cancelled or overtaken. That one updates the history, lists the photo's folder again if `nav` isn't there, and shows an unarrived tab's state again.
5. Steps of the app (slideshow, preview timer, recovery) ask it first and take no number while it is open.

## Unverified

Compilation, all tests and the fault rows on both systems; a real share, a sleeping disk and an unplugged drive; a screen reader.
