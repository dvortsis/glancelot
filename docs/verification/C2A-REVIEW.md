# C2A review

**Verdict: CHANGES REQUIRED** (three blocking points)

| | |
|---|---|
| Pull request | 134, `claude/c2a` |
| Reviewed head | `710584af8b100ede12a9ff79bbf84b3b58667d79` (code `0a27fa2ae49cda62088c863e8263cd5bb4d61393`) |
| Base | `a975192021264ee4a99c8c4a6308ca20db447ac2` (`claude/c1b`, approved) |
| Size | 33 files, +3742 −50 |
| Method | reading only; nothing was built, run or measured |

Read in full: the culling controller, the bar, the chips and glyphs, the close gate, the detached window's key table, every changed line in the other product files, and both test programs. Also read: the parts of `SidecarService` it relies on, the handoff, and the source changes of pull requests 147 and 151. The UI was checked against `application-interface-design`, `design-review` and `component-geometry`, from the source only.

## Blocking

### 1. The rating keys act while the folder tree has the keyboard

The rating commands and `next-unreviewed` have the scope `workspace` (`src/app/command_registry.cpp:148-154`), and `scopeAllows` in `ui/Main.qml:623-631` lets that scope through when `focusRegion` is `"tree"`. The tree and the favorites list claim only navigation and editing keys (`ui/FolderTree.qml:302`, `:649`), so digits and letters reach the window.

Scenario: a click on a folder in the tree leaves the keyboard there. Someone types the beginning of a folder's name, as in a file manager. "2026" gives the photo on the canvas 2 stars, none, 2 stars and then the red label, and a lower-case "p" picks it. With the grid in use, the marks go to every selected photo. Each is written to the sidecar files.

Before this change, 1 was a canvas key and did nothing there. The comment in `scopeAllows` states the rule: "a tree that has focus keeps the canvas and grid keys quiet". Neither the handoff, the queue row, META-05 nor the key decision of December 22 says that rating keys are an exception, and no test covers it.

Fix: in `scopeAllows`, the marks and `next-unreviewed` need `focusRegion !== "tree"`. The bar's buttons don't go through it and keep working. Add a test row: with the tree focused, a digit and P leave `marked` silent and write nothing, both on the canvas and with a selection in the grid. After a click on a folder the keys then stay quiet until the photo or the grid has the keyboard, like the canvas keys today. If they are meant to work there, that needs a recorded decision and a test instead.

### 2. `theNextUnreviewed` in `culling_controller_tests` fails on Windows

`tests/culling_controller_tests.cpp:86` takes the file name with `path.section('/', -1)`. The path comes from `listing->paths`, which `readFolder` fills with `directory_scan::displayPath(file)` (`src/app/culling_controller.cpp:442-444`). On Windows that has backslashes (`src/app/directory_scan.hpp:42-55`), so the whole path is compared with `e.jpg` at line 439. A Linux run can't show it.

Fix: `QFileInfo(path).fileName()`. The product code isn't affected, because `viewer.open()` and `rowOf()` normalize the path. `culling_ui_tests` isn't affected either.

### 3. Of several marks that couldn't be saved, only the last is named

`reportFailures()` in `src/app/culling_controller.cpp` collects failures for a quarter of a second and then sends a notice without `keep`. `ui/CullingBar.qml:67` and `ui/Main.qml:1359` pass it to `showNotice`, which replaces the text on screen and goes by itself after some seconds.

Scenario: keyboard advance is on, and the drive stops taking writes. Ten photos are marked about a second apart. Each failure replaces the notice before it, and at the end the person can read "The mark for j.jpg wasn't saved." and nothing about the other nine. The marks are taken back, so N finds a photo that had none before. A photo that went from 3 stars to 5 is back at 3 and looks reviewed.

Fix: a notice about failed writes stays until it is closed, and later failures join it with a count. `keepNotice` and `joinNotice` in `ui/DeleteFlow.qml` are there for this. Add a test with two failures further apart than the quarter of a second, after which both are still accounted for.

## Not blocking

1. **"Another program saved the sidecar file of …"** and its neighbour (`culling_controller.cpp:550-555`) come once for each photo, and each replaces the last. They name a kept file, so after a selection only one of those names can be read. These marks are saved. The fix for blocking point 3 could take them along.
2. **The advice for contradicting marks shows only on hover** (`ui/CullingBar.qml:192-205`). A screen reader gets it, but someone who uses only the keyboard sees just the sign. The same goes for the name of a label from another program.
3. **Digits in the grid on a French keyboard.** There a digit needs Shift. `marksKey` (`ui/PhotoGrid.qml:418`) sees "Shift+1", so the digit starts a name search instead of rating. The canvas works. PR 147 fixes the cause.
4. **The wait for a large selection** is 20 s and 0.5 s for each photo: about 42 minutes for 5,000 photos before the dialog says that the drive isn't answering. "Close anyway" works from the first second, so nobody is stuck.
5. **A selection of many thousands** is walked on the UI thread, both for a mark and when it is done. Measure it with 20,000 photos.
6. **`onlySidecars` returns before the check of the photo's own revision** (`viewer_controller.cpp:1134`). If the photo changed between its opening and the first look at the folder, and the same report holds a changed sidecar, that change isn't noticed. Rare; testing for it before the return is enough.
7. **Half a label or flag edit:** when only one of the two writes of a mixed selection is taken into the queue, the notice says that nothing was saved.
8. **Handoff:** `ui/SettingsDialog.qml` is missing in the table of files outside the grant.

## Checked, and nothing found

- The mark is taken before the step to the next photo. A second key before the next picture corrects the mark and skips nothing. Marks go by path, so a new order of the folder doesn't move them.
- Late reads don't replace newer marks. A late answer to N is dropped when the shown photo or the grid's cursor has changed.
- A RAW and a JPEG with one sidecar are both read again after a write.
- A failed write takes the mark back, and the window stays open until the notice about it is out.
- Held keys: scan codes, Ctrl or Shift released first, the number pad and a change of window.
- Closing: the dialog after a second, "Close anyway", a second close when the drive doesn't answer, a minimized window, the end of the session, and the order of the destructors.
- Photos that are only online aren't fetched for their rating.
- The parts merged by hand match both parents: `ui/Main.qml`, `ui/DeleteFlow.qml`, `tests/shortcuts_help_tests.cpp`, the C2A block of the registry and `reconcileObservation()`.
- No compile error was found, in the Windows-only code either. There are no fixed sleeps, and deadlines are 15 s or more.
- The bar: targets are 28 px, or 44 px with large controls; labels carry an initial beside the colour; quiet text uses the token that the theme check holds to 4.5:1.

## For the joins

`git merge-tree` of the reviewed head with each:

- **main (`f4e12ffd`), PR 148 (`82f95f95`), PR 151, PR 154:** no conflict.
- **PR 144 (`559dd11a`):** `settings_file.cpp` in two places and `settings_policy.cpp`. Keep `cullingAdvance` and `hiddenItems` in all three. The known-fields string is at v6 there and unchanged here, so the joined one has to stand for both fields.
- **PR 147 (`7c41b04f`):** only the generated catalog conflicts; make it again. The two ways of treating held keys don't disturb each other. The joined head needs a grid test for a rating digit on a French layout.
- **PR 130, 153 and 155:** `src/worker/main.cpp`. **PR 141, 149 and 155:** `CMakeLists.txt`.

## Unverified

- The reviewed code was not built on Linux or Windows; the last green Linux run was of `841c011d`.
- The fault run for 17 rows of the handoff isn't there. Only the aim of the tests was read.
- How it looks: text at 200 %, narrow windows, contrast as drawn, and the focus order.
- What a screen reader says, and signing out of Windows with marks still waiting.
- Any timing, above all with 20,000 photos.
