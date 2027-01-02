# Final try-out: five jobs, by keyboard, with large text

**You need:** any Windows PC with the release candidate. **Time:** 20 minutes for your part. The browser part at the end needs a Docker server.

**List A** (you): Set up, then Find 1, Find 2, I2, I3, C1, C2, C4, O1, O2 and R4, in this order. **List B** (an agent: [BY-AGENT.md](BY-AGENT.md)): every task. **List C**: the browser part.

**What this checks:** that the five things people do with Glancelot work from the keyboard with text at 200%: find, inspect, compare and cull, organise, recover.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md).

## Rules

- **Don't use the mouse** in Glancelot. Keys, **Tab**, **Shift+Tab**, arrows, **Enter**, **Space** and **Escape** only. Explorer may be used with the mouse.
- A task **passes** if you finish it and see what it says. If you need the mouse, can't find out how, or can't see where you are, it **fails**.
- Each fail gets a **severity**: **P1** can lose or change a photo, or stops the job. **P2** the job is possible only with trouble. **P3** it only annoys. The release needs no open P1 or P2.
- **F1** lists the keys. **Ctrl+Shift+P** finds any command by name.

## Set up (5 minutes, the mouse is allowed)

1. In PowerShell, paste this. It makes a folder of copies and refuses to touch an existing one.

```powershell
$f7 = 'C:\GlancelotTest\f7'
if (Test-Path $f7) { Write-Host "$f7 already exists. Rename it first." } else {
    New-Item -ItemType Directory -Path "$f7\day1", "$f7\day2", "$f7\export" | Out-Null
    Copy-Item C:\GlancelotTest\photos\photo-0*.jpg "$f7\day1"
    Copy-Item C:\GlancelotTest\photos\photo-1*.jpg "$f7\day2"
    Copy-Item C:\GlancelotTest\broken\3-text.jpg "$f7\day2"
    Write-Host 'Done.'
}
```

2. Open Glancelot, press **Ctrl+,**, choose **Appearance** and set **Text size** to **200%**. If 150% is the largest choice, the build is too old: stop and tell the lead.
3. Close Settings. Put the mouse aside.

## Find

| Task | Do this | Pass when |
| --- | --- | --- |
| Find 1 | Press **Ctrl+O** and open `day1\photo-01.jpg`. | The number 1 shows. |
| Find 2 | Press **G**, then **Ctrl+F**, type `07`, and open the photo that is left. Then press **Ctrl+Shift+P** and choose **Clear active filter**. | One match, then the number 7 shows. |
| Find 3 | Press **Ctrl+B** for the folder panel, **Tab** into it, and open `day2` with the arrows and **Enter**. Then go back with **Alt+Left**. | Both folders show, in order. |
| Find 4 | In `day1`, press **Ctrl+Shift+P**, choose **Add current folder to favorites**. Open `day2`, then return to `day1` through the favorite. | You get back with keys only. |
| Find 5 | Find the key for renaming with **F1**. | You read **F2** for **Rename**. |

## Inspect

Open `day1\photo-02.jpg`.

| Task | Do this | Pass when |
| --- | --- | --- |
| I1 | **Ctrl+1**, then **+**, **-** and **F**. | Actual size, larger, smaller, whole photo. |
| I2 | Hold **Z**, then let go. | Actual size while held, then the earlier view. |
| I3 | Press **Ctrl+1**, and **+** until the photo is larger than the window. Move to its bottom right corner with **Shift** and the arrow keys. Then press **F**. | You get there with keys only, the photo stops at its edge, and no other photo comes. A build without the command **Pan left** can't do this: write that down. |
| I4 | Press **I**. Read the size of the photo. Press **I** again. | 3000 × 2000 (or 3,000 by 2,000), and the panel closes. |
| I5 | Press **R** four times. Look at the file in Explorer. | The photo turns all round, and the file's date is unchanged. |

## Compare and cull

Open `day1` in the grid (**G**).

| Task | Do this | Pass when |
| --- | --- | --- |
| C1 | **Home**, **Shift+Right**, then **Alt+C**. Press **Right** and **Left** to change side, **L** to move both or one, then **Escape**. | Two photos side by side, the selected side is visible, and **Escape** returns. |
| C2 | Open `photo-03` and press **3**; **Right**, **X**; **Right**, **P**; **N**. | Stars, rejected and pick show on the photos, and **N** goes to an unmarked one. |
| C3 | Press **Ctrl+Shift+M** and choose the rejected photos with the arrows and **Enter**. Then choose all again. | Only the rejected photo, then all of them. |
| C4 | Press **Ctrl+Backspace** and read the question. **Escape** first; then again and confirm. (From a single photo, the first **Ctrl+Backspace** only opens the grid: press it again.) Afterwards press **Ctrl+Shift+P** and choose **Clear active filter**. In the Recycle Bin, restore the photo and its `.xmp` file. | The question names only the rejected photo and its `.xmp` file. Both come back, and the mark shows again. |

## Organise

Still in `day1`.

| Task | Do this | Pass when |
| --- | --- | --- |
| O1 | If the grid isn't showing, press **G**. Press **Ctrl+Shift+N** and make a folder `keepers`. | It appears in the grid. |
| O2 | Select two photos with **Shift+Right**, press **Ctrl+X**, open `keepers` with **Enter**, press **Ctrl+V** and choose **Move here**. | Both are in `keepers`, gone from `day1`, and marks are kept. |
| O3 | Press **F2** and rename one of them. | The new name shows, in Explorer too. |
| O4 | Select both with **Ctrl+A**, press **Ctrl+Shift+E** and save a list in `f7\export`. | A file that names the two photos. |
| O5 | Press **Ctrl+C** on one. In Explorer, paste it into `f7\export`. | A copy there, the original stays. |

## Recover

| Task | Do this | Pass when |
| --- | --- | --- |
| R1 | Open `day2`, go to `3-text.jpg`, then press **Right**. | A clear message, then the next photo. |
| R2 | With `day2` open, rename `day2` to `day2-gone` in Explorer. Press **Right** a few times. Rename it back and press **F5**. If Explorer refuses the rename, write that down. | A message that says what helps, then the photos again, without restarting. |
| R3 | Delete one photo in `keepers` with **Delete** and confirm. Restore it from the Recycle Bin, with its `.xmp` file if one went with it. | The file is back and shows. |
| R4 | Press **Ctrl+Shift+P**, choose **New tab**, and open another folder there. Press **Ctrl+Shift+Esc**, choose `glancelot.exe` and **End task**. Start Glancelot again from the Start menu. | Both tabs come back by themselves. |

Then **R5**: **End task** once more, and this time start Glancelot by opening a photo: in Explorer, right-click it and choose **Open with > Glancelot**.

**Pass when:** the photo opens, and a notice "Glancelot closed unexpectedly while 2 tabs were open." has a **Restore** button that you can reach with **Tab**. It brings the tabs back beside the photo.

## In the browser (extra, Docker only)

Only with a Docker server that runs Glancelot as in [DOCKER.md](../DOCKER.md), with copies of test photos as its photo folder. The photo folder is read-only there, so do Find 2, Find 3, Find 5, I1, I2, I4 and C1 only, by keyboard, with 200% text. Keys that your browser keeps for itself, such as **Ctrl+N**, are a finding only if no other key does the job. No server? Mark **I don't have that**.

## Clean up

Set **Text size** back. Delete `C:\GlancelotTest\f7`. Check the name first.

## Results

Commit from **Settings > About** (the SHA): ______________________   Date: __________

| Task | Pass | Fail | I don't have that | Severity (P1, P2, P3) | Finding ID | What happened |
| --- | --- | --- | --- | --- | --- | --- |
| Find 1 | ☐ | ☐ | ☐ | | | |
| Find 2 | ☐ | ☐ | ☐ | | | |
| Find 3 | ☐ | ☐ | ☐ | | | |
| Find 4 | ☐ | ☐ | ☐ | | | |
| Find 5 | ☐ | ☐ | ☐ | | | |
| I1 | ☐ | ☐ | ☐ | | | |
| I2 | ☐ | ☐ | ☐ | | | |
| I3 | ☐ | ☐ | ☐ | | | |
| I4 | ☐ | ☐ | ☐ | | | |
| I5 | ☐ | ☐ | ☐ | | | |
| C1 | ☐ | ☐ | ☐ | | | |
| C2 | ☐ | ☐ | ☐ | | | |
| C3 | ☐ | ☐ | ☐ | | | |
| C4 | ☐ | ☐ | ☐ | | | |
| O1 | ☐ | ☐ | ☐ | | | |
| O2 | ☐ | ☐ | ☐ | | | |
| O3 | ☐ | ☐ | ☐ | | | |
| O4 | ☐ | ☐ | ☐ | | | |
| O5 | ☐ | ☐ | ☐ | | | |
| R1 | ☐ | ☐ | ☐ | | | |
| R2 | ☐ | ☐ | ☐ | | | |
| R3 | ☐ | ☐ | ☐ | | | |
| R4 | ☐ | ☐ | ☐ | | | |
| R5 | ☐ | ☐ | ☐ | | | |
| Browser: Find 2, 3, 5, I1, I2, I4, C1 | ☐ | ☐ | ☐ | | | |
