# F5A review: PR 82

**Verdict: APPROVED** at `6142da57bc12b92fe011a4e6ea24f50490e2d0ae`; see [Confirmation](#confirmation). The first round, at `005590ec25dd5ffe7fe238ae544989cbe67a5174`, asked for changes: the six findings under "Blocking".

- **Reviewer:** a fresh-context local Opus subagent. I wrote none of this packet.
- **Reviewed:** `git diff ae63f0558cf7a29762f4fbb64b61e964b8cfbe45 005590ec25dd5ffe7fe238ae544989cbe67a5174`: `docs/runbooks/*` and `docs/handoff/F5A-HANDOFF.md`, against the code at that commit.
- **How:** by reading. No build, no app started. The README's PowerShell block was read line by line and run in a scratch folder.

## Blocking

### B-1. Dragging your own photos moves them, and the clean-up deletes them

`storage.md:17` and `:98`; `decoding.md:60` and `:83`.

Both runbooks ask for copies of the user's own photos in `C:\GlancelotTest`, and later delete that folder because "it holds only copies". In Explorer, dragging between folders on the same drive **moves** the files. Dragging is also how these runbooks do nearly everything else. `decoding.md` gives no warning; `storage.md` says "don't move them" but not how that happens. The clean-up would then delete originals.

Proposed, in both places: "Select the photos, press **Ctrl+C**, open the new folder and press **Ctrl+V**. Don't drag them: on the same drive, dragging moves them. Then check that the photos are still in their own folder."

Proposed before each deletion, and in the README's "Clean up" (`README.md:114`): "First check that your own photos are still in their own folder."

### B-2. Cut and paste can move a photo that nobody named

`storage.md:38-42` (check 2, steps 1 to 5).

If step 1 or 2 fails and the user goes on, **Ctrl+X** still works. It takes the current grid selection, else the photo that is open (`ui/TransferFlow.qml`, `onViewCommand`). **Ctrl+V** then moves it to the stick without a question. If Glancelot still shows a folder of the user's, that is an original. No name appears, so the README's rule "if the name isn't the one in the step, press Escape" can't help.

Proposed after step 2: "Check that `photo-11.jpg` is marked, and that the folder shown is `storage`. If not, stop here and note a fail."

### B-3. After a drag from Explorer, the keys go to Explorer

Every drag that is followed by a key:

- `decoding.md:11-12` and `:31-32`
- `windows-integration.md:21-22` and `:76-77`
- `storage.md:21-22`, `:38-39` and `:41-42`
- `screen-reader.md:16-22` and `:57-58`
- `text-size.md:13-19`
- `trackpad.md:13-14`
- `second-monitor.md:17-24` (if the window is already on the main display), `:59-60` and `:86-90`

Dropping a file only opens it (`DropArea` in `ui/Main.qml`). Nothing there makes Glancelot the active window, and Windows leaves Explorer active. **Right**, **G** and **F8** then seem to do nothing, which reads as a fail. Two cases are worse:

- `storage.md:42`: **Ctrl+V** pastes Explorer's own clipboard onto the stick. After the set-up, that is `photo-11.jpg` to `photo-13.jpg`, or the 200 photos. If the user had cut files in Explorer, it moves those.
- `screen-reader.md:22-33` uses only the keyboard. In Explorer, **Delete** can remove the file without Glancelot's question.

This comes from the code and from how Windows normally behaves. I did not try it. The extra click does no harm either way.

Proposed, in the README under "How to run a command without a shortcut": "After you drag a file from Explorer, Explorer still gets the keys. Click the picture in Glancelot once before you press a key." Add "Click the picture once." as its own step in the places above. In `screen-reader.md`, use **Alt+Tab** to Glancelot.

### B-4. Second monitor, check 6: the size doesn't match Windows

`second-monitor.md:91` and `:94`.

Glancelot shows the size after scaling (`DisplayInfo::toVariantMap` uses `QScreen::geometry()`). A 2560 × 1440 monitor at 150% is listed as 1707 × 960. "The right numbers" would be reported as a fail on every monitor that isn't at 100%.

Proposed: "Compare the scale and Hz with Windows. The size is the Windows resolution divided by the scale: 2560 × 1440 at 150% is shown as 1707 × 960."

### B-5. Second monitor, check 7: the folder panel doesn't come back by itself

`second-monitor.md:98-108`.

The folder panel is hidden in a new profile (`tree{}` in `viewer_controller.cpp`). A detached panel shows anyway, but **Recover all panes to controller** doesn't switch it on in the main window (`recoverToController`; `shown.tree` in `ui/Main.qml`). "The folder panel back in the main window" then fails, though the app works as written.

Proposed new first step: "If the folder panel isn't visible in the main window, press **Ctrl+B**." Add to the result: "Move the mouse if the panel is hidden."

### B-6. A maximized window has no corner to drag

`pixels-and-scaling.md:52-53`; the same in `text-size.md:25` and `:59`.

Check 1 maximizes the window and nothing restores it, so check 3 starts maximized. Without Windows' title bar, the app has no edges to drag in that state (the resize `Repeater` in `ui/Main.qml`). In `text-size.md`, check 3 maximizes and check 4 repeats check 1.

Proposed, before each of these steps: "If the window is maximized, restore it first with the button at the top right."

## Not blocking

- **N-1** `text-size.md:44`: "Each question shows its full text" is too strict. In a short window the text of the delete question scrolls by design (`ui/DeleteFlow.qml`). Say "its full text, if needed by scrolling".
- **N-2** `pixels-and-scaling.md:20-25`: moving the mouse shows the bars and the row of small pictures. On a 1920 × 1080 screen at 150% or more they can cover the top left corner. Add "Wait three seconds without moving the mouse" before the screenshot.
- **N-3** `README.md:99` and `storage.md:63`: selecting a command already runs it, and **Enter** in the search box runs the first match. For `storage profile` that is Auto, not SSD. Say "Type part of the name and click the command."
- **N-4** `README.md:47`: the message should only say "Rename that folder first". An older test folder may hold something the user wants.
- **N-5** `decoding.md:46`: on a second try, `swap` holds the text file, so step 1 can't show the number 1. Say: "On a second try, first copy `current.jpg` from `swap-good` back; the number is then 5."
- **N-6** `windows-integration.md:104`: say "open the test photos", so that Glancelot isn't left in a folder of the user's own.
- **N-7** `trackpad.md:36`: after photo 20, Glancelot goes on to the next folder. Add "Drag `photo-01.jpg` in again before check 3."
- **N-8** `storage.md:55`: after the restart, say to open Glancelot with **Open Last Test Build.cmd**.
- **N-9** `windows-integration.md:68`: the edge has the colour of the chosen palette. Say "a coloured edge".

## What I checked

| Question | Result |
| --- | --- |
| PowerShell block, read | One path, `C:\GlancelotTest`, set once; everything it writes is below it. It stops if the folder exists. It doesn't delete, move or download |
| PowerShell block, run | Windows PowerShell 5.1, only the target changed, two folders below my scratch folder: "Done." after 6 seconds, all seven folders and 32 files. A second run refused, and every file kept its checksum. `C:\GlancelotTest` was not created |
| Clean-up steps | Each names a folder that the runbook made. Safe once B-1 is fixed |
| Delete steps | Each names the file and asks to check it. The question shows the name, Cancel has the focus, and one selected file can't take another along unasked |
| No permanent deletion | The Windows code refuses any item that Windows would delete instead of recycle (`preDeleteDecision`). The message in `storage.md:50` is the app's |
| Keys and command names | They match `command_registry.cpp`, apart from what the findings say |
| Messages and labels | Quoted messages match `viewer_controller.cpp`, `DeleteFlow.qml` and `AssetCompanions.qml`. The labels in Settings and under "Displays and workspaces" exist |
| 72-megapixel picture | Refused with the quoted message: the decoder counts four bytes per pixel |
| Not built yet | Dragging out, pasting from Explorer, pinch and HEIC/AVIF/JPEG XL are marked |
| README table | The requirement IDs exist, and each runbook touches what its IDs ask for |
| Privacy and claims | No user name, personal path or web address. No physical result is claimed. NVDA is named as something the user gets themselves, not as a step |

## Unverified

- Nothing was tried in the app, on a second monitor, a USB stick, a share or a trackpad, or with a screen reader.
- The block was run as a script file, not pasted into a window.
- The times are the author's estimates. Names in Windows, Paint and NVDA come from general knowledge.
- `guard` was still pending on this head when I looked.

## Confirmation

By the same reviewer, for `git diff 005590ec25dd5ffe7fe238ae544989cbe67a5174 6142da57bc12b92fe011a4e6ea24f50490e2d0ae`. Only the runbooks and the handoff changed, and the fixes are mechanical wording changes. By reading; nothing was tried in the app.

- **Findings:** B-1 to B-6 and N-1 to N-9 are all in. The step numbers that other steps refer to are still right.
- **The user's own photos:** they're only ever copied, with **Ctrl+C** and **Ctrl+V**, and the user then checks that the originals are still there. The clean-up in `storage.md`, `decoding.md` and the README checks this again before deleting, and stops if one is missing.
- **Cut and paste** (`storage.md`, check 2): file and folder are checked before the cut, and the folder again before the paste. If either drag fails, the check after it stops the user. The path field shows `viewer.directory`, the folder that **Ctrl+V** pastes into.
- **Delete and rename in Glancelot:** each has a selection check first. The user reads the name in the question before confirming a delete. In `text-size.md` and `screen-reader.md` the question is only looked at and closed with **Escape**.
- **Replace** (`decoding.md`, check 3): the folder in Explorer is checked before each paste, and only `current.jpg` is on the clipboard.
- **Deleting folders:** each names a folder that the runbook made, and asks to check the name.
- **PowerShell block:** only the text of the "already exists" message changed. Run again in a folder of my own, with only the target changed: "Done.", seven folders and 32 files. A second run refused and changed no file. `C:\GlancelotTest` was not created.

Not blocking, **N-10** `storage.md:102`: a long share path may not fit in the path field, so its end can be out of sight. The folder name above the grid shows the same thing, and holding the mouse over the field shows the whole path.

`guard` was still pending on this head when I looked.
