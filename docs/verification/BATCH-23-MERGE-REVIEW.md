# Batch 23: review of how it was joined

**Third round, `7f5e8913988728ff2ead93c5e6fcbdfd1417b44f`, and the merge after it, `6358fbceaea27a2b43214325b6235a13099c373a`: APPROVED on one condition.** The run that proves the tests of `fa266d4a` with faults put in was still waiting; its 14 rows must be red and its 4 controls green. See "Third round" at the end.

**Second round, head `700873c224149f370e8d6dd2e76cf45b998df156`: APPROVED, by reading.** B1 is solved, and nothing else blocks; see "Second round" at the end. Its compile log was still empty then.

First round, head `224d4bab`: **CHANGES REQUIRED**, one blocking point (B1). Its compile log was empty too, so nothing here rests on a build or a test run.

- Pull request 179, `lead/integrate-23`, head `224d4bab18e37cafa7807061b1010f760c694f20`, on `lead/integrate-22` at `c3bdd46561239cde39f3cb77c1a8f46fb5fb8288`.
- Packets: PR 158 (D2, `bb004a7e`), PR 159 (E4, `3d1db2c4`), PR 160 and 161 (META-01-FULL, `c8ae2b15` and `224d4bab`). Each has its own review. This one covers the join and its own commits: `d9f647c8`, `03ef324b`, `9c16e1b6`, `33e334ee`, `7d463abb`.
- Reviewer: fresh, wrote and reviewed none of it. Method: reading only. All line numbers in the first round are those of the head above.

## Blocking

### B1. "Next unreviewed" searches the folder of the previous tab while a tab is still on its way (C2A with E4)

Places: `src/app/culling_controller.cpp:1328-1341` and `:1108`, `src/app/viewer_controller.cpp:416-421`, `ui/CullingBar.qml:47` and `:66`.

`findUnreviewed()` always searches the list that the viewer holds. Until the new folder has been listed, that is the list of the folder before. `goOnFromHere()` knows `away()`, but it only leaves out the overtaking then. It still gives back a number, and the search runs.

What the person sees:

1. **A tab with a photo.** They switch to it and press N before its folder is listed. The photo on the canvas isn't in the old list, so the search starts at the beginning (`start = -1`). The first unreviewed photo of the *previous* tab's folder opens in this tab. If there is none, the message says "Every photo here has been reviewed.", which is about the other folder.
2. **A tab that remembers only a folder, on a slow drive.** The previous tab's photo is still on screen. N opens the next unreviewed photo of the previous tab's folder.

In both cases that `open()` counts as the person's own move. The tab becomes `Taken`, its stored folder and photo are overwritten with the wrong ones, and so is what is saved for the next start.

A related, smaller effect: in a tab that is unavailable, N says "There are no photos in this folder." about a folder that can't be reached.

Where it comes from: the search of the wrong list is already in batch 22, where the tab loses its place in the same way. It is blocking here because this batch brings E4's rule that a tab that hasn't arrived keeps its place, and because `9c16e1b6` makes N "a step like any other". `step()` (`viewer_controller.cpp:405-414`) does nothing in case 2 and remembers the press in case 1.

Smallest fix: with `opens`, `findUnreviewed()` returns before it searches, either silently or with a short notice, when one of these is true. Both are needed.

- `away()`. In case 2 the photo on screen and the list belong together, so comparing folders doesn't notice anything.
- `from` isn't empty, and the key of its folder differs from the key of the listed folder. Once the drive has confirmed the photo of case 1, the tab is `Own` and no longer `away()`, but the old list stays until the scan is done. This also covers a photo from another folder that was opened in the same tab.

Returning 0 from `goesOn` doesn't help: that only turns off the check for a newer move. Letting the search wait isn't the small fix either, because `leaveFolder()` ends it when the new list arrives.

Tests: two tabs with unreviewed photos in the first folder. One row with a folder-only tab on a held drive, one with a photo tab whose drive has answered but whose folder isn't listed yet. N opens nothing from the first folder, and `tabs()` keeps the place. `theNextUnreviewedPhotoOvertakesAFolder` uses one settled tab, so it doesn't reach this.

## Notes, not blocking

1. **The keys can stay on a hidden marks button** (`ui/CullingBar.qml:76-95`, `ui/Main.qml:1406-1407`). Worth doing in the same round, because `7d463abb` adds a reason for the bar to go. In a low window with large text: Tab to a mark or to "Next unreviewed", press Enter, and the photo that follows fails to open. The bar hides and its button keeps the focus, so no focus ring is visible, and Enter still presses it. `SignButton` has the line that is missing here: `onVisibleChanged: if (!visible && activeFocus) bar.host.focusContent()`.
2. **A folder from Explorer during the start** (`src/app/open_requests.cpp`, the `began` handler). If the restore of the last folder begins after the request and before the drive answers, the request counts as overtaken. The window then says that the person went somewhere else meanwhile, which they didn't. It needs a second request within a short time and a slow drive. The `LastFolder` move could be left out there like the slideshow's.
3. **"Only hidden photos" depends on the status text** (`ui/Main.qml:1474`, `:1527`). Any later status, such as a changed sort order, makes the view say that there are no photos in the folder.
4. **The short answer to a mark can lie over the recovery buttons** (`ui/CullingBar.qml:252-280`). When these buttons hide the bar at 540x360 with 200 % text, "Rejected" shows for 1.2 s in the bar's place.
5. **A settings row that only changes its height** calls `revealNews()` also without a message or a question, for example when the window is resized while its recorder has the keys. The page may scroll a little.
6. **For the record:** the step after a mark also overtakes a folder that is waited for, as Next does.

## What was checked and is fine

- **Conflict resolutions.** `viewer_context.hpp` keeps both sides. In `viewer_controller.cpp`, the folder jobs run on `stepPool`, `roomForNavigation()` sets the size of that pool, the started flag and the test gate are both in the job, and A7A's texts are in `listFolder()` and `searchFolder()`, as E4's handoff asks. The rules of the message at the bottom agree with each other and contain no binding loop. `metadata_parser.cpp` is identical to the reviewed packet head, which holds the raw dates of PR 149.
- **Translations.** Valid, no duplicates, nothing empty or unfinished, every string of the code is there, nothing of batch 22 is lost.
- **Protocol 5.** Every user takes the number from `kDecodeProtocolVersion`.
- **Moves.** Every way to move takes one number and ends in `RecoveryUx::end()`, which does nothing the second time. Gone through: step, step after a mark, search, files from outside, hidden-items switch, a removed or renamed photo, tabs and the last folder at the start, slideshow. Apart from B1, no way was found to end twice, to wait for ever, or to change the history before arrival. The hung-job limits only pass over jobs and begin no move.
- **Settings keys** all have a type. No key or signal with two handlers was found. Tests that hold a folder job raise the limit for hung jobs, and none waits for a text that is gone.
- **Speed.** No new work per step. `asset_group.cpp` is unchanged, and the worker only gains a header without services or trace, so `theDecoderStaysSmall` should hold.
- **Compile errors by eye,** Windows-only lines included: none found.

## Unverified

- Everything that needs a build or a run, on Linux and on Windows: compiling, all tests, `theDecoderStaysSmall`, `generate.py --check`.
- B1 and the notes come from reading and weren't reproduced.
- Pictures at 540x360 with 200 % text, a real screen reader, and real slow or disconnected drives.

## Second round

Read: `git diff 224d4bab18e37cafa7807061b1010f760c694f20 700873c224149f370e8d6dd2e76cf45b998df156` (5 commits), and the code that it calls. Line numbers are those of `700873c2`.

### B1 is solved (`38e1787e`)

`findUnreviewed()` asks `searchWaits()` before anything else. It refuses while the tab is `away()` or while the photo's folder isn't the listed one, and then neither begins a move nor changes the tab.

**Can it still search a wrong list?** From the canvas, no case was found. The refusal also covers the time after the drive has confirmed a tab's photo and before its folder is listed. From the grid it can for a moment, but nothing opens and no place is lost; see note 3.

**Can N stay blocked for good?**

| Case | Result |
| --- | --- |
| subst drive, UNC path, other upper and lower case | No. The listing keeps the spelling that the photo was opened with, and both sides are compared by the same key. |
| A folder name that ends in a dot or a space (Windows) | No, as long as the photo is the listed one. That is what the extra condition is for. |
| A tab with only a folder, or an empty folder | No. Without a photo only `away()` counts, and every end of the move settles the tab or makes it unavailable. |
| An unavailable tab | It says so, and Retry is there. |
| A photo that is deleted in the listed folder | No. |
| A photo whose folder can't be listed: it was gone before the listing, or the folder is reached through a junction or symbolic link | **Yes**, until the person goes somewhere else. Refusing is right, because there is no list to search. Only the text isn't; see note 1. |

**Does N start a failed listing exactly once?** Yes, once for each press. `listAgain()` does nothing while the newest job runs or waits. `scan()` makes its job the newest one at once, so a second press finds it. While the tab is `away()`, nothing is started.

### The other commits

- **`0f85a1b5`** (first round's note 1): right. `SignButton` inherits the handler, so it runs once there. It acts only if the button still has the keys, so it takes them from nobody.
- **`3b4cf68f`, `700873c2`** (note 2): right. Only the move directly after the request is left out. A move that the person makes after the request still counts. Retry on that folder is a `Tab` move and counts as well.
- **`e34ccc40`** (note 3): right. The fact comes from the same listing as the text, and `tellRecovery()` is the first listener of `stateChanged`. The message at the bottom still steps back for the two texts that the canvas says, and shows any other.
- **Note 4** stays open on purpose. Agreed: the short answer would be the only one.
- **Tests:** by reading, the new ones would fail without their fixes. The two rows for B1 hold the listing itself, so they reach the time after the drive has answered.
- **Compile errors by eye:** none found.

### Notes, not blocking

1. **"Opening folder …" when it can't be opened** (`src/app/viewer_controller.cpp:424-431`). A photo in a folder behind a junction shows, but that folder is never listed. Every N tries again and says that the folder is being opened, and nobody hears that it failed. A later change could say on the second press that the photo's folder can't be listed.
2. **N doesn't overtake a folder in this state, and names the wrong one** (same place, line 429). A photo from folder B is open but B isn't listed yet, and the person goes on to C, which is slow. That stops the listing of B. N then says "Opening folder B…", while the window still goes to C. Next would overtake C. Smallest fix: `if(canvas)goOnFromHere();` before `listAgain();`. It does nothing while `away()` or without an open move, and the listing still starts only once.
3. **In the grid, N can still give a wrong message for a moment** (same place, line 426: `canvas&&`). The grid shows the folder of the photo on the canvas (`src/app/file_grid_wiring.hpp:24`), also while the controller still holds the list of the folder before. N there searches that old list. The grid doesn't have the photo that is found, so it says "The next unreviewed photo is hidden here: …" with a name from the other folder, or "Every photo here has been reviewed." Smallest fix: leave out `canvas&&`, because the same comparison fits the grid.

### Unverified

- Compiling and every test at `700873c2`, on Linux and on Windows, and that the new tests fail without the fixes.
- Real junctions, network shares and slow drives.

## Third round

Read: `git diff 700873c2 fa266d4a` and `git diff 89db4325 7f5e8913`, which are the commits `fa266d4a`, `2b38f140` and `7f5e8913`. The merge `6358fbce` was only checked for what it does to this batch.

### The changes

- **`fa266d4a`** (notes 2 and 3 of the second round): right. From the canvas, N now overtakes a folder that is asked for, and the message names the folder that the window goes to. In the grid it no longer searches the old list, and there it overtakes nothing. `goOnFromHere()` starts the listing and the `listAgain()` after it finds that job, so it still starts only once. A tab on its way is left as it is.
- **`2b38f140`, `ui/Main.qml`:** right. The reviews had missed this one: with a lost folder the file count is 0, so "Open a photo" and its background covered the photo that is still shown. Every way to a view that needs the message clears `imageReady`: an empty folder, an unavailable tab, a photo that fails. So the message can't be missing where it is due. The message at the bottom still steps back for what the canvas says.
- **`2b38f140`, tests:** right. `isCurrentImage()` is true only for a photo that is shown, so the two tests could not pass. The path says the same about a photo that failed, and the other conditions stay.
- **`7f5e8913`, the lines of the details:** right. A line gives its Tab stop up when the keyboard has left it. It is the pattern of `RestartReport.qml`, and there is one stop again.
- **`7f5e8913`, the two view buttons:** right. The height follows the text, never goes below the control height, and is unchanged at 100 %.
- **The merge `6358fbce`:** it changes nothing of this batch. No conflict was resolved, and its added and removed lines in code, tests, QML and documents are the same as those of batch 22's own fixes. In the translations it adds two messages. Batch 22's fixes have their own review.

### The runs

| Run | Result |
| --- | --- |
| Linux, `fa266d4a`, whole suite | `theNextUnreviewedPhotoNeedsItsFolder` passes in both rows, as do the tests of the second round. `recovery_ux` and `metadata_inspector_ui` were red, and the two commits after it are the answer. |
| Linux, `7f5e8913` | `recovery_ux` and `metadata_inspector_ui` pass. |
| The same, with faults put in | All three are red in the right place: the welcome message over the photo (line 982), and the two tests of "Try again" (lines 414 and 428), which can now fail for their own reason. |
| Linux, `b1f6f74c` (batches 21 to 24 together), without the speed tests | 137 of 142 pass, among them `recovery_ux`, `recovery_moves`, `metadata_inspector_ui`, `failed_open_ui`, `file_opening_ui`, `culling_controller` and `diagnostics`, which checks that the decoder stays small. |
| Windows, `b1f6f74c` | Still running. `layout_presets_ui` passed, and the other programs of this batch had not reported. |

The commits after `fa266d4a` have their proof in the runs as well: the lost folder in a small window, the Tab stop and the cut button text were red before them and are green after.

Of the five red programs at `b1f6f74c`, `culling_ui` was looked at, because this batch changes the marks bar. Neither of its two failures comes from here: `theWindowIsSavedBeforeTheMarks` was already red at batch 22 (`c3bdd465`), and the other tests the comparison, which this batch doesn't have.

### Condition

The run with faults at `fa266d4a`: 14 rows red and 4 controls green. The row for the marks bar counts only if its problem is a "failed:" one under `cullingBar`. If a row stays green, its test can't fail and comes back.

### Unverified

- Windows, apart from the one program above.
- The head `6358fbce` itself: no run of it was there.
- Pictures, a real screen reader, and real junctions, network shares and slow drives.
