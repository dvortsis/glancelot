# Batch 22: review of how it was joined

**CHANGES REQUIRED.** One blocking point (B1). Both compile logs were still empty when this was written, so nothing here rests on a build.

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
