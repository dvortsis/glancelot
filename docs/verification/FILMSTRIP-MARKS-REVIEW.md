# The filmstrip's marks, review of 96f96d4f (C3, PR 189)

**Verdict: APPROVED**, once the Windows row below is green. Nothing blocks. Four notes.

- **Reviewer:** a fresh-context Opus subagent. I implemented none of this.
- **Reviewed:** `git diff 8a2e297375381c1e79b0e573539fbaae67fd9b3e 96f96d4f3c5d3e53929088befee05ab0c3666a4c` (`ui/CompareFlow.qml`, `ui/Filmstrip.qml`, `ui/Main.qml`).
- **By reading only.** There was no log of this commit. `claude/qml-gc-crash` at `88c0bd8d` contains it, so that packet's runs compile it too.

## The cause is right

Two earlier Windows runs failed in `photosAreChosenInTheFilmstripToo`. One of them (`ca378f10`) printed the marks: the open photo with `/`, the strip's with `\`. `viewer.open()` always stores a path with `/` (`name_guard::absolutePath`), and `FilmstripModel` gives the native form. So on Windows this happened with **every** open photo, not only with one from a dialog or a dropped file, as the commit message and the comment in `Filmstrip.qml` say. People saw no mark on the open photo, and could mark it a second time.

## Other places that compare paths

| Place | Result |
| --- | --- |
| `Filmstrip.qml`: `isMarked`, `toggleMark`, the cell's `chosen` | By key now |
| `CompareFlow.qml`: `chosen()`, `compareWithOpen()`, `blockedReason()` | By key |
| `CompareFlow.qml:200`, `Main.qml:91`, `95`, `110`, `477`, `895` | As text, but both sides are `viewer.filePath` at two moments, which always has the same form |
| `PhotoGrid.qml:132`, `174`, `302`, `305`, `411` | As text, but both sides come from the grid's own list |
| `Main.qml:70`, `114`, `201`, `208`, `229`, `PhotoGrid.qml:128` | By key already |
| `Filmstrip.qml:36`, the folder of the marks | As text. `viewer.directory` has `/` with a photo open and the native form without one. With a folder open and no photo, marks set in the strip would go on Windows when the next photo opens (note 3) |
| `Main.qml:887`, the folder of the slideshow | As text, with the same two forms. A slideshow started with no photo open would stop at its first photo on Windows, because that looks like another folder (note 4) |
| C++: `CompareController::start()`, the only one that takes the list | By `fs_watch::key`. It drops a photo that is named twice and uses the viewer's spelling |

No other place matters to a person with a photo open.

## Does the test prove it on Windows?

For the mark on the open photo, yes: it failed there before, at exactly this check, and the test hasn't changed since. On Linux both forms are the same, so a green Linux run proves nothing here.

## Notes, none blocking

1. **Two of the three changes aren't tested.** The test right-clicks the third photo, whose path is the strip's own. So it would stay green on Windows with the old line in `CompareFlow.qml`, and with the old `toggleMark`. Three steps would cover them, all on the open photo's cell:
   - Ctrl+click it with nothing marked: one mark.
   - Ctrl+click it after it came along: its mark goes, the other one stays.
   - Right-click it with two marked, then compare: both photos are shown.
2. Correct the comment in `Filmstrip.qml`: on Windows the two forms always differ.
3. `Filmstrip.qml:36` should compare with `pathKey` too. By reading: on Windows, open a folder without a photo, Ctrl+click two photos in the strip, press the key for the next photo. The folder is the same, but its text changes, so the marks go. I didn't check whether the strip is in sight then. Nothing else is lost.
4. `Main.qml:887` is older than this commit and has the same fault, by reading. In `slideshowStep()` the photo that the step leaves is empty then, so the new text of the same folder ends the slideshow. `pathKey` on both sides fixes it. I didn't check whether a slideshow can be started in that state from the window.

## Row that must be as follows

`compare_panes_ui` **on Windows**, at this commit or one that contains it: `photosAreChosenInTheFilmstripToo` and `photosChosenInTheFilmstripStayInSight` green. If the Windows run `qml-choice` of `88c0bd8d` doesn't include `compare_panes_ui`, this verdict has no evidence until another Windows run does. On Linux, the same two rows and `command_routing` green, which loads the whole window.
