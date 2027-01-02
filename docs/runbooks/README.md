# Runbooks: checks on real hardware

Some things can't be proved by an automated test: how sharp a pixel is on your screen, what a screen reader says, what happens when you pull out a cable. These runbooks are short lists of steps you follow on your own PC. Nothing in them has been tried on real hardware yet. The expected results come from reading the code, so a difference is worth writing down even if it looks harmless.

## Which runbook

Start at the top. Each runbook puts its most valuable check first, so you can stop early.

| Runbook | Hardware you need | Time | Requirement it checks |
| --- | --- | --- | --- |
| [Explorer, clipboard and Recycle Bin](windows-integration.md) | Any Windows PC | 30 min; the first four checks take 10 | FS-01, META-09, SYS-06, SYS-01 |
| [Exact pixels and display scaling](pixels-and-scaling.md) | Any Windows PC | 15 min | VIEW-04, UX-01 |
| [Clean photos and speed on a real graphics card](photo-quality.md) | Any Windows PC with its normal graphics card | 15 min | VIEW-05, VIEW-07 |
| [Opening photos](decoding.md) | Any Windows PC | 10 min | PERF-04, META-04, SYS-02 |
| [Second monitor](second-monitor.md) | Two monitors; different scaling and refresh rate are best | 15 min, plus 15 min optional | UX-10, VIEW-04, UX-01 |
| [Colours of each monitor](monitor-colours.md) (draft) | A Windows PC and a monitor with a colour profile of its own; two monitors are best | 15 min | COLOR-01 |
| [Storage](storage.md) | A USB stick; a hard disk and a network share if you have them | 10 min with the stick; 10 more each for the disk and the share | PERF-05, NAV-08, FS-01 |
| [Photos that are only in OneDrive](ONEDRIVE.md) | A Windows PC signed in to OneDrive | 10 min | NAV-08 |
| [Text size](text-size.md) | Any Windows PC | 10 min | UX-11 |
| [Trackpad and wheel](trackpad.md) | A laptop trackpad; a mouse with a wheel | 10 min | IN-03 |
| [Keyboards and input methods](keyboards.md) | Any Windows PC; you add keyboard layouts in Windows | 20 min | IN-01 |
| [Install, upgrade and uninstall](INSTALL.md) | A clean Windows 11 virtual machine | 20 min | SYS-04, SYS-01 |
| [Screen reader](screen-reader.md) | A PC with NVDA; a Linux desktop with Orca if you have one | 15 min | UX-11 |

All of them also count towards SYS-05, which asks for checks on physical hardware. The requirements are in [REQUIREMENTS.md](../REQUIREMENTS.md).

High contrast has its own runbook: [E6-HIGH-CONTRAST-RUNBOOK.md](../E6-HIGH-CONTRAST-RUNBOOK.md).

**No such hardware?** Write `not runnable without <hardware>` in the result column, for example `not runnable without a second monitor`. That is a complete answer.

## Prepare once (10 minutes, plus building)

### 1. Start the right build

1. Double-click **Test Glancelot.cmd** in the Glancelot folder. It builds the app, runs the tests and opens it. This can take a while, and the PC should be quiet meanwhile. Don't start it while another build or test is running on this PC.
2. Next time, double-click **Open Last Test Build.cmd**. It opens the same build at once.
3. In Glancelot, press **Ctrl+,** to open Settings, and select **About**.
4. Write down the text beside **Commit**. That is the "Build" in every result table.

This test build keeps its settings apart from your normal ones.

### 2. Make the test files

This makes the folder `C:\GlancelotTest` with 20 numbered pictures and a few deliberately broken files. It changes nothing else, and it stops if the folder already exists. Nothing is downloaded.

1. Open the Start menu, type `PowerShell` and open **Windows PowerShell**.
2. Copy the whole block below, paste it into that window and press **Enter**. If Windows warns that the text has several lines, choose to paste anyway.
3. Wait for "Done." It takes about 10 seconds.

```powershell
$root = 'C:\GlancelotTest'
if (Test-Path $root) { Write-Host "$root already exists. Rename that folder first, then paste this again." } else {
    Add-Type -AssemblyName System.Drawing
    foreach ($name in 'photos', 'pixels', 'broken', 'swap', 'swap-good', 'swap-bad', 'set') { New-Item -ItemType Directory -Path "$root\$name" | Out-Null }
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
    New-TestPhoto "$root\swap\current.jpg" 1
    New-TestPhoto "$root\swap-good\current.jpg" 5
    Set-Content "$root\swap-bad\current.jpg" 'This is text, not a photo.'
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
| `swap`, `swap-good`, `swap-bad` | Files for the check that replaces a photo while it's open |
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

The keys in these runbooks are the defaults on `main` at `ae63f05`. If a key does something else, press **F1** for the current list.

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

## What comes later

These have no runbook yet, because the feature isn't finished: smoothness at 60 and 144 Hz, sleep and wake, and loss of the graphics card (packet F5B).
