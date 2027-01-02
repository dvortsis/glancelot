# C2A handoff: rate, pick and label photos

Marks by key and pointer on the canvas and in the grid, keyboard advance, next unreviewed, and progress for the folder. C2B adds the session tag, the filters and the file actions on the filtered set; nothing here is built for them.

| | |
| --- | --- |
| Branch | `claude/c2a`, draft PR 134, stacked on `claude/c1b` (PR 131) |
| Exact base | `claude/c1b` at `a975192021264ee4a99c8c4a6308ca20db447ac2`, merged as `fd9e2125`, with `main` at `f4e12ffd` in it. Before that `fb6ebf7e`, merged as `1f99bb32`, and `9c1f896e` |
| To see only this part | `git diff a9751920 HEAD` |
| State | The code is complete. Five reviews have read it: `C2A-REVIEW.md` at `710584af`, `C2A-REVIEW-R2.md` at `903546d4`, `C2A-REVIEW-R3.md` at `296b6c05`, `C2A-REVIEW-R4.md` at `8fe25ffa` and `C2A-REVIEW-R5.md` at `1531198f` (in `docs/verification/`, on `claude/review-c2a`, `-r2`, `-r3`, `-r4` and `-r5`). What they asked for is in the sections named after them. `0a27fa2a` is built and its 16 programs pass on Linux. **Nothing after that has ever been built**, and the runs are in "Runs". Never built on Windows |

## After the first review

`git diff 710584af 9b571464` has all of it; two rows were replaced by what follows this table.

| Point | What changed |
| --- | --- |
| 1. The keys act in the folder tree | `scopeAllows()` in `ui/Main.qml`: the marks and "next unreviewed" need the canvas, the grid or the filmstrip. In the tree and the favorites their keys do nothing now; the tree has no search by typing of its own, so nothing else takes them there. The bar's buttons don't go through this |
| 2. `theNextUnreviewed` can't pass on Windows | `QFileInfo(path).fileName()`. No other place in the new tests cuts a path at a slash |
| 3. Of several lost marks only the last is named | New signal `told(id, text, about)`. The notice stays until it is closed, later ones join it through `DeleteFlow.joinNotice()`, and `toldSince(id)` gives the text for all of them: how many photos, each counted once, and up to three different reasons with a photo's name. Only the new one is spoken |
| "Another program saved…" | The same way: one notice each for "saved over" and "not checked", with up to five of the kept files' names and the number of the others |
| The wait for a large selection | Replaced since, see "Waiting without a limit, and portions" |
| The advice for contradicting marks | The sign in the bar is a button now: Tab reaches it, the text shows beside it then, and a press or a tap puts it where the notices are. The same for a label of another program. When the sign goes, the keyboard goes back to the photo |
| `onlySidecars` and the photo's own change | The sidecars are read, and if the photo on screen has changed as well, the usual way goes on |
| Only one of two writes finds room | Replaced since: a selection is taken as a whole or refused as a whole |
| 20,000 photos | `mark()`, `finished()` and `pendingChanged()` made the key of each path up to five times and the stem once more. Now once each, and the stem comes from the folder's list, which a worker makes. Two tests measure it, see "Large selections" |
| `ui/SettingsDialog.qml` | is in the table of files outside the grant |

## After the fifth review

`git diff 1531198f HEAD` has all of it.

**The point.** The service asked the header reader for a rating, and "none found" counted as "there are none", also where nobody had looked. So X and U on a CR3 with 4 stars inside left a 0 in the sidecar.

**Now** `MetaKeys` has `ratingKnown`. It is false by default, and true only if the XMP packet has a rating, or if every place that can hold one was read to its end: for a JPEG up to its frame, for a PNG up to its end, for a WebP the whole file, for a TIFF the main directory and its packet. It is false for a format that isn't searched, past the first 64 KiB, for a damaged file, and where something looks like a rating that can't be read: another prefix, 3.5, UTF-16, a second packet, compressed XMP, only a percentage. The state plays no part. Without it, the service does what it does for a file that can't be read: the rejection keeps -1, and U or P takes the rating out. Two things differ. X isn't refused, and nothing is told, because nothing is lost.

| Point | What changed |
| --- | --- |
| Blocking | as above; `whetherTheRatingIsKnown`, `whatNobodyLooksIntoIsNoZero`. The tests use a real TIFF block for a RAW file without a rating |
| 1. The other half's own sidecar can't be read | The stars aren't known then, and the look inside that half is left out |
| 2. 5 in the RAW file's own sidecar, X and U on the JPEG | The shared sidecar says "not known", and no rating at the end. So the two don't contradict each other, and the bar shows 5 without the sign: `starsInTheRawsOwnSidecarStayClear` |
| 3. X where the sidecar rejects without a rating | It is saved, also if the photo can't be read |
| 4. `nearLimit()` | A rating that stands between two long texts counts as removable |
| 5. A late look inside | See "Known limits" |
| 6. Progress after a rating was taken out | The photos are read again in the background, and not only the open one |
| 7. A pair in the notice | One photo |
| 8. `culling_large_ui` | Two entries in CTest, each with the program's own functions: `culling_large_ui` for the folder of 19,500 photos, `culling_pairs_ui` for the 2,000 pairs. Each step with the pairs may take 80 s. The times are printed also if it isn't done by then, with the number of files written. In the first run they took 9 and 97 s |
| 9. Point 3 of the fourth round | See "Known limits" |

**When PR 149 (RAW-DATES) and this branch meet** in `src/app/metadata_keys.cpp`: its `readRawDate()` makes CR3, RAF, ORF and RW2 `Ready`, and doesn't look for a rating. So `found.searched` must stay false there, as it does without another line. Both sides change `readTiff()` and `parseHeader()`. After the merge, `whetherTheRatingIsKnown` shows it, with its rows for CR3, RAF and ORF.

## After the fourth review

`git diff 8fe25ffa HEAD` has all of it. It includes C1B's files, which the lead granted for this branch only; `claude/c1b` stays as it is.

**The point.** Nobody presses stars with X, P or U, but these marks need some: a rejection keeps them, and its end brings them back. The controller added them at the key press from what it knew by then, and that wasn't always enough. A 0 could stand over real stars. The review names four ways.

**The rule now.** The controller sends only what was pressed. `WriteRun::prepare()` in `src/app/sidecar_service.cpp` finds the stars at the moment of writing, for both photos that the sidecar belongs to. The rules are in `docs/contracts/ASSET-GROUP.md`, "Stars that nobody asked for". The writes of the service run one after the other, so an earlier edit is in the sidecar by then.

| Way | Now | Test |
| --- | --- | --- |
| 1. The sidecar rejects and keeps stars, and hasn't been read at the key press | The sidecar's own number comes back | `aRejectionEndsBeforeItsSidecarWasRead` |
| 2. The stars went to the other half, before the folder was listed or read, or before another folder was opened | They are in the sidecar when the pick is written | `whatIsWrittenDoesntDependOnWhatWasRead`, the rows with 3 on the RAW |
| 3. The stars are inside the other half, and nobody has looked there yet | The service looks inside both | the same test, "P on the JPEG comes first"; `starsThatNobodyAskedFor` |
| 4. X is saved for one half, and only the other one has stars inside | The rejection keeps the stars of both | the same tests, the rows with X |

**What the person sees until the write is done.** The flag goes or comes at once. Stars show what is known: the photo's own, else the other half's. The result corrects them. The bar shows no stars and unknown stars alike, so nothing looks like a loss. In the grid a rejection that the tile has read itself goes at once too (`rejectionEnds` in `marksOf()`).

**A large selection of pairs.** The flags of all photos change with the key, before anything is written. The service writes in portions on its own thread, and a second key doesn't wait for the first one: what hasn't been handed over yet takes both edits together. The stars of each photo are corrected when its portion is done. `rejectedPairsGetTheirStarsBack` in `culling_large_ui` does this with 2,000 pairs (4,000 files, stars only inside the RAW files) and prints the time of each key, the longest wait of the window and the time until all is written.

**What the result brings.** `WriteResult::halves` has the marks of the other photo, as a read after the write would say them. So the controller reads nothing again after a write, and the handling of saved edits is gone. The window that waits to close knows at once that a loss is made up for, also for a pair.

**Also in this round**

- The RAW file's own `IMG.CR2.xmp` that isn't read yet: two photos show each other's marks only when the sidecars of both are known. A label key takes a label away only from a photo that has it (`aLabelIsOnlyTakenFromWhoHasIt`).
- Its own and the shared sidecar together: a mark for the RAW file goes into both, and a mark for the JPEG only into the shared one. The last key wins in each file. What the RAW file shows comes from its own one, as C1B decided.
- `findHalves()` ends when another folder is opened. `Sent::photos` is gone.

| Lines | 8fe25ffa | now |
| --- | --- | --- |
| `culling_controller.cpp` | 1406 | 1363 |
| `sidecar_service.cpp` | 1215 | 1304 |
| `sidecar_service.hpp` | 147 | 156 |
| `sidecar_protocol.hpp` | 112 | 116 |
| `sidecar_server.hpp` | 221 | 241 |
| `xmp_engine.cpp` | 1216 | 1225 |
| `metadata_keys.cpp` | 992 | 1007 |

**More than mechanical:** `prepare()`, `starsThere()`, `findTargets()` and `finish()` in the service; `resolve()` and `rewrite` in the worker (the protocol is version 4); `planOf()` and `stateOf()` in the engine; `effective()`, `otherHalf()`, `know()`, `finished()` and `mark()` in the controller.

**Decisions**

- Another program's rating of -1 doesn't say which stars it hides, so the photos are looked at then. The engine says so with the new field `ReadResult::starsUnknown`.
- **X when a file can't be read** (the lead's decision): it is saved, so that the JPEG files of a folder whose RAW files are only online can be culled. But "not known" never becomes 0. The rejection says so: `glancelot:RatingBeforeReject="-1"`. A kept 0 is written only if everything could be read and there are no stars.
- **U or P after that**, also on another program's -1: both halves are looked at again. Stars that are found are written, and 0 if everything could be read and there are none. If something still can't be read, `xmp:Rating` is taken out of the sidecar, with the other marks of the rejection. So no program finds a rejection any more, every other field stays, and what is inside the files shows again.
- **Only if a half that could be read is rejected inside**, a number is needed to end that, and it is 0. `PhotoResult::starsUnread` says so, and the person gets one line that stays until it is closed: "Your mark for … is saved without stars, because Glancelot can't read the stars in all of its files. If it had stars, set them again." Several photos join in one notice, and the two halves of a pair are one photo there.
- Why -1 and not simply no kept number: `RatingBeforeReject` also says that the rejection is ours. Without it, our rejection would look like another program's, and C1B's promise would break that it is over as soon as another program rates the photo (`xmpDM:pick="-1"` alone rejects). Our engine has read any value outside 0 to 5 as "ours, 0 stars" from the start, so an older build reads the new value as 0. No release has it.
- X on a RAW file and its JPEG together is saved if one of them can be read; it was refused before if either couldn't. Nothing that can be read is refused on account of the other. If none of the photos that were passed can be read, X is refused as before, with the same text, unless the sidecar rejects the photo already. That is C1B's decision 18, which now holds only for that case.
- After a rating was taken out, the controller no longer trusts what it knew about the inside of that photo and reads it again in the background, for what shows and for the progress (`know()`, `insideAgain`).
- Stars that the other half has in a sidecar of its own stay there.
- A 3 that fails on its own is told as lost, and a pick after it doesn't carry it. The pick says what was pressed.

## After the third review

*The edits that are kept after they are saved, and the stars that the controller adds to a pick or U, are replaced by the section above.*

`git diff 296b6c05 8fe25ffa` has all of it, and `git diff 4c7e80f3 8fe25ffa` what the same reviewer asked for after that.

**A RAW file and its JPEG.** Both have `IMG.xmp`, so what waits for one half will be in the other's sidecar too. `pendingEdit(photo)` in `src/app/culling_controller.cpp` is now the one place that says what a photo waits for: the edits of both halves, in the order of the keys. Everything asks it: what shows, the progress, the next photo without a mark, and whether a label is removed.

- **Stars** had the hole that the review names: 3 on the RAW file and P on the JPEG ended with 0, and 3 on the JPEG, 5 on the RAW file and P on the JPEG with 3. A rejection of the other half that still waits had it too, because it keeps that half's stars.
- **A rejection inside one half** counts for both now. P on the RAW file wrote a pick without stars, and the grid still showed the rejection of the JPEG. The pick or U brings stars then, whichever half it is pressed on.
- **Flags and labels** were written in the right order before, so the last key won in the file. But the other half showed its old mark until it was read again, so a label key there could add a label that was there already, or remove one that the person had just replaced. Now both halves show each key at once.
- Who belongs together is the grouping's decision (`groupListing()`), as in the service: one RAW file and one picture. With two RAW files, or a JPEG and a PNG, each has a sidecar of its own and nothing is shared. The same goes for a photo that has only a sidecar of its own.

| Point | What changed |
| --- | --- |
| Blocking 1: 3 and then P wrote 0 stars | On a photo whose only rejection is inside it, a pick or U brings a 0 only if no stars are there when it is written, so the stars of an earlier key stay. Nobody asked for the 0, so it isn't named when it fails and makes up for no lost stars. A 0 that somebody asked for does |
| Blocking 2: marks that fail behind Windows' sign-out screen | After a no, marks that fail hold the session up as well, with "Some ratings couldn't be saved" as the reason, until the person has closed the notice or has marked the photos again. A failure that was told before the question holds nothing up, and without a failure nothing changes. An app that closes lets go of it at once |
| A notice names a photo that needs nothing more | Saved stars, a pick or U make up for a lost rejection, because each ends one. After a write, the other half of a RAW and JPEG pair is made up for too, if all of its sidecars were written. With a sidecar of its own it stays in the notice. |
| The window stays open and doesn't say why | If the marks that failed while it waited are made up for, it closes. Otherwise the notice is there |
| `probe()` | lists the folder through `systemPath()`, as the helper does. Only Windows shows the difference, and no test does |
| Marks for other folders wait during that check | As it was: nothing is lost, and after 60 s the dialog says that the drive isn't answering |
| `culling_large_ui` | One folder of 19,500 photos for both tests instead of two with 39,000 files, and 300 marks instead of 600. Its own waits end before CTest's limit. 20,000 photos exactly are in `culling_controller`, which makes no files for them |
| `ENDSESSION_CRITICAL` | `theEndOfTheSessionIsPutOff` asks with it on Windows: the filter lets it through |

## After the second review

`git diff 903546d4 296b6c05` has all of it.

| Point | What changed |
| --- | --- |
| Blocking: the window is dead after a cancelled sign-out | No nested loop any more, see "Sign-out and shutdown" |
| 1. A slow, healthy drive counts as gone | Portions follow the speed: 20 photos first, then what fits into about ten seconds by the last one, between 10 and 200, at most twice as many as before. So up to three seconds a photo, something ends within a minute |
| 2. What ends the rest of a command | The helper that doesn't answer, a journal that can't record, and now a folder that can't be listed. When nothing of a portion could be read, a worker looks whether the folder can be listed (`probe()`), and only if not, the rest is taken back. Until then nothing more goes to the service. Such a portion doesn't count as progress |
| 3. The app renames, moves or deletes a photo while a mark for it waits | The controller isn't told, so the mark ends as "The photo isn't there any more". C2B takes it, with its file actions |
| 4. RAW and JPEG in two portions | Photos that share a stem stand together in a command, and a portion never ends between them. |
| 5. The journal | Corrected under "What it costs" |
| 6. The restart report | After each portion it reads the journal again (`app/main.cpp`, on a worker, and requests that come together are joined). To be measured together with PR 148 |
| 7. A measurement of portions that succeed | `culling_large_ui`, a program of its own: 300 of 19,500 photos are written while the grid shows them, and all are taken back without a journal. `culling_ui` has its old size back |
| 8. "Wasn't saved" stays after the photo was saved | Each lost mark is kept with what it set (stars, flag or label). A later mark of the same kind that is saved takes it off the notice, and the last one closes the notice |

## Sign-out and shutdown

`holdSessionEnd()` answers one question: may the session end? While marks are open the answer is no, at once. Nothing waits inside the answer, and a second sign-out is treated like the first. One thing is remembered after a no: marks that fail from then on are a reason of their own, see "After the third review".

**On Windows** the controller answers `WM_QUERYENDSESSION` itself, in a native event filter, before Qt sees it. Going through `commitDataRequest()` and `cancel()` isn't enough (Qt 6.8.3, `qwindowscontext.cpp` and `qwindowssessionmanager.cpp`): Qt blocks mouse and keys from the question until `WM_ENDSESSION` comes, and until then it answers every further question by itself with the last answer. With the filter, Qt never begins that. The reason "Saving your marks…" is set with the answer and taken back when the last mark is saved and no failure is left to be read.

What Microsoft documents, and what follows:

- After a no from a program with a visible window, Windows shows its full screen with the reason. The person waits, goes on anyway, or cancels.
- `ENDSESSION_CRITICAL` in the question means a forced shutdown, and a no doesn't count then. The filter leaves that to Qt: yes, then `aboutToQuit`, and the service writes for up to five seconds more.
- **Not documented:** how the question comes after "sign out anyway". If it is the forced one, it goes as above; if not, it gets a no like any other. Also not: whether Windows goes on by itself once the reason is gone, and whether or when a program hears that the person cancelled. So the app can't tell, and it **doesn't close itself** when the last mark is saved. At worst the person signs out once more. The user's runbook asks what Windows does (`docs/runbooks/windows-integration.md`, check 9).

**On Linux** (X11) the same answer goes through `QSessionManager::cancel()`, and a short notice says why the session didn't end, because no one else does. Qt's X11 plugin blocks input from the question until the session manager reports the cancelled shutdown; that is between the two and can't be changed here. Under Wayland Qt asks nothing.

**What can't be reached:** whoever goes on anyway, a forced shutdown and a power cut lose the marks that aren't written yet. No sidecar is left half-written, and the journal settles the write that was running at the next start. Windows' screen also appears when only one or two marks are open at that moment.

## Portions

`SidecarService` tells only that a whole write has finished, and its interface is frozen. So the controller gives it a large selection in portions. The first marks are safe early, and each portion that ends counts as progress.

- About three portions are with the service, so that it never waits for the next one; the others wait in the controller (`held`). They aren't handed over all at once because the service can't take a write back and joins only with its last one.
- All photos show the mark at once, and the count in the dialog has all of them. Nothing overtakes what waits, so the last mark on a photo wins.
- The same selection again, as when 4 follows 3, changes what still waits. Only what has gone already is written twice.
- Failures of several portions are one notice: the first after 250 ms, and while more is being written it changes at most every two seconds. "Another program saved…" goes the same way.
- A selection that finds no room (100,000 photos wait already) is refused as a whole, with the notice.
- "The drive is very slow or isn't answering" shows when nothing has finished for 60 s, for a single photo too.

**What it costs.** Each portion is an operation of its own in the journal. That keeps the last 1,000 writes of sidecars and counts them apart, so marks push out neither copies, moves and deletions nor anything that was interrupted. A mark for 20,000 photos takes 100 of them on a fast drive, where it took one before, and up to 2,000 on a very slow one; then its own first ones go. That is history for 1.1, not recovery. Each portion also lists the folder once. Neither has been measured.

## Where a mark gets its photo (for C3)

There is one place for each view, and each asks at the moment of the key press:

- **Canvas, filmstrip and the bar:** `CullingController::markShown()` in `src/app/culling_controller.cpp`. It asks `Viewer::shown`, the first hook that `ViewerController::Private` gives the controller in `src/app/viewer_controller.cpp`: the file whose picture is on the canvas, also while the next one loads, or the one that couldn't be opened; nothing while the canvas is empty and a photo loads. `viewer.culling.shown` shows the marks of the same file in the bar, so the two can't differ. **Compare should answer here**, with the file of the pane that is active, and call `follow()` when that changes. Nothing else then has to know of panes, but `current` and `next` beside it are what keyboard advance steps from: with panes, either they say what "next" means, or compare calls `markShown(id, false)`.
- **Grid:** `photoTargets()` in `ui/PhotoGrid.qml`: the selected photos, else the one under the cursor. `markPhotos()` passes them to `mark(id, paths)`.
- Whether a key is a mark at all is decided before that, in `scopeAllows()` and `pressKey()` in `ui/Main.qml`.
- For the other commands on files (delete, rename, copy), `actionTarget()` in `ui/Main.qml` stays the one rule. It isn't used for marks, because on the canvas it names the file that was asked for, which can still be loading.

## After the confirmation of the fifth review

`git diff 3b84c58d HEAD` has all of it.

| Point | What changed |
| --- | --- |
| The app quits while a drive hangs | The photo that is open, the tabs and the clean end of the session are saved before the service waits for the marks. Before, they came after that wait, which can take about 9 s. It is one connection in `viewer_controller.cpp`, made before the service makes its own; the one in `app/main.cpp` finds nothing left to do. The saving itself may take up to 1 s: `theWindowIsSavedBeforeTheMarks` |
| The second look couldn't be stopped | It ends with its folder. What wasn't read by then isn't taken for known |
| A pair counted as many | The open photo and its other half are read first, whatever else is read with them |
| GIF and BMP | They are in the lists of formats that aren't searched |
| `starsThatNobodyCouldTell` | Where P adds a namespace, the test takes out that declaration, the pick and `good`, and allows no other difference but the rating |

## Large selections

Measured by `twentyThousandPhotosAreMarkedQuickly` in `culling_controller` (the controller and the service alone) and by `culling_large_ui` (19,500 photos, a key press in the grid). Both print their times and fail only at several seconds. On Linux, at 3b84c58d, both pass. In ms, on the GUI thread:

| What | Key press | Longest wait until all is written or taken back |
| --- | --- | --- |
| A rating for 20,000 photos, the controller alone | 33 | 97, while all of them fail |
| A label for 20,000 photos, the controller alone | 23 | |
| A rating for 19,500 photos in the grid | 140, of which 50 to find the photos | 19 |
| A rating for 300 of 19,500 photos | 20 | 78; all written after 4.3 s |
| X for 2,000 pairs | 44 | 108; all written after 26 s |
| U for these pairs, then P at once | 128 and 47 | 26; all written after 71 s |

The flags change with the key in each case, and the second key doesn't wait for the first. Three values are a little over 100 ms. The 140 ms are for a whole folder of 19,500 photos, and the press in the test also does what is waiting at that moment. The largest single part that can be named is `photoTargets()` in `ui/PhotoGrid.qml`: it asks the model twice for each photo. One function in the model that returns the selected photos would save most of it, but that is the shared header `directory_entry_model.hpp`, so it is a question for the lead. Where the rest of the 128 ms goes wasn't measured. Since then the test takes 1,000 pairs, and waits as long as files are being written: with 2,000, U and P had used 70.5 of their 80 s.

## The merges of C1B and main

Resolved by hand in the first one (`1f99bb32`), both by keeping both sides:

- `src/app/command_registry.cpp`: the C2A block stays before the About command.
- `src/app/viewer_controller.cpp`, `reconcileObservation()`: `main` now notes here that the folder's order is in doubt. A change that is only about sidecars returns before that, because photos neither come nor go with it. The other order would list the folder for every mark that the watcher reports.

And in the second one (`fd9e2125`):

- `ui/Main.qml`, the `DeleteFlow` instance: this branch's `noticeBottom` and C1B's `onFlowClosed` are both there.
- `ui/DeleteFlow.qml`: the `noticeBottom` property stays beside C1B's `noticeFloor`. Width, height and position of the notice are C1B's. The lowest place for it (`lowest`) is now the higher one of C1B's and the top of the culling bar, so it is above the bar and above a running transfer.
- `tests/shortcuts_help_tests.cpp`: 54 rows, 53 here and `kept-files` from C1B.

Changed in the same commit without a conflict, because C1B's service changed: `Code::Unconfirmed` has landed, so this side's text for it is gone, and `WriteResult::note` shows as a notice that stays until it is closed (`keepNotice()`). The status note above the bar also gives way to a notice that stays.

`app/main.cpp` has nothing of this branch. Its one line for the sidecars, `QObject::connect(viewer.sidecarService(), &glancelot::SidecarService::finished, &restartReport, [&]{restartReport.refresh();});` with the include of `sidecar_service.hpp`, comes from C1B. Whoever merges B2's branches keeps it.

## What changed

- **`src/app/culling_controller.{hpp,cpp}`** (new), as `viewer.culling` in QML: which photo a mark goes to, what shows before the write is through, keyboard advance, the search for the next unreviewed photo, and progress. No file access on the GUI thread: sidecars are read by the service's reader, ratings inside photos by the readers of A2, both on worker threads.
- **`src/app/command_registry.cpp`**: the C2A block, and actual size on Ctrl+1.
- **`src/app/viewer_controller.{hpp,cpp}`**: the member, the forwarder, the connections, and one branch in the folder watcher (see "Outside the grant").
- **`ui/CullingBar.qml`** (new): the bar on the canvas and what the keys do there. **`ui/PhotoGrid.qml`**: the keys in the grid, the pick and label on the tile, stars and marks in the details view, progress in the header. **`ui/MarkGlyph.qml`, `ui/LabelMark.qml`, `ui/MarkChips.qml`** (new): the drawn marks.
- **`ui/SavingMarks.qml`** (new): closing the window waits while marks are being written (`viewer.culling.saving`). It closes by itself when they are saved, says for how many photos in a dialog after a second, and stays open when one couldn't be saved, with the notice about it. See "Closing while marks are being written".
- Settings, Browsing: "Next photo after a mark". The shortcut sheet has a category "Rating & Sorting".
- Runbooks and `docs/F040-PLAN.md` name Ctrl+1. The pseudo-locale has the new strings; they were added by hand and run through `pseudolocalize.py`, because `lupdate` isn't available on the PC.

## Root `CMakeLists.txt`

The lead granted exactly two places, in a commit of their own: the five QML files at the end of `qt_add_qml_module(glancelot …)`, and `include(cmake/CullingTests.cmake)` after the last of the other includes. So the branch builds by itself.

## Decisions taken

- **Keyboard advance is off by default.** Stars and a label are two keys for one photo, and 1 used to be actual size: a first press shouldn't also take the photo away. The bar and Settings turn it on.
- With advance on, a mark that adds something goes on; 0, U and taking a label away stay. A second key before the next picture shows corrects the mark of the photo that is still on the canvas, and doesn't skip one.
- A mark goes to the photo whose picture is on the canvas, or to one that couldn't be opened, so that a damaged photo can be rejected. While there is none, the key marks nothing and says so.
- The keys set a mark, and only labels toggle. In the bar, a click on what is set takes it away.
- In the grid, a rating key marks while the cursor is on a photo and no name is being typed. After any other first character, and on a folder or another file, digits and letters are typed as before and belong to the search until it ends (the lead's decision, and it was built that way). A name that begins with a rating key is found from a photo with Ctrl+F, the filter field; the shortcut sheet says so beside those keys.
- Several selected photos are marked together and the selection stays; advance moves the cursor only for a single photo.
- Reviewed means stars, a pick or a rejection, in the sidecar or inside the photo. Zero stars and a label alone don't count.
- Next unreviewed (N) follows the folder's order and the name filter and doesn't wrap. At the end it says how many are left before this photo.
- The headers of all photos are read for progress only once culling has begun in the folder: with the first mark or search here, or when a photo counts as reviewed from its sidecar or, for the one that is shown, from its own header. Until then the grid's header shows no progress.
- On the canvas, advance after the last photo follows "At the end of a folder", so it can go to the next folder. In the grid it stops.
- The details list shows the stars and marks too, or a key would seem to do nothing there. RATING-BADGE had left the badge out.
- A rating that is only inside the photo never overrules one that the grid has read. Marks and sidecars do.
- Beside the grid (combined view) the window's controls never hide, so there the bar comes with the pointer over the photo or a key.
- Where a tile is too small for the rating and the marks, the rating stays; the tile's accessible name still says all of them.
- With advance off, nothing on the canvas announces the keys: each button's tooltip names its key, and the shortcut sheet has its own category. No extra banner.
- A notice and the word of a key take the place of the status note above the bar, which comes back afterwards. A renderer error always stays.
- The bar's glyphs grow half as much as the text, so that 200 % still fits a window of 540 x 360.
- The list's rows are as high as their text needs, and its columns grow with the text. Both were cut at 200 %, and the badges stuck out.
- The reference window takes no marks: it has no place to show them, and the photo in the main window is another one.
- The wait at closing offers "Keep Glancelot open", with the focus on it, and "Close anyway", and says how many photos' marks aren't saved yet. It says "may be lost", because the app still writes for up to five seconds after the window has gone.
- Every way out goes through the window's own closing: its button, Alt+F4, and Quit with Ctrl+Q, which used to end the app from `ViewerController::trigger`. Closing the last tab leaves the window open, as before, so it is no way out.
- A sidecar that is there but can't be read, as while another program saves it, is asked for again after half a second, then at doubling distances for about a minute and a half. When it answers, the grid reads that row again. At most 2048 at once: more is a drive that has gone.
- Failures of quick marks are collected for a quarter of a second into one notice. It stays until it is closed, and later ones join it. Once it is closed, the count begins again.
- A saved binding of actual size to 1 is dropped once, if the file doesn't know `rate-1` yet: "Restore defaults" of older versions saved every default. Any other key that a user has set wins over the new commands.
- With the keyboard on a button, Space and Enter press that button, also when one of them is a command's key. Before, Space at a photo went to "Play or pause animation" and never reached the button. X, P, U, N and the digits still mark then: a button does nothing with them, and a person who has just tabbed to the top bar still looks at the photo. A button that was only clicked doesn't count, so a click in the bar takes no key from the photo. Behind a dialog, no key marks.
- A key that is still down marks nothing until it has been up. With Ctrl+1, or "!" as Shift+1, the finger on the 1 often leaves last. Windows then repeats the key as a plain 1, and Qt's Windows plugin reports that as a new press without the repeat mark, which would have given the photo a star, or with advance the next one. Ctrl+X before X is the same. The controller follows which physical keys are down, by scan code, or by key code where there is none, and `pressKey()` in `ui/Main.qml` asks it (`isLeftover()`) before a mark or "next unreviewed". Each change of the window with the keyboard forgets what is down, so that no key gets stuck. Other commands are as they were. PR 147 has the same idea for a key that holds the view, in `ImageCanvas::eventFilter()`. The two don't meet, so that one is left alone.

## For the reviewer: a mark that nobody meant

Please look at `keyEvent()`, `isLeftover()` and `eventFilter()` in `src/app/culling_controller.cpp` and at their one caller, `pressKey()` in `ui/Main.qml`. Every key that marks goes through it: on the canvas, in the grid, and from a window with a pane. The pointer and the menus don't. A mark by mistake is silent and goes into the sidecar. The tests are `aHeldKeyMarksNothingWithoutItsModifier` (a digit after Ctrl, a digit after Shift, the pick, a label, and a key without a scan code) and `aKeyDoesntStayDownWhenTheWindowChanges`. They send the press as Qt's Windows plugin does by its source. That Windows really sends it so wasn't seen on this branch.

## Closing while marks are being written

`viewer.culling.saving` is true while `SidecarService::writesPending` is, and until a failure has been told. One write takes about 79 ms, more with many kept copies, so a user who marks quickly and then closes has some waiting.

| Case | What happens |
| --- | --- |
| The main window closes (its button, Alt+F4, Quit) | It stays as it is for a second. Then a dialog, built like the one for files that are being moved, gives the number of photos left, and counts down. "Keep Glancelot open" has the focus. "Close anyway" says that the marks may be lost: the service still writes for five seconds and drops the rest. When all is saved, the window closes by itself |
| The reference window or a window with a pane closes | It doesn't wait: the main window is still there and the writes go on |
| A write fails | The window stays, with the notice about the photos. The next close goes through |
| The drive doesn't answer | Nothing has finished for 60 s, not even a portion of a large selection: the dialog says "The drive is very slow or isn't answering", and a second close goes through, as it does while files are being moved. It never closes by itself then, because that would lose marks without a word |
| Sign-out, restart or shutdown | The answer is no while marks are open, and Windows shows why. The window works as before, and closing it is as in the rows above. See "Sign-out and shutdown" |

The behaviour of Windows in the last row comes from its documentation and Qt's source, and was never seen running.

## Outside the grant

| File | Why |
| --- | --- |
| `src/app/viewer_controller.cpp`, `reconcileObservation` | every written sidecar made the watcher drop the decoded photos and list the folder again. If only `.xmp` files or our own temporary files differ, the controller reads those sidecars instead |
| `src/app/sidecar_service.{cpp,hpp}`, `src/worker/sidecar_protocol.hpp`, `src/worker/sidecar_server.hpp`, `tests/sidecar_write_tests.cpp`, `docs/contracts/ASSET-GROUP.md` | C1B's files, granted by the lead after the fourth review. `Options::beforeReadForTesting` lets a test hold the reads back |
| `src/app/xmp_engine.{cpp,hpp}`, `tests/xmp_engine_tests.cpp` | C1A's engine, granted by the lead for this branch: `ReadResult::starsUnknown`, `Edit::starsUnknown` and the kept value -1, see "After the fourth review" |
| `src/app/metadata_keys.{cpp,hpp}`, `tests/meta_roles_tests.cpp` | granted by the lead: `MetaKeys::ratingKnown`, see "After the fifth review" |
| `docs/contracts/META-ROLES.md` | the new field in the struct that it shows |
| `docs/DEP-DECISIONS.md`, `docs/handoff/C1A-HANDOFF.md` | one sentence each about the kept value -1, which they describe |
| `src/app/binding_validation.hpp` | the migration of the old key |
| `src/app/settings_policy.cpp`, `settings_file.cpp` | the new setting's type, and "Reset browsing" |
| `ui/SettingsDialog.qml` | the row "Next photo after a mark" (the brief names the settings page, not the file), and "Reset browsing" names it |
| `ui/ShortcutCheatSheet.qml` | the brief names the sheet; its categories are a list |
| `ui/Main.qml`, `ui/SavingMarks.qml` | besides the instance and the key: the reference window's own keys, the wait at closing (asked for by the lead), the controls don't hide while the bar is in use, a focused button keeps its keys (asked for by the lead), and the status note sits above the bar |
| `include/glancelot/viewer_controller.hpp` | the property |
| `tests/window_slot_tests.cpp`, `tests/folder_tree_tests.cpp` | they used X as a free key; now V |
| `tests/rating_badge_ui_tests.cpp` | the details list has the badge now; the controller reads headers and asks sidecars, see "Red tests" |
| `ui/ShortcutCheatSheet.qml` (note under "Rating & Sorting") | says how to find a name that begins with a rating key |
| `tests/shortcuts_help_tests.cpp`, `tests/perf_enum_ui_tests.cpp` | the sheet has 14 more rows; a test typed 2 on a photo to search for a name |
| `tests/meta_roles_tests.cpp` | three tests count header reads, and the controller reads the one of the photo that is shown |
| `docs/F040-PLAN.md` | names the old key |
| `ui/DeleteFlow.qml` | the notice ends above the culling bar instead of covering it; `restateNotice()` changes or closes a joined notice when a part of it no longer holds (second review, point 8) |
| `docs/runbooks/windows-integration.md`, `README.md` there | the sign-out as a check for the user (asked for by the lead) |
| `tests/culling_large_ui_tests.cpp`, `tests/culling_ui_support.hpp` | the measurements apart from `culling_ui`, and what both programs need |

## Fail-before changes

Each line is one change to the code of 841c011d, and what the test then said on Linux. Lines are those of the test file there. Patches A and B ran there. What is still open runs as one joined patch, in the last table.

Patch A, `culling_controller`: 17 rows fail, 11 pass.

| Test | Change | Output |
| --- | --- | --- |
| `quickKeysMarkThePhotoThatWasShown` | a second key steps again | 164: steps 3, expected 2 |
| `whatAdvances` | clearing keys advance | 185: steps 1, expected 0 |
| `theSettingIsKept` | the setting isn't saved | 199: the saved setting is FALSE |
| `aLabelTogglesForAll` | the label goes when only one photo has it | 214: label "", expected "green" |
| `aFailedMarkIsTakenBack` | a failure isn't reported | failed with an earlier version of this patch at ebc61dd9; left out since, because every other row then waits for its deadline |
| `manyFailuresAreOneNotice` | only the last failure is counted | 284: the notice names only a.jpg |
| `photosWithOneSidecarShareTheMark` | the other photo isn't asked for | 333: rating 4, expected 2 |
| `aSidecarChangedOutsideIsReadAgain` | it isn't read | 350: rating 0, expected 4 |
| `theNextUnreviewed` | a label counts as reviewed | 398: one photo found, expected two |
| `movingOnEndsTheSearch` | the search goes on | 432: a photo is found |
| `progress` | it is shown before culling begins | 444: progress is known |
| `aPickEndsARejectionInsideThePhoto` | zero stars aren't written with the pick | 471: no stars written, expected 0 |
| `aLabelLeavesTheStarsInsideThePhoto` | a label counts as stars | 315: rating 0, expected 4 |
| `contradictingSidecarsRejectNothing` | a doubt about the flag isn't looked at | 297: shown as rejected |
| `theDefaultKeysDontCollide` | actual size stays on 1 | 478: the default keys aren't usable together |
| `aSavedOldDefaultGivesTheKeyBack` | no migration | 493 and 492: `rate-1` has "", expected "1"; the bindings aren't valid |
| `aSidecarThatIsBeingSavedIsAskedForAgain` | the overlay doesn't report what it couldn't read | 373: 0 stale sidecars, expected 1 |

Patch B, on `culling_ui`:

| Test | Change | Output |
| --- | --- | --- |
| `twentyQuickKeys` | the mark goes to the photo that is loading | without looking, 165: a mark is on the wrong photo |
| `theGridShowsAMarkWithoutANewListing` | the watcher goes on after the sidecars | 185: 4 changes of rows, expected 0 |
| `theGridMarksItsSelection` | only the first photo is marked | 194: no pick on the second tile |
| `advanceInTheGridMovesTheCursor` | the cursor stays | 217: row 0, expected 1 |
| `typingANameStaysTyping` | the search text and the kind of file are ignored | 236: typed "", expected "h2" |
| `theNextUnreviewed` | the photo that was found isn't opened | 270: p1.png is shown, expected p3.png |
| `theBarWorksWithThePointer` | a click on the set star sets it again | 295: 3 stars, expected 0 |
| `theBarHidesWithTheOtherControls` | no feedback without the bar | 328: no feedback is visible |
| `theBarFits` | targets of 20 px | 357, all rows: a target is too small |
| `aMarkThatCantBeRecordedIsTakenBack` | the notice isn't shown | 373: the notice doesn't name p1.png |
| `theSettingIsInBrowsing` | the switch does nothing | 408: keyboard advance is still off |
| `theListShowsTheMarksInTheRow` | the row keeps its padding | 392: the badge sticks out of the row |

The joined patch, on `culling_controller`, `culling_ui` and `rating_badge_ui`. **Its output isn't there yet**, so none of these rows is shown to fail before the run is through:

| Test | Change |
| --- | --- |
| `aMarkShowsAtOnceAndIsWritten` | four stars show only once they are written |
| `aSavedMarkStaysWhenTheDriveReportsAnError` | the service's note isn't shown |
| `aDriveThatDoesntAnswerIsNoticed`, `theEndOfTheSessionIsPutOff`, `lostMarksAreToldBeforeTheSessionEnds` (all rows but the last), `nothingHoldsTheSessionUpOnceTheAppCloses` | only the first question gets a no |
| `starsThatNobodyAskedFor` and `whatIsWrittenDoesntDependOnWhatWasRead`, the rows with 4 inside the RAW and a key on the JPEG | the service doesn't look at the other half (ways 3 and 4) |
| `starsThatNobodyAskedFor`, both rows with another program's rejection | its -1 counts like one without stars |
| `whatCantBeReadIsNoZero`, `starsThatNobodyCouldTell`, `aRejectionWithoutKnownStars` | "not known" is written as 0, or the end of the rejection writes 0 instead of taking the rating out (two changes in the engine); the service takes everything for known; X is refused where nobody can tell |
| `theWindowIsSavedBeforeTheMarks` | the connection is left out |
| `whetherTheRatingIsKnown` | every rating counts as known |
| `whatNobodyLooksIntoIsNoZero` | the service takes everything for known; X is refused where nobody can tell |
| `starsInTheRawsOwnSidecarStayClear`, the row with 5 in the RAW's own | stars elsewhere don't count, so a 0 is written |
| `everyRejectionCanBeLifted`, "texts that would join where the rating is" | the rating doesn't count as removable |
| `starsThatCouldntBeReadAreTold`, the count | each half counts |
| `whatIsInsideShowsAgain` | what was known before stays after the rating was taken out |
| `aPickWaitsForTheStarsThatAreBeingSaved` | a pick doesn't wait for the other sidecar, and with the change above it then brings a 0 |
| `theOtherHalfComesWithTheResult`, `theLastKeyWinsForAPair`, `photosWithOneSidecarShareTheMark` | the other half's marks in the result aren't used |
| `aLabelIsOnlyTakenFromWhoHasIt` | two photos count as a pair before their sidecars are known |
| `aRejectionEndsBeforeItsSidecarWasRead` for U; `whatIsWrittenDoesntDependOnWhatWasRead`, the rows with 3 on the RAW; `aPickLeavesTheStarsBeforeIt`, "the stars fail on their own" | the controller adds the stars that it knows at the key press, as before (ways 1 and 2) |
| `aRejectionEndsBeforeItsSidecarWasRead` for P | the grid isn't told that a rejection ends |
| `whatMakesUpForALostMark`, the first five rows; `aZeroThatNobodyAskedForMakesUpForNothing` | a saved mark makes up for the other kinds instead of its own |
| `aWindowDoesntStayOpenForALossThatIsMadeUpFor` | the window takes "made up for" and "still lost" for each other |
| `portionsFollowTheSpeed`, both rows | the size never changes |
| `aPairIsNeverSplit` | a portion ends anywhere |
| `onlyAFolderThatIsGoneEndsTheRest`, both rows | the rest is taken back when the folder can be listed, instead of when it can't |
| `aLaterMarkMakesUpForALostOne`, `theNoticeGoesWhenTheMarkIsSaved` | a saved mark makes up for the other kinds instead of its own |
| `theFirstPortionsAreSafeEarly`, `aHelperThatGivesUpIsNoSign` | a portion that ends is no sign of progress |
| `aLaterMarkWinsOverPortions` | the same selection again is written as a whole again |
| `portionsThatCannotBeWrittenAreTakenBackTogether` | the other portions are tried |
| `aFullServiceIsAskedAgain` | a portion is taken back as soon as the service is full |
| `aKeyOnTheCanvasMarksThePhoto` | the bar ignores U |
| `aButtonKeepsItsKeys` | the shortcut takes the key |
| `aHeldKeyMarksNothingWithoutItsModifier`, all five rows | a key that is down already counts as a new press |
| `aKeyDoesntStayDownWhenTheWindowChanges` | what is down isn't forgotten |
| `aWordAboutTheDriveStays` | the note shows as a short one |
| `aRejectionShowsWithTwoSidecars` | a doubt about the stars hides the rejection too |
| `theReferenceWindowHasTheNewKey` | the main window gets the keys |
| `closingWaitsForTheMarks`, "it stays open after a failure" | the window closes after a failure too |
| `closingWaitsForTheMarks`, "Quit, and it closes by itself" | the command ends the app itself |
| `aDriveThatDoesntAnswerLetsTheWindowClose` | a second close waits as well |
| `closingTheReferenceWindowDoesntWait` | that window waits too |
| `closeAnywaySaysHowManyPhotos` | two photos count as 1 |
| the details list in `rating_badge_ui` | it has no badge |
| `theMarksStayWithThePhotos`, the rows for the tree and the favorites | the keys act there too |
| `theMarksStayWithThePhotos`, the rows for the address and the name filter | a text field doesn't keep its keys |
| `theFilmstripTakesTheMarksToo` | the keys do nothing there |
| `eachMarkThatWasTakenBackIsAccountedFor`, `laterFailuresJoinTheFirst` | the joined text is about the first failure only |
| `whatIsToldNamesReasonsAndFiles` | one file is named instead of five |
| `aSelectionThatFindsNoRoomIsRefusedAsAWhole` | there is always room |
| `theConflictSignWorksWithTheKeyboard` | the text shows under the pointer only |
| `aChangedPhotoIsNoticedBesideASidecar`, "the photo too" | the changed photo isn't looked at |

`culling_large_ui` has no such change: it measures, and its limits are far off on purpose. Three have none either, because only the opposite of a change above would make them fail: "it was told before" in `lostMarksAreToldBeforeTheSessionEnds`, "the other half has a sidecar of its own too" in `whatMakesUpForALostMark` (it would fail if one written sidecar were enough), and `photosWithASidecarEachShareNothing`.

## Runs

All on Linux, offscreen, with the software renderer, on the commit named. Up to 841c011d the lines for the root `CMakeLists.txt` were added as a patch.

| Commit | What | Result |
| --- | --- | --- |
| 94cf28f3 | the new programs | `culling_controller` and `command_routing` pass; `culling_ui` red in `theSettingIsInBrowsing` |
| 0b9f9b50 | the same, with an earlier version of C1B's changes | all pass but `theReferenceWindowHasTheNewKey` |
| 4860a81c | neighbours: file watching, recovery, folder tree, `sidecar_write`, `window_slots`, `late_baseline`, `meta_roles_ui` and the budget test `fs_watch_budget` | pass; red: `rating_badge_ui` (2 tests), `meta_roles` (2 tests) |
| 083b9af0 | the new programs and the user interface neighbours | `culling_controller`, `culling_ui`, `command_routing`, `translation_coverage_ui`, `monitor_output`, `layout_presets_ui`, `command_handlers_ui`, `reference_pin`, `b1_followup_ui`, `open_filter_ui`, `command_list_ui`, `dialog_frame_ui`, `failed_open_ui`, `folder_grid`, `input_ui`, `meta_roles` pass; red: one test each in `shortcuts_help`, `perf_enum_ui`, `rating_badge_ui` |
| ebc61dd9 | patch A | `whatAdvances`, `theSettingIsKept`, `aLabelTogglesForAll` and `aFailedMarkIsTakenBack` fail as wanted. `quickKeysMarkThePhotoThatWasShown` stayed green and was strengthened after that |
| e3e3f977 | the new programs and the three red neighbours, with their fixes | `culling_controller`, `culling_ui`, `shortcuts_help`, `translation_coverage_ui`, `rating_badge_ui`, `perf_enum_ui` pass |
| 841c011d | the merged code: the new programs, `sidecar_write`, `command_routing`, `folder_grid`, `meta_roles_ui`, `rating_badge_ui`, `shortcuts_help`, `translation_coverage_ui`, `perf_enum_ui`, `input_ui`, `step_without_listing` | 12 of 12 pass |
| 841c011d | patches A and B | see "Fail-before changes" |
| 0a27fa2a | the merged code: the 12 programs above with `restart_report_ui`, `lasting_notice_ui`, `asset_group_ui` and `command_handlers_ui`, which the merge touches. The branch builds by itself | 16 of 16 pass |
| 26a1ed9c | the same 16 programs, `culling_large_ui`, `culling_pairs_ui`, `meta_roles`, `xmp_engine` and `path_writes`: the first build since 0a27fa2a | 18 of 21 pass, among them `sidecar_write`, `culling_ui` (43 s), `culling_large_ui` (9 s) and `culling_pairs_ui` (97 s). Red: `culling_controller` (time limit), `xmp_engine` and `meta_roles`, all three because of the tests, see below |
| 3b84c58d | only tests have changed since 26a1ed9c: the three red programs and the two measurements, with their output | 5 of 5 pass: `culling_controller` (34 s, 81 tests), `xmp_engine`, `meta_roles`, `culling_large_ui` (9 s), `culling_pairs_ui` (100 s). None is skipped |
| the head | the full list again, with `recovery_controller` | queued, no result yet |
| the head | the joined patch, label `mut-joined` | queued, no result yet |
| the head | the pictures, label `shots`. It ends red by design | queued, no result yet |

Missing: the full offscreen suite, and everything on Windows.

## Red tests on the way, with their lesson

- `theSettingIsInBrowsing`: Settings gives its focus to the list of sections a moment after it opens, so the test's Space went there. Wait for a dialog's own first focus before giving it to something else.
- `theReferenceWindowHasTheNewKey` found a defect, an old one: the reference window belongs to the main window, so the main window's shortcuts got its keys first. F and 1 changed the main window's view, and now a rating key would have marked the photo there, not the one in the window with the keys. The reference window keeps its own keys, Escape included, and marks do nothing there. The test had passed before only because the test above had left Settings open, which switches the shortcuts off. A test for a second window has to check the first one too. The two rows of `closingWaitsForTheMarks` failed only because this test had left the reference window active; it now closes it after a failure too.

- `noTileReadsAFile` in `rating_badge_ui`: the photo that opened had stars inside, so the folder counted as partly reviewed and the controller read all 400 headers for the progress, while the test counted reads. The test now opens a photo without stars. The controller also looks at the open photo once more when it lists the folder, so the test waits for that first. A test that counts reads has to name everyone who may read.
- `everyLabelIsTheRegistrysOwn` in `shortcuts_help` counts the rows of the sheet (39, now 53), and `escapeFromTypeAheadReturnsToTheSameFile` in `perf_enum_ui` typed 2 on rows that count as photos. They are other files now. Looking for the changed keys in the tests' key presses wasn't enough: also look for counts of commands.
- `aTileShowsOnlyItsOwnPhotosRating` in `rating_badge_ui`: its photos exist only in the cache, and the controller's overlay made each rating wait for a question about a sidecar. The test takes the overlay away after creating the window. This also corrects what this handoff said before: only two of its tests set their own overlay.
- `theStatusSaysWhenTheOrderIsWhole` and `theWholeOrderKeepsALaterStatus` in `meta_roles`: the test lets two headers through its gate, and the controller took the first one for the photo that is shown. The order now needs one read less, and the test waits for the controller's read first.
- `theLastKeyWinsForAPair` in `culling_controller`: it waited for 4 stars wherever the RAW file's bytes didn't begin with "not", and the fifth review gave the RAW files without a rating real TIFF bytes. Seven rows waited 30 s each, and the program ran into its limit. A test compares its data with a named constant, not with how the bytes happen to begin; whoever changes shared test data looks for code that recognises it.
- `onlyAFolderThatIsGoneEndsTheRest`, "some sidecars can't be read": a new row, here in its first run. Its files had no rights at all, and the service sees first that such a file is write-protected. They can be written but not read now. To test one cause, take away only the right that it is about.
- `starsThatNobodyCouldTell`, "darktable's", in `xmp_engine`: also a first run. The file has no namespace for a pick, so P adds its declaration, which the comparison counts as a difference, as it should. The row now compares after U, and after P only where the declaration is there already.
- `theWindowIsSavedBeforeTheMarks` in `culling_ui`, in its first run (batch 22): key 5 did nothing. "Close anyway" closed the window and left its own dialog open, and the test shows that window again, so the dialog took the key. Nobody can meet this, because the app shows no window again after it was closed. The dialog now closes with its answer, and `closeAnywaySaysHowManyPhotos` looks for that. A test that closes a window checks that nothing stays open in it.
- `theWindowIsSavedBeforeTheMarks` once more (batch 24), at its next line, which it reached for the first time: the test looked for `p2.xmp`. A PNG doesn't own the plain name, so its sidecar is `p2.png.xmp`. Two other tests asked whether `p4.xmp` and `p1.xmp` were absent, which was always so. All three now compare the whole list of sidecars in the folder, and this one prints how long the app waited. Lesson: take a file's name from the rule that makes it, and where a file must be absent, compare the list of all files.
- `aKeyInAComparisonMarksTheSelectedPhoto`, "going on after a mark", in `culling_ui` (batch 24): one of the two parts of the marks bar was visible over the compared photos. The cause is open: the red run doesn't say which part it was. The test now looks after the first key too, and prints which part shows and why. Reading for it found a small defect, which is fixed: the note that says what a key did faded out over the photos when a comparison began within its 1.2 s, and came back if the comparison ended in that time (`aMarkFromBeforeIsntSaidInAComparison`). Whether the red run showed this note isn't known. Lesson: a check that joins two parts says which one failed.
- `stepsGoOnWhileANewOrderIsRead` in `meta_roles`: the cause of the two tests above once more. This one had passed by luck: it depended on who took the second read, the order or the culling bar. The bar now finds its photos in the cache, and only the order reads. After one such find, look at every test that uses the same gate, also those that pass.
- `quickKeysMarkThePhotoThatWasShown` stayed green without the check that it was meant for, because the stand-in for the viewer always stepped at once. It now also steps late, as the real one does.
- Patch B in one run: `theSettingIsInBrowsing` failed as wanted and left Settings open. Every later test then failed, or passed, because of that: a dialog takes the keys. The tests close Settings after a failure now (`cleanup()`), and the changes for the later tests are in the joined patch. A change that makes a test fail has to be looked at line by line: the right test can fail for the wrong reason.

## What C1B says, and what shows

- Each mark stands for itself: only the one that the photo's sidecars disagree about (`starsInDoubt`, `flagInDoubt`, `labelInDoubt`) isn't shown. A warning sign on the tile, in the list and in the bar says so, with words, until the user sets that mark again. A rejected photo shows as rejected whatever stars its sidecars hide.
- `PhotoResult::help` is shown instead of this side's text for the code when there is one. `WrittenNotChecked` has a text of its own.
- A label leaves the stars inside the photo as they are.

## Unverified

- Windows: nothing has been built there. It has to show that the code compiles with MSVC, the answer at log-off and what Windows does with it, the plain press after Ctrl or Shift goes up first, sidecars beside photos with long paths, the file watcher with sidecars, and the budgets of `folder_grid` and the file watching tests.
- The end of a session under a Linux desktop. The test calls what Qt's platform plugin calls.
- The wider effect of a controller in every `ViewerController`: it installs the process-wide rating overlay, reads the sidecars of each opened folder through the helper process, and has the new branch in the watcher. That reaches nearly every test with a viewer, so the hosted full suite has to be green, not only the neighbours.
- The look with real GPU rendering. The pictures come from the software renderer, with a stand-in for the photo.
- The tile of a photo that isn't open and hasn't been read yet, at the moment when U or P ends its rejection (`knownRating` in `ui/PhotoGrid.qml`): the controller's part is tested, the line in QML is only read.
- The cost of X, P and U on a large selection: where the sidecar says no stars, the service reads the headers of both halves, on its own thread. `culling_pairs_ui` measures it with 2,000 pairs. Its times are under "Large selections". A Windows machine and a slow drive haven't been measured.
- The rows of `whatCantBeReadIsNoZero` close a file by its permissions on Linux. An administrator reads it all the same, so they are skipped for one. Whether a file that is only online behaves like a closed one hasn't been tried with a real cloud drive; the service asks for its state before it opens it, as C1B does.
- Screen readers; a drive that is slow or disconnects; folders of tens of thousands of photos (nothing was measured).

## Known limits

- When another program saves a sidecar after a mark of ours, and the watcher doesn't report it, its marks show only when the folder is opened again (point 3 of the fourth review).
- A rejection whose stars weren't known, ended while nobody can tell them: the sidecar has no rating then, and the photo counts as not reviewed after U. For CR3, RAF, ORF, RW2, HEIC, AVIF, GIF and BMP that is always so, unless the person gives stars. The same goes for a PNG or WebP over 64 KiB, a JPEG whose frame comes behind 64 KiB, and a TIFF whose directory does, if no XMP rating was found before that.
- **Stars given in the camera may not show in 1.0:** some cameras keep them in their own part of the file, which Glancelot doesn't read yet, so such a photo looks as if it had no stars. (Decided by the lead: they count as none. "In-camera ratings of CR3, RAF, ORF and RW2" is on the list for 1.1. It is the one exception to "every place was read": counting each file with a maker note as not known would include nearly every photo from a camera.)
- If the JPEG is rejected inside and the RAW file has stars in its own sidecar, P on the JPEG needs a 0 in the shared one. The bar shows the sign for a contradiction at the RAW file then.
- A look inside a photo that began before U can answer after it, with another program's old rejection. The photo then shows as rejected until it is read again. The file is right.
- What another program saves later can stay hidden in the display until the next read (point 3 of the fourth review).
- A sidecar that another program deletes takes the watcher's normal way, with a new listing.
- A new `.xmp` file appears as a row of its own in the grid only at the next refresh.
- After a mark, the folder's time of change is newer than the known order, so the background listing of STEP-WITHOUT-LISTING runs once more, at the next step or the watcher's next report. Nobody waits for it: it takes at most half of the time, and nobody hears of it when the photos are the same. The grid isn't listed again.
- While a menu is open, the keys of the window still act on the photo, as all of them do there.
- Above 20,000 entries the folder watcher works differently, and a mark there still lists the folder again.

## Later improvement

A mark needs no listing of the folder at all: what the service wrote itself can't change the order. The one background listing after a mark (see the limits) could go by telling the order the folder's new time of change after an own write. The lead accepted it for now, because nobody waits for it.

## Next steps

1. Read the three runs of the head, fill in the output of the joined patch, and look at the pictures.
2. Lead: the full offscreen suite, and the first Windows build with the plan that the lead has: the programs above, two faults that only Windows shows (the watcher, and paths that differ in case), and real key presses and the question at log-off on the machine's desktop.
3. Mark the pull request ready, fresh review.

## Open questions for the lead

- Marking a whole folder of 19,500 photos holds the window for 140 ms. A function in the grid's model for the selected photos would take off most of 50 ms. Is that worth a change of the shared header now? I recommend leaving it for 1.1: it takes a selection of this size, and the next key doesn't wait.

Otherwise none. Keyboard advance stays off by default (the lead's decision).
