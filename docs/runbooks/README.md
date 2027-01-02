# Runbooks: checks on real hardware

Some things can't be proved by an automated test: how sharp a pixel is on your screen, what a screen reader says, what happens when you pull out a cable. These runbooks are short lists of steps you follow on your own PC. Nothing in them has been tried on real hardware yet. The expected results come from reading the code, so a difference is worth writing down even if it looks harmless.

## The checklist for the release candidate

The checks are sorted into three lists:

- **List A: you, before 1.0.** What can lose photos, or needs a real graphics card, monitor, drive, ear or your own account. **About 3 hours** (178 minutes) with all the hardware, about 2 hours without a second monitor, a colour profile, a screen reader and OneDrive.
- **List B: an agent, before 1.0,** on the desktop of the Windows test machine, with the release candidate. Nothing for you to do except start that machine. The steps are in [BY-AGENT.md](BY-AGENT.md).
- **List C: good to have.** About 2 hours more, whenever you like.

The times are estimates for a person; nobody has run any of this yet. In each runbook a line under a heading says which list it is in.

### List A: you

Do it top to bottom. Stop at any row; the next time go on there. A row that says "if you have it" is done at once when you don't: tick **I don't have that**.

| # | Check | You need | Time | Pass | Fail | I don't have that |
| --- | --- | --- | --- | --- | --- | --- |
| A1 | Install the release candidate, "Prepare once" below, and "Clean up" at the very end | Any PC | 15 min | ☐ | ☐ | ☐ |
| A2 | One sitting with your graphics card: [exact pixels](pixels-and-scaling.md) check 1 at your own scale, [photos and speed](photo-quality.md) checks 1 to 3, [smoothness](frame-pacing.md) | Your graphics card | 33 min | ☐ | ☐ | ☐ |
| A3 | [Photos from your own camera](decoding.md), check 1 | Copies of a few | 5 min | ☐ | ☐ | ☐ |
| A4 | [Graphics driver restart, comparison, sleep and lock](graphics-driver.md), checks 1 to 3 (save your work first) | Your graphics card | 20 min | ☐ | ☐ | ☐ |
| A5 | One sitting with a stick: [storage](storage.md) checks 1, 2, 6 and 7: pulled drive, move and delete, marks | A USB stick you can spare | 30 min | ☐ | ☐ | ☐ |
| A6 | [Second monitor](second-monitor.md), part A | Two monitors (if you have them) | 15 min | ☐ | ☐ | ☐ |
| A7 | [Colours of each monitor](monitor-colours.md) | A monitor with a colour profile (if you have one). For check 7 also a second PC, and Windows Pro on yours | 20 min | ☐ | ☐ | ☐ |
| A8 | [Screen reader](screen-reader.md), checks 1, 2 and 7: what you hear | NVDA, free (if you have it) | 10 min | ☐ | ☐ | ☐ |
| A9 | [Final try-out](F7-UX-RETEST.md), your ten tasks by keyboard | Any PC | 20 min | ☐ | ☐ | ☐ |
| A10 | [Photos that are only in OneDrive](ONEDRIVE.md) | OneDrive (if you have it) | 10 min | ☐ | ☐ | ☐ |

Together 178 minutes.

### List B: an agent on the test machine

| # | Check | Time |
| --- | --- | --- |
| B1 | [Install, upgrade and uninstall](INSTALL.md), on a clean Windows | 20 min |
| B2 | [Exact pixels](pixels-and-scaling.md) checks 2 to 4, [sharp or smooth pixels](photo-quality.md) check 4 | 12 min |
| B3 | [No helper program stays behind](decoding.md), check 2, and a photo replaced while it's open | 5 min |
| B4 | [Explorer, clipboard and Recycle Bin](windows-integration.md), checks 1 to 8 and 10 | 28 min |
| B5 | [Opening photos from Explorer](opening-from-explorer.md) | 15 min |
| B6 | [Keyboard layouts, input method, held keys](keyboards.md) | 20 min |
| B7 | [Text size](text-size.md) | 10 min |
| B8 | [High contrast](../E6-HIGH-CONTRAST-RUNBOOK.md), Windows | 15 min |
| B9 | [Screen reader](screen-reader.md) checks 3 to 6: the names that a screen reader would get | 8 min |
| B10 | [FAT32 and exFAT](storage.md), check 5, on a virtual disk | 20 min |
| B11 | [Sign out while marks are saved](windows-integration.md#9-sign-out-while-marks-are-being-saved), check 9 | 10 min |
| B12 | [Final try-out](F7-UX-RETEST.md), every task | 45 min |

Together 208 minutes by a person's estimate. How long an agent takes isn't known.

### List C: good to have

| # | Check | You need | Time | Pass | Fail | I don't have that |
| --- | --- | --- | --- | --- | --- | --- |
| C1 | [Storage](storage.md), checks 3 and 4, and step 4 of check 7 | A hard disk, a network share, a slow stick | 25 min | ☐ | ☐ | ☐ |
| C2 | [Second monitor](second-monitor.md), part B | Two monitors | 15 min | ☐ | ☐ | ☐ |
| C3 | [Graphics driver](graphics-driver.md), checks 4 to 8: the message, driver off, dock, remote desktop, HDR | As each says | 30 min | ☐ | ☐ | ☐ |
| C4 | [Trackpad](trackpad.md) | A laptop trackpad | 10 min | ☐ | ☐ | ☐ |
| C5 | [The map in your browser](windows-integration.md#11-the-map-in-your-browser) (check 11) | A photo with a location | 5 min | ☐ | ☐ | ☐ |
| C6 | [High contrast](../E6-HIGH-CONTRAST-RUNBOOK.md) and [screen reader](screen-reader.md), Linux parts | A Linux desktop | 20 min | ☐ | ☐ | ☐ |
| C7 | [Final try-out](F7-UX-RETEST.md#in-the-browser-extra-docker-only), in the browser | A Docker server | 15 min | ☐ | ☐ | ☐ |

Together 120 minutes.

Lists A and C also count towards SYS-05, which asks for checks on physical hardware. A virtual machine is not physical hardware, so list B doesn't count there. The requirements are in [REQUIREMENTS.md](../REQUIREMENTS.md).

**No such hardware?** Write `not runnable without <hardware>` in the result column of the runbook, for example `not runnable without a second monitor`. That is a complete answer, and it is what **I don't have that** means above.

## Which build

Use the release candidate. The lead gives you its installer, as in [Install, upgrade and uninstall](INSTALL.md); install it on your PC too, and start it from the Start menu. The installer isn't signed: if Windows shows "Windows protected your PC", select **More info** and then **Run anyway**. Write the text beside **Commit** (**Ctrl+,**, **About**) in every result table. No building is needed. The portable version keeps its settings in the same place as the installed one.

## Prepare once (10 minutes)

### 1. The build

Install the release candidate as above. Only if you have the source instead: double-click **Test Glancelot.cmd** in its folder (it builds, tests and opens the app, which takes long), and **Open Last Test Build.cmd** next time. That window keeps its own settings, so don't use it for [opening from Explorer](opening-from-explorer.md).

Then keep your own settings safe. The installed Glancelot uses them, and some checks reset shortcuts and screen settings:

1. Close Glancelot.
2. In Explorer's address bar type `%LOCALAPPDATA%` and press **Enter**.
3. If there is a folder `Glancelot`, copy it (**Ctrl+C**, **Ctrl+V** in the same place) and name the copy `Glancelot-before-checks`.

### 2. Make the test files

This makes the folder `C:\GlancelotTest` with 20 numbered pictures and a few deliberately broken files. It changes nothing else, and it stops if the folder already exists. Nothing is downloaded.

1. Open the Start menu, type `PowerShell` and open **Windows PowerShell**.
2. Copy the whole block below, paste it into that window and press **Enter**. If Windows warns that the text has several lines, choose to paste anyway.
3. Wait for "Done." It takes about 10 seconds.

```powershell
$root = 'C:\GlancelotTest'
if (Test-Path $root) { Write-Host "$root already exists. Rename that folder first, then paste this again." } else {
    Add-Type -AssemblyName System.Drawing
    foreach ($name in 'photos', 'pixels', 'broken', 'set') { New-Item -ItemType Directory -Path "$root\$name" | Out-Null }
    function New-TestPhoto([string]$File, [int]$Number) {
        $bitmap = New-Object System.Drawing.Bitmap 3000, 2000
        $canvas = [System.Drawing.Graphics]::FromImage($bitmap)
        $canvas.Clear([System.Drawing.Color]::FromArgb(40 + $Number * 37 % 120, 40 + $Number * 61 % 120, 40 + $Number * 89 % 120))
        $font = New-Object System.Drawing.Font 'Arial', 900, ([System.Drawing.FontStyle]::Bold), ([System.Drawing.GraphicsUnit]::Pixel)
        $canvas.DrawString("$Number", $font, [System.Drawing.Brushes]::White, 700, 450)
        $bitmap.Save($File, [System.Drawing.Imaging.ImageFormat]::Jpeg)
        $font.Dispose(); $canvas.Dispose(); $bitmap.Dispose()
    }
    foreach ($n in 1..20) { New-TestPhoto ('{0}\photos\photo-{1:00}.jpg' -f $root, $n) $n }
    New-TestPhoto "$root\set\photo-21.jpg" 21
    Set-Content "$root\set\photo-21.xmp" 'A test file that belongs to photo-21.jpg.'
    $grid = New-Object System.Drawing.Bitmap 800, 600
    foreach ($y in 0..599) { foreach ($x in 0..799) {
        $edge = $x -eq 0 -or $y -eq 0 -or $x -eq 799 -or $y -eq 599
        $grid.SetPixel($x, $y, $(if ($edge) { [System.Drawing.Color]::Red } elseif (($x + $y) % 2) { [System.Drawing.Color]::White } else { [System.Drawing.Color]::Black }))
    } }
    $grid.Save("$root\pixels\grid-800x600.png", [System.Drawing.Imaging.ImageFormat]::Png); $grid.Dispose()
    Copy-Item "$root\photos\photo-01.jpg" "$root\broken\1-good.jpg"
    New-Item -ItemType File -Path "$root\broken\2-empty.jpg" | Out-Null
    Set-Content "$root\broken\3-text.jpg" 'This is text, not a photo.'
    $bytes = [System.IO.File]::ReadAllBytes("$root\photos\photo-02.jpg")
    [System.IO.File]::WriteAllBytes("$root\broken\4-cut-short.jpg", $bytes[0..([int]($bytes.Length / 3))])
    $large = New-Object System.Drawing.Bitmap 9000, 8000, ([System.Drawing.Imaging.PixelFormat]::Format1bppIndexed)
    $large.Save("$root\broken\5-too-large.png", [System.Drawing.Imaging.ImageFormat]::Png); $large.Dispose()
    Copy-Item "$root\photos\photo-06.jpg" "$root\broken\6-good.jpg"
    Write-Host "Done. The test files are in $root."
}
```

| Folder | What is in it |
| --- | --- |
| `photos` | 20 pictures. The large number in a picture is the number in its name |
| `pixels` | One picture of 800 × 600 pixels: black and white dots of one pixel, with a red edge |
| `broken` | Two good pictures with four files between them that can't be opened |
| `set` | A picture and an `.xmp` file with the same name, as photo editors make them |

## Rules that protect your photos

- **Use only the test files or copies.** Never use your originals for a step that deletes, moves, renames or replaces a file.
- Such a step always names a folder that you make for it. If the name on the screen isn't the one in the step, press **Escape** and stop.
- **To copy in Explorer:** select the files, press **Ctrl+C**, open the other folder and press **Ctrl+V**. Don't drag files from one folder to another: on the same drive, dragging moves them.
- Where a runbook asks for photos of your own, it has you copy them into a test folder in this way, and then check that the originals are still in their place.
- Before you delete, cut, move or rename in Glancelot, check that exactly the named file is selected. If it isn't, stop there and note a fail.

## After you drag a file into Glancelot

After you drag a file from Explorer, Explorer still gets the keys. Click the picture in Glancelot once before you press a key. If a message shows instead of a picture, click the empty area beside it.

## How to run a command without a shortcut

Some commands have no key. Press **Ctrl+Shift+P**, type part of the name and click the command.

The keys in these runbooks are the defaults of the release candidate. If a key does something else, press **F1** for the current list.

## Write down the result

Fill in the table at the end of each runbook, or tell the lead session what you saw.

- **Result:** `pass`, `fail` or `not runnable without <hardware>`. Leave no cell in this column empty.
- **What you saw:** needed for a fail. Write the exact message, the step number and whether it happens again on a second try. A screenshot of the test files helps.
- **Finding ID:** the lead fills this in for each fail.
- This repository is public. Leave out names, folder names of your own, server names and serial numbers.

## Clean up

Do this when you've finished all runbooks.

1. If you copied photos of your own: open the folder that your photos came from and check that they're still there. If one is missing, stop: delete nothing, and move it back first.
2. Open `C:\GlancelotTest` and check that it holds nothing you want to keep.
3. Delete the folder `C:\GlancelotTest` in Explorer. Check the name first.
4. Put your settings back: close Glancelot, open `%LOCALAPPDATA%`, delete the folder `Glancelot` and rename `Glancelot-before-checks` to `Glancelot`. Check both names first. No copy there? Leave the folder as it is.
