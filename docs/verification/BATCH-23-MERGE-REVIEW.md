# Batch 23: review of how it was joined

**CHANGES REQUIRED.** One blocking point (B1). The compile log of this head was still empty when this was written, so nothing here rests on a build or a test run.

- Pull request 179, `lead/integrate-23`, head `224d4bab18e37cafa7807061b1010f760c694f20`, on `lead/integrate-22` at `c3bdd46561239cde39f3cb77c1a8f46fb5fb8288`.
- Packets: PR 158 (D2, `bb004a7e`), PR 159 (E4, `3d1db2c4`), PR 160 and 161 (META-01-FULL, `c8ae2b15` and `224d4bab`). Each has its own review. This one covers the join and its own commits: `d9f647c8`, `03ef324b`, `9c16e1b6`, `33e334ee`, `7d463abb`.
- Reviewer: fresh, wrote and reviewed none of it. Method: reading only. All line numbers are those of the head above.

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
