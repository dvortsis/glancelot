# Batch 22: review of how it was joined

**APPROVED in the third round** (`fee39d96` and `98a41ccd`), by reading. First round: **CHANGES REQUIRED.** One blocking point (B1). It is fixed; see "Second round" at the end, which asks for one small change (B2), and "Third round", which approves it. Both compile logs were still empty when this was written, so nothing here rests on a build.

- Pull request 176, `lead/integrate-22`, head `8370a04f12148e0d602ddd618f8633dc2834e44f`, on `lead/integrate-21` at `e0dbce147fdd8ee2635432a0e01859a943945cd3`.
- Packets: PR 134 (C2A, `43f4656e`), PR 162 (SHOWN-FILE-IDENTITY, `82a87760`), PR 164 and 165 (B8A, `aa493f10` and `052ffa40`), PR 170 (FILE-SAFETY-02 part b, `6f425736`). Each has its own review. This one covers the join and the four own commits.
- Reviewer: fresh, wrote and reviewed none of it. Method: reading only. No build and no test was run.

## Blocking

### B1. After a mark, a selected sidecar is refused, and trying again doesn't help (C2A with PR 162)

Places: `src/app/viewer_controller.cpp:1225-1231`, `src/app/file_operation_service.cpp:258-259`, `src/app/copy_move_service.cpp:1862`, `src/app/mutation_service.cpp:115`, `src/app/selection_export_service.cpp:178`.

**What the person sees.** A folder has photos with `.xmp` files that the grid already lists. They rate some photos, press Ctrl+A, and cut and paste, or press Delete. The question leaves out the sidecar of each photo that was just rated: "It changed after you copied or cut it. Check it, then copy or cut it again.", or for a deletion "It changed after it was shown here, so it stays in place. Check it, then try again." Doing that gives the same answer; only F5 and then a new selection help, and nothing says so. Who goes on moves the photos and leaves their new ratings behind in the old folder. Renaming a single `.xmp` and the export of a list refuse it in the same way.

It isn't silent, because the question names the files. But rating, selecting everything and moving is the normal way to work with the new feature, the advice is wrong, and the result parts ratings from photos.

**Why.**
1. C2A: when only `.xmp` files differ, `reconcileObservation()` returns without `filesInvalidated`. That signal is the only one that lists the grid again (`file_grid_wiring.hpp:28`). `ratingsStale` only has the ratings read again (`ui/PhotoGrid.qml:443`).
2. PR 162: a row without a picture is compared by the size and time of its listing (`RowFacts`). These are now the ones from before the mark, so `matchSeen()` says `Changed`.
3. The rule "a sidecar goes by its name" (`goesByName()`) holds only for a *companion*. With Ctrl+A the sidecar was asked for itself.

Without the join it doesn't happen: before C2A every such change listed the folder again, and before PR 162 nothing was compared. The same happens when another program writes the sidecar.

**Smallest fix.** In these four places, a requested file with the sidecar role goes by its name too, as its companions do: nothing is looked up for it in `seen`. One small helper beside `goesByName()` can say so.
- Don't widen `goesByName()` itself. It also decides which sidecars stay behind, and one that was selected itself goes.
- In `buildPlan()`, the default scope `FileOnly` needs it as well, and such a file must not get into the set `sidecars`, for the same reason.
- Listing the grid again in the early return isn't enough. `takeFacts()` keeps the earlier facts for rows that are selected (`keepTick`), so Ctrl+A, a mark and then Ctrl+X would still be refused.

**Test.** A photo with an `.xmp` that is listed; a mark, and wait until it is written; select all; plan a deletion and a move with the scope "file": nothing is refused. Once more with the selection made before the mark. Both fail on this head, by reading.

## Not blocking

**N1. A photo from the file manager can vanish while the window closes (C2A with B8A).** `src/app/open_requests.cpp:146`, `ui/SavingMarks.qml`. `take()` refuses while `modalOpen` is true. For a window that is still saving marks, that is so only once its dialog shows, a second after the click on close. In that second the photo is accepted, its own process ends, and then this window closes by itself. The message of `8e41311b` says that such a window counts as one with a question; that isn't true for the first second. Fix: `take()` also refuses while `savingMarks.waiting` is true, through a property of its own on the window. Don't put it into `modal`, which would switch off the keys as well. Worth doing in the same round as B1.

**N2. Ratings go by path.** See "Ratings by path" below.

**N3. The text of "Reset browsing?"** See "Reset browsing" below.

**N4. A mark while a command moves the same photos.** The photo may be gone by the time the mark is written. Then the person is told that it isn't there any more. C2A's handoff knows this and leaves it to C2B. What isn't named there: a large selection that is rated and moved at once. A sidecar that is written after the plan was made, and before its photo is moved, stays in the old folder without a word about it. C2B should let a plan wait for marks of its photos that aren't written yet, or say so.

**N5. Decoder protocol.** 4 is right here (`src/worker/decode_protocol.hpp:11`). PR 166 also takes 4 and has to become 5 when it joins.

## The conflicts

Read with `git show --remerge-diff` for all five merges. `e7178314` and `8da184b9` had none. The others keep both sides correctly:

| Place | Result |
|---|---|
| `CMakeLists.txt` | All test files of the packets are included, once each. `CullingTests.cmake` adds its source to `glancelot_platform`; its generated code is in the same object, so programs that don't use it need nothing more |
| `settings_file.cpp`, twice | "Browsing" and "all" both remove `hiddenItems`, `cullingAdvance` and `openInNewWindow` |
| `settings_policy.cpp` | All three are checked as on or off |
| `directory_entry_model.cpp` and its header | Hidden items and the facts of the rows are both passed on, in the order of the structure; `takeFacts()` is called wherever rows are taken |
| `thumbnail_service.cpp` | Both includes |
| `SettingsDialog.qml` | The switch for hidden items, then "Opening photos" with both of its services, also in the search |
| `glancelot_en_XA.ts` | By a small script: no entry twice, and every text of the QML and C++ files that the script finds is there (1,347) |

## The own commits

**`84a9985a`, a key that is still down.** Right, and I found no way for a key to stay blocked.
- A change of the focus window clears the list, so dialogs of the system and other windows are covered. A dialog inside the window doesn't take the release away from it.
- If a release is lost in another way (the menu or the title bar of the window on Windows, an input method that takes only the release), one press does nothing. Its own release frees the key.
- The flag is set only when Qt asks for shortcuts, and only shortcuts ask for it. The tests that send bare key presses aren't affected.
- Left and Right held down: this commit changes nothing. On the canvas the commands have run once for each press since October 18, because their shortcuts are set to `autoRepeat: false` (`docs/handoff/F5A-HANDOFF.md`, item 3). In the grid the arrows don't come this way and go on repeating.
- Meant, and worth knowing: when Ctrl or Shift goes up first, the other key does nothing until it was released.

**`8ea2d4ea`, a photo picked during a slideshow.** Right. `navigating()` is still true when `photoOpened` is sent (`viewer_controller.cpp:1913-1961`), so `slideshowStepFrom` still has its value then, and `slideshowLanding` is set only afterwards.

**`a7b1783d`, three settings in the list.** Right. The types are those that the writers and readers use. After an import, all three are read again.

**`8370a04f`, the damaged backdrop.** Right. The import without a backdrop makes the window read the file, and a choice of the row before that is still waiting is dropped first (`canvas_backdrop.hpp:28-33`).

## What was looked for and is in order

- **Keys.** No default key is taken twice within the registry. The digits, P, X, U and N are free. For one command of C2A, either the bar or the grid acts, by `gridScope`.
- **Start.** The router is asked before the diagnostics and the interface exist, and the objects that QML uses are made before the engine.
- **Quitting.** Position, sidecars, marks, window, router, in this order. While the sidecars get their five seconds, another process gets no answer within 300 ms and opens a window of its own. Nothing is lost.
- **Settings.** An import reaches the marks, the new window and the hidden items.
- **Windows-only code**, read for compile errors: the session question, the associations, the router's line and the comparison of files. Nothing found.

## Ratings by path

**Can a rating be misplaced in 1.0? Yes, rarely.** `markShown()` takes the path of the photo on the canvas (`culling_controller.cpp:1315`), and the grid passes paths. If another program puts a different photo under the same name, the mark goes to `IMG.xmp`, which by then belongs to the new photo.
- On a local drive this lasts until the watcher has noticed, usually a moment, and longer where a folder is only checked from time to time. It lasts on when the new file can't be read, because then the earlier picture stays on the canvas.
- The new photo gets stars that weren't meant for it. If it came with a sidecar of its own, they replace the ones in there.
- A rating of a photo that still exists isn't lost by this. The mark shows with the new picture and can be changed.

It doesn't block 1.0. Smallest fix, as a task of its own: pass what was seen of the photo (`viewer.seenFiles()`) along with the write. The writing thread compares it with the file just before the sidecar is replaced, and refuses only when it is proven to be *another* file (`SeenMatch::Other`). A photo that was only edited keeps its rating. The text can follow the other commands: "It's another photo by now, so it wasn't rated. Check it, then rate it again."

## Reset browsing

`ui/SettingsDialog.qml:1090`. The reset also covers hidden items and the new window, and the text names neither. Proposed:

> File order, the filmstrip, the folder tree, whether hidden items show, what happens after a mark and whether photos open in a new window go back to their defaults.

It says "whether hidden items show", because nothing happens to the files, and "open in a new window", because the entry in the file manager on the same page isn't reset. The title and the button stay. `translations/glancelot_en_XA.ts` has to be made again. The text for "all settings" is general and still true. Skill used: application-interface-design (wording of a question before something is reset).

## Unverified

- That the joined head compiles, on either system, and every test result. The Windows-only parts were only read.
- B1, N1 and N4 come from reading and were not reproduced.
- How a sidecar that changes between the plan and the move of its photo is reported, beyond the general "It changed after you confirmed".
- Input methods, the title bar and the real keyboard on Windows.
- How the proposed text wraps in the dialog with large text.

## Second round: the fixes

**CHANGES REQUIRED, one small point (B2).** Everything else is right. Read only, like the first round: `8370a04f..d306158d` (PR 177, B1) and `8370a04f..89cf848d` (N1 and the text). Both are in `lead/integrate-22` at `eb61f1ec`, joined without a conflict. The logs for `d306158d` were still empty.

### B1 is fixed

`requestedByName()` is asked in all four places, in both scopes, and before the older record of the grid is compared, so the order of selecting and marking doesn't matter. A photo, a folder, a link, a pipe, `b.xmp.jpg` and `b.xmp.bak` are compared as before. For a deletion, the file that is there when the plan is made is what `planDeletion()` expects. If it is exchanged in between, it is refused, and trying again helps. The tests check first that the record is the older one, so they can't pass for another reason.

### B2. A sidecar stays with a photo that is refused, also if it was selected itself

The author's first open point. Decision: **it stays, and is named with its photo.** As it is now, it goes (`aSidecarThatWasSelectedItself`).

**What the person sees now.** They select everything and move or delete it. One photo was saved by another program meanwhile, so it stays. Its `.xmp` goes to the other folder or the Recycle Bin, and nothing says so. The photo has lost its stars, and with a RAW file also its edits. With Ctrl+A nobody asked for the sidecar on its own; they meant the photo with all that belongs to it. If only the photo was selected, the same question says "Its edits stay with it". Staying costs nothing: after a second look both go together. Before this fix, a sidecar that a mark had just written was refused and stayed too, so this is where the fix parts the two.

**Smallest fix**, for a deletion and a move. A copy still takes everything.
- `src/app/file_operation_service.cpp`, `buildPlan()`: each file that is named as a sidecar gets into the set `sidecars`, in both scopes, not only a companion: `if (assets::detail::namedAsSidecar(included[i])) sidecars.insert(included[i]);`. What is expected of it stays as it is.
- `src/app/copy_move_service.cpp`, `leaveSidecars`: `item.planned.member.role == Role::Sidecar` in place of `goesByName(item.planned)`.
- In both, only if it is a file (`TargetKind::File`), not a folder with such a name.
- `goesByName()` stays as it is. The comments in `asset_group_internal.hpp` and the test say the opposite now and change with it.

`LeftInPlace` does the rest. The sidecar is named below its photo with the text that is there. One that was selected without its photo still goes, and so does one whose photo is gone, because only a photo that the same command refuses holds it back.

**Tests.** `aSidecarThatWasSelectedItself` the other way round for a deletion and a move, with the scopes "file" and "asset": nothing planned, `sidecars` is `b.xmp`. For a copy it goes. And two that go: the sidecar selected alone, and the sidecar of a photo that no longer exists.

This takes back a part of the first round: B1 said there that a selected sidecar must not get into the set `sidecars`. That followed the decision in the handoff of SHOWN-FILE-IDENTITY ("A sidecar that was selected itself goes, because it was asked for"), which changes with this as well.

### The mark of a sync program isn't a link

The author's second open point. Right. Such a file holds its contents itself, the mark goes when the sidecar is written and comes back later, and `matchSeen()` already sees it this way. A real link is still compared, and so is a file whose mark can't be read. On Windows a file that was a link when it was listed and is a plain sidecar now goes by its name, which differs from Linux but does no harm.

### N1 is fixed

`take()` also refuses while `closesAfterSaving` is true, which is from the click on close until the marks are saved or the person keeps the window open. The keys go on working. The test holds the writes back, asks as another process does before the dialog shows, and asks again after the person stays.

### The text of "Reset browsing?"

It names all that is reset now, and the translation file fits. A note only: "how photos open" could be read as the entry in the file manager on the same page, which isn't reset. "whether photos open in a new window" says it exactly.

### Unverified

That any of it compiles or passes, above all the Windows part of `requestedByName()` and `asset_group.cpp`, which now includes `windows.h`. By eye I found nothing there. The change for B2 was thought through in the code, not tried.

A correction to B1 above: F5 and a new selection help only if the old selection is cleared first.

## Third round: B2

**APPROVED.** Read: `ca1a3104..fee39d96` (B2, `claude/batch22-sidecar-mark`) and `98a41ccd` (the text, `lead/integrate-22`). Nothing blocking is left in the join. `fee39d96` isn't in `lead/integrate-22` yet; Git joins it with `98a41ccd` without a conflict.

- **B2 is right.** A delete and a move leave a selected sidecar with a photo that the same command refuses, in both scopes, and name it with the photo. A copy takes it. A folder with such a name goes, and so does a sidecar whose photo is gone.
- **No set `sidecars` in `buildPlan()`:** better than what the second round proposed. The set held the paths as they were asked for, and the plan's targets are normalised, so in the scope "file" another spelling would have missed it. Each target now answers for itself, and `left` compares two normalised paths. A row of the test covers the spelling.
- **A sidecar selected alone, with the scope "asset":** right that it stays when its photo is refused. That scope means the photo with all that belongs to it. Who wants only the sidecar has the scope "file", which is where each question begins, and there it goes.
- **The text** names exactly what is reset, and the translation file fits.

One note, for documents only: `BATCH22-SIDECAR-MARK-HANDOFF.md` still says in this state that a sidecar that was selected itself goes (traps 1 and 2, and the test `aSidecarThatWasSelectedItself`). The other handoff now points to it, so it should be brought up to date.

Unverified: that it compiles or passes, on either system. The logs for `fee39d96` were still empty.
