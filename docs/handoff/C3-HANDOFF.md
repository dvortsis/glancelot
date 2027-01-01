# C3 handoff

- Two parts, because the whole is over 3,000 lines. Part 1: branch `claude/c3`, draft PR #156, tip `fdc8f1d6d9e319eb9e6c566c4bde456500948ae1`: session, decoding, memory. Part 2: branch `claude/c3-view`, draft PR #157, with that exact commit merged: the view, the commands, the keys. Its code tip is `ce57cba472f2b1b538813d4481a22aa141ad53cd`; only this document follows it. This document covers both.
- Exact base of part 1: `756a911f30cf770a1b2a19fa1d91eb8fe55d6cac` (`claude/e1b` with batch 19).
- Reviews: part 1 `docs/verification/C3-REVIEW.md` (at `bd9e802e`) and `C3-REVIEW-R2.md` (at `b91b53a6`), part 2 `C3-VIEW-REVIEW.md` (at `baa539ad`) and `C3-VIEW-REVIEW-R2.md` (at `fa7cb954`), both parts `C3-REVIEW-R3.md` (part 1 at `08e2a886`, part 2 at `b024563f`) and `C3-REVIEW-R4.md` (part 1 at `3627056f`, part 2 at `b5f0698c`; its confirmation rounds at `ed502fea` and `620aadf3`, at `c5994feb` and `15b19817`, and at `ec40a057` and `dbc59da7`). The last one approved both parts. For the next look: part 1 `ec40a057..fdc8f1d6`, which corrects the namespace of two constants so that it compiles. Part 2 only took that in, with the merge `ce57cba4`, which had no conflict. See "After the reviews".
- **Part 1 compiles on Linux, with its tests. No test has run yet.** Part 2's compile run is queued. See "Tests". Windows: unverified.
- The ui-design-skills were read before the view was designed (application-interface-design, layout, spacing, geometry, motion, design-review).

## What a person sees

- Select two to four photos in the grid and press Alt+C, or take "Compare the selected photos" from the menu. In the filmstrip, Ctrl+click or Ctrl+Space chooses photos; the first one brings the open photo along, and the strip stays in sight while photos in it are chosen. Alt+Shift+C compares what is selected with the open photo.
- The photos stand side by side: two beside each other (one above the other in a tall window), three and four in two rows. Each has its name above it, its zoom, and "Scaled" while it has fewer pixels than the file. A frame and a mark show which one is selected.
- A bar above them: previous and next photo of the folder for the selected place, Fit, 100%, Move together, Close. Status bar, filmstrip and info panel are away meanwhile, and the top bar stays.
- Left, Right, Tab, Shift+Tab or a click select a photo. The wheel zooms, dragging moves. All move together until L or the button ends that. W swaps the photo with the next one, Page Up and Page Down put another photo of the folder in its place, Enter or a double click opens it on its own.
- Delete, Backspace or the cross take a photo out. The file stays. The last photo can't be taken out that way: a notice says so, and a held Delete never reaches the grid, where it deletes.
- Esc ends it, and a held Esc ends nothing more. The view from before comes back: the grid with its selection, or the photo with its zoom.
- The open photo, dropped on the comparison, goes into the selected place. Any other photo that is dropped opens and ends the comparison.
- With too few or too many selected, a notice says what to select.
- A photo that can't be shown says why in its own pane and what helps, with a button. The others stay.

## What each command does meanwhile

`ui/CompareFlow.qml` has every command of the registry in one of its lists, and `everyCommandHasItsPlace` fails for one that is in none. Such a command does nothing and says so.

| Commands | While photos are compared |
|---|---|
| `fit`, `actual`, `hold-actual`, `zoom-in`, `zoom-out`, `rotate` | All photos, or the selected one if they don't move together |
| `zoom-50`, `zoom-200`, `zoom-400` | The selected photo; the others follow if they move together |
| `next`, `previous` | Another photo of the folder in the selected place |
| `copy-path`, `copy-file`, `reveal-in-file-manager`, `rename`, `cut-selection`, `copy-selection`, `delete-current-file`, `export-selection` | The file of the selected photo. Nothing, with a notice, while its picture isn't shown |
| `delete-selection` | The same, with its question. Its key, Delete, takes the photo out of the comparison instead |
| `copy-image` | The selected photo if it is also the open one. Otherwise a notice: open it on its own first. The viewer has only its own photo's pixels |
| `rename`, `delete-selection`, `cut-selection`, `copy-selection` with the keys in the folder tree | The folder there, as always |
| `compare-*` | The comparison |
| `compare`, `compare-with-current` | Nothing, with a notice: these photos are being compared already |
| `filmstrip`, `arrange-panes`, selection and view of the grid (`select-all`, `grid-*`, `view-details`, `filter` ...), `toggle-metadata`, `slideshow*`, `zoom-lock`, `navigator`, `reference-pin`, `monitor-enable`, `presentation-toggle`, `-mirror`, `-pin`, `-compare`, detaching, docking and freezing of grid, preview and info | Nothing, with a notice: close the comparison first |
| `rate-*`, `flag-*`, `label-*`, `next-unreviewed` (C2A, not in the registry yet) | Nothing, with a notice, until the join |
| `animation-*` | Nothing. Their keys are quiet |
| Views, folders, tabs, `open` | As always. They end the comparison as soon as another view, photo, folder or tab is there |
| `new-folder`, `paste`, `refresh`, `sort`, `delete-current-folder`, settings, palette, help, tree, `focus-mode`, full screen, other displays | As always. They concern the folder, the window or another display |

There is no "open with" command in the registry.

## Joining C2A (PR 134)

Until the join, the star, flag and label commands stand in `notNow`: they do nothing and say so. `starsWaitUntilTheyMeanTheSelectedPhoto` fails for each of them that is in `onFile` while `viewer.culling.shown` isn't the selected photo. So these steps belong in one commit:

1. `src/app/viewer_controller.cpp`, the `culling{...}` member: with `compare.isOpen()`, `shown` returns `compare.activePath()`. It is empty while the selected pane shows no photo, and then nothing is marked. `current` stays the viewer's own.
2. `CompareController::changed` is connected to `CullingController::follow`, so that `viewer.culling.shown` goes with the selection.
3. `ui/CullingBar.qml`, `mark()`: `culling.markShown(id, !host.comparing)`, and no `stopSlideshow()` meanwhile. Otherwise "go on after a mark" calls `viewer.next()` when the selected photo is the open one, and that ends the comparison. `settled` doesn't help: `markShown` never asks it.
4. `hasPhoto` there asks `host.previewState`, which is about the open photo. While photos are compared only `marks.path` counts.
5. The marks show in the caption of each pane (`ui/CompareView.qml`, beside `compareTier`) with `viewer.culling.marksOf(pane.row.path)`, read again with `culling.revision`. The bar and its "what the key did" are behind the comparison, so without this a key has no visible effect. `cullingBar.allowed` gets `&& !app.comparing`.
6. `ui/CompareFlow.qml`: the commands move from `notNow` to `onFile`. `next-unreviewed` stays, because it opens another photo.
7. `scopeAllows` and `resolveKey` in `ui/Main.qml`: the lines for `compare` stay before C2A's. `actual` moves from 1 to Ctrl+1 there; the buttons here show the live key.
8. `ui/CullingBar.qml`, `onUnreviewedFound` and `onNoneUnreviewed`: `&& !bar.host.comparing`. Otherwise a search for the next unreviewed photo that began before the comparison opens that photo and ends it.
9. `ui/CullingBar.qml`, `feedback.wanted`: `&& !bar.host.comparing`. Otherwise "what the key did" appears behind the comparison after every mark and lifts the notices for 1.2 s.
10. `marksOf()` doesn't know all marks: stars that are only inside a photo are known for the selected one, and sidecars are read for the open photo's folder only. So the marks of all compared photos are read when the comparison begins, also for photos that nobody has selected and for those from another folder. Test it with a rating inside a file.
11. Tests: 1 to 5 and 0 rate the selected photo, and the others keep their stars. The same with "go on after a mark" switched **on** and the open photo selected: the comparison stays. `tests/shortcuts_help_tests.cpp` counts 65 rows (40, 11 here, 14 there).

## Where it meets other branches (`git merge-tree`, part 2)

| Branch | Conflicts |
|---|---|
| `claude/c2a` | `CMakeLists.txt` (include lines), `src/app/viewer_controller.cpp` (two accessors side by side), `ui/Main.qml` (one condition each in `hideHud` and `statusToast`), `tests/shortcuts_help_tests.cpp` (the count), `translations/glancelot_en_XA.ts`. `src/worker/main.cpp` conflicts without C3 too |
| `claude/view-05-07` | `CMakeLists.txt` (include lines). Its `exact-pixels` is in the lists already and works for the panes |
| `claude/e5-req` (PR 147), `claude/a7a` (PR 144) | none |

After PR 147, try holding Z in a pane once: it uses the same `beginHold`. After PR 144, switch the hidden files on and off in the settings during a comparison: the folder is listed again, and that must neither end the comparison nor change a pane.

## Tests

Part 1, `compare_follow` (tests/compare_follow_tests.cpp): the rules for a folder that changed, a table of made-up listings as NTFS, Linux, FAT and drives without file numbers, without creation times or with changing numbers give them. In the same program, 200 stories for each of seven kinds of drive come from fixed seeds: files move, change places, are replaced and saved, listings are cut or fail, and the worker opens and delivers late. Half of the listings are heard later than they are made. After each one that still fits the folder, every pane that shows a photo must have that of its name. A failure prints the seed and the steps. It touches no file. `compare_panes` (tests/compare_panes_tests.cpp): 55 functions with a real ledger, a scripted worker and, for four 24 MP JPEGs, the real decoder; five of those rules with real files, a chain and a swap with the open photo in it among them. Part 2, `compare_panes_ui` (tests/compare_panes_ui_tests.cpp): 35 functions through the shipped `Main.qml` with the real decoder, one window, generated photos and a trash that only counts.

| Run | Result |
|---|---|
| Linux, compile only, part 2 at `dbc59da7`, `c3v-dbc59da7-compile` | red, see below |
| Linux, compile only, part 1, `c3-fdc8f1d6-compile` | built (464 s) |
| Linux, compile only, part 2, `c3v-ce57cba4-compile` | queued |
| Linux, part 1, `c3-fdc8f1d6` | queued |
| Linux, part 2 at its code tip, with `folder_grid` and `fs_watch` too, `c3v-ce57cba4` | queued |
| Linux, faults and pictures in one build | prepared; queued behind the two |
| Windows | prepared for the lead: plan of two steps |

The runs for earlier heads (`c3-bd9e802e`, `c3-b91b53a6`, `c3-08e2a886`, `c3-3627056f`, `c3-ed502fea`, `c3-c5994feb`, `c3-ec40a057`, `c3v-65689c79`, `c3v-fa7cb954`, `c3v-b024563f`, `c3v-b5f0698c`, `c3v-620aadf3`, `c3v-15b19817`, `c3v-dbc59da7`) were taken out of the line before they began.

The red run `c3v-dbc59da7-compile`:

- Cause: `CompareController::maxEdge()` looked for `kFitBucketMaxEdge` and `kFitBucketMinEdge` in `glancelot::detail`, but their header declares them in `glancelot`. The reviews were by eye and did not find it, and nothing had been compiled before them.
- Lesson: as soon as the code is complete, compile it once in a short run, before the reviews and before the long list of tests. Take the namespace of each name from the header that declares it.

Fail-before: the three programs are new and don't compile on the base. The faults run takes out one rule at a time, in the C++ and in the QML, each against the test that guards it. It includes the rules that the reviews brought.

## Failures and cancellation covered

- A late picture for a photo that was replaced, swapped or removed; a removed photo whose decode runs.
- No memory for the last pane; other reads that hold the memory; a photo beyond a pane's share, and beyond the decoder's limit; a damaged, missing or changing file; a worker that hangs or is missing; a drive on which every worker hangs; the open photo's worker hanging while a pane waits for it.
- A file that is renamed, moved, deleted here or by another program, or gone and back again while it is compared; files that get each other's names, in a chain or in a swap, with the open photo in it or not; another photo under the same name; a file that is still being written; all of it also while the viewer is busy; a new name during a swap; two windows with the same photos; another photo, folder or tab; the window closing in the middle.

## After the reviews

Part 1, more than mechanical:

- `src/app/compare_follow.*`: what becomes of each pane when the watcher has listed the folder again. A function without side effects: two listings and the panes go in, keep, follow, read or lose comes out for each pane. `CompareController::folderChanged` only carries it out. The open photo's pane is one like the others.
  - A pane's name and its picture always belong to the same file. The worker's proof of what it read is matched with the listing, so nothing more is read. The file has one clear new name: the pane takes it and keeps its picture. Its contents changed, or the name means another file now: the pane reads again. Nothing is there, or the name now belongs to the photo of another pane: it says that the photo is gone.
  - Windows gives a file the creation time of the one whose name it takes within 15 seconds. So there the same file number with the same size and time is enough, but only where the file system keeps a time of change. FAT on Windows doesn't, and its numbers are only places in the folder.
  - A picture that fits no listing is read again, once. That happens when a photo is replaced before the folder's first listing. If its name is gone after that, the pane says so.
  - Where the worker can prove nothing (FAT on Windows, some network drives, files with a second hard link), a picture never goes along to a new name. The pane reads the photo again under that name. Two listings in a row that agree only say which file the pane looks for, not which one its picture is of: they can be older than the picture.
  - There, a photo is also read again at the folder's first listing. One that is still on its way begins again if no listing had its name before.
  - A name that wasn't in the last listing, whole or not, is read again if nobody knows the pane's file.
  - Some drives give all files other numbers at each look. Then name, size and times decide, and the panes stay as they are. The listing itself shows that it is such a drive: everything that stayed the same has a number that no file had before. Without a time of change, as with FAT on Windows, the numbers always count. On Linux, FAT has one, but a new name leaves it alone, so there only the number tells two photos of a burst apart.
  - A photo that couldn't be shown is tried again when it is back after a listing that was cut off.
  - Reports count as soon as they arrive, also while the viewer is busy with a step.
- A pane whose photo is gone doesn't follow when the app renames another photo that has its name by then.
- `takeFromViewer` doesn't take the open photo's picture while the viewer doesn't know yet that its file has changed.
- A photo that the app moves or renames is asked for again if its pane had no picture, also if the watcher was first and had called it gone.
- `giveWay`: the open photo is never kept waiting by a pane's decode. Reading ahead stops while panes decode, and goes on afterwards.
- A worker that can't be ended blocks at most its own pane, after 5 s. What it booked of the memory that all reads share is given back then. There are never more than two of them: further panes say that the drive isn't answering.
- A pane that gave way looks every half second whether the open photo is there, so it goes on even if that one's worker never ends.
- More detail that was refused for lack of memory is asked for again when there may be some.

Part 2, more than mechanical:

- The keys of a comparison work in the info panel's own window, and Alt+C there brings the keyboard to the photos.
- Opening a photo from a pane, by dialog or by dropping it: what is open already isn't read again, and `showCanvas` ends a comparison.
- Esc doesn't repeat any more while it is held, in no view, the grid and the folder tree included. So it also takes one step at a time out of full screen or an arrangement (confirmed by the lead).
- Esc takes back a choice in the filmstrip first, before anything else.
- A notice about a command that doesn't work now shows in the window where the person is, also in the info panel's own.
- A pane is an item of a list for screen readers, because only such an item can be "selected" on Windows.
- A shortcut of two keys for "remove this photo" leaves Delete and Backspace as they are (one condition in `Main.qml` and in `DetachedPaneHost.qml`).

## Grant check

`git diff --name-only 756a911f..` gives the files of the row, `tests/compare_panes_ui_tests.cpp` and what the lead granted: `cmake/ComparePanesTests.cmake`, `cmake/Phase2ContractTests.cmake`, `cmake/ViewerSources.cmake`, `CMakeLists.txt` (one include line; `CompareFlow.qml` and `CompareView.qml` in the list of QML files), `include/glancelot/pane_layout.hpp` (the contract's diff), `include/glancelot/viewer_controller.hpp` (the one property), `src/render/image_canvas.*`, `src/app/binding_validation.hpp`, `ui/Filmstrip.qml`, `ui/SettingsDialog.qml` (one button goes through `invoke`), `ui/ShortcutCheatSheet.qml`, `tests/shortcuts_help_tests.cpp` (the count), `translations/glancelot_en_XA.ts`, `docs/contracts/COMPARE-PANES.md` (the keyboard line), and this row of the queue. The lead has confirmed `CMakeLists.txt`'s list of QML files, `ui/SettingsDialog.qml`, `tests/shortcuts_help_tests.cpp`, `ui/DetachedPaneHost.qml`, and one line each for Esc in `ui/PhotoGrid.qml` and `ui/FolderTree.qml` (two places). `src/app/decode_client.hpp`, one line, `booked()`, is granted too: without it nobody can give back what a hanging worker booked. `tests/fs_watch_decoder_fixture.cpp` is a test (it can now name the file's own revision and take the colour from the file). New files of part 1 since the last review: `src/app/compare_follow.cpp`, `src/app/compare_follow.hpp` (asked for by the lead) and `tests/compare_follow_tests.cpp`, with a line in `cmake/ViewerSources.cmake` and its registration in `cmake/ComparePanesTests.cmake`.

## Decisions taken

0. Confirmed by the lead: `next` and `previous` put another photo of the folder in the selected place and don't end the comparison, although the brief says that each step ends it. The contract's `replaceActive` is made for that, and it is how people look for the best of many. Any step of the viewer itself, to another photo, folder or tab, does end it.
1. The digits stay free for the stars (lead). Left and Right are `next` and `previous` only on the canvas, which isn't there meanwhile, so they collide with nothing. They follow the places on the screen, also right to left, and go round.
2. The wheel always zooms. Going through the folder with it, as the setting can say, would throw a photo out of the comparison.
3. Buttons inside a pane are no stops of Tab, because each has a key. So Tab goes from photo to photo.
4. The selection of a grid that isn't visible is never used. In the photo view the notice says where to select.
5. The open photo comes first only if it is among the chosen ones. Its picture is shared with the viewer if it fits a pane.
6. One decode at a time, the selected pane first. More detail comes when somebody zooms in: the whole photo if it fits the pane's share, otherwise up to 4096 pixels. After a lack of memory it is tried again after 2 s, doubling to a minute.
7. A photo waits up to 15 s for other reads that hold the memory, then its pane says so.
8. A deleted file leaves the comparison. One that vanishes by itself stays as a pane that says so.
9. The canvas behind stays visible without a photo, because only a canvas that is drawn frees its texture. The view is loaded for a comparison and unloaded after it.
10. Not while the grid or the preview has its own window; a notice says what to do. Alternative: compare in the detached preview. That needs the keys and the commands of that window, and is for later.
11. The open photo that is dropped goes into the selected place; if it is in the comparison already, its place is selected. Alternative: every dropped photo goes there. But dropping means "open" everywhere else.
12. No animation of the panes: two photos are compared best when nothing moves by itself.

## Limits

- In a folder with more than 20,000 entries the watcher's list isn't complete. What it has still counts: a changed or replaced photo is read again. But that a photo is gone, or that one outside the list changed, shows only at the next read.
- Where the system doesn't say which file is which (some network drives), a photo with a new name looks like one that is gone, and one that changed is read again.
- On Windows, a photo that takes another one's name and is saved again before the watcher reports looks like one that is gone. Neither its creation time nor its contents are left to know it by.
- On a drive that keeps no time of change (FAT on Windows), the worker can't prove what it read. Once two listings in a row have shown the same file, a photo with a new name is found there, but it is read again, with a short blank. Before that, or for a moment after the app has renamed it, the pane can say that it is gone. Two photos with the same size and time that change places can be told apart only if their creation times differ. The same goes for drives without file numbers.
- On a drive that gives its files other numbers each time, a photo with a new name looks like one that is gone. If such a drive keeps no time of change either, the panes go blank and read again at every report, and a photo that takes longer to open than the time between two reports may never appear.
- After a listing that failed, a pane on a drive with changing numbers reads again, each time. Where the worker can prove nothing, a pane reads at most once more.
- On FAT in Linux, two photos that are alike in everything but their number can be mistaken after a listing that was cut off and didn't have one of them: its number looks new then.
- On a Linux drive that keeps no creation times, a photo with a new name looks like one that is gone.
- On Windows, a server that uses file numbers again could give a new file the number, the size and the time of the old one. The pane would then keep its picture.
- A pane whose photo couldn't be read because it was away only between two listings stays as it is. "Try again" helps.
- If the app renames a photo twice within about two seconds, its pane can have the name in between until the next listing. No file has that name, because the app has just given it up. Only if somebody gives it to another photo in those two seconds does a command take that one.
- After two workers that can't be ended, no pane reads any more, also not from a healthy drive, and "Try again" gives the same answer until one of them ends.
- Photos of the comparison that were moved out of the open folder aren't watched.
- When another program saves a compared photo, its pane reads it again and begins with the whole photo in view, not with the zoom from before.
- If the open photo's own worker hangs after it has booked memory, the viewer doesn't give that back. Panes then wait up to 15 s and say that there isn't enough memory.
- A program that saves by moving the old file away first can be seen halfway. The pane then follows the file that was moved, as the viewer does.
- A pane waits up to 15 s for memory that other reads hold before it says so.
- An info panel in its own window goes on showing the open photo, not the selected one.
- D1B's text for photos beyond the decoder's limit ("67 megapixels") has to change if that limit does.
- What the panes look like on a graphics card, how smooth linked zoom is, and the video memory that is freed: unverified, for the user's runbook.

## Open questions for the lead

None.
