# Runbooks: checks on real hardware

Some things can't be proved by an automated test: how sharp a pixel is on your screen, what a screen reader says, what happens when you pull out a cable. These runbooks are short lists of steps you follow on your own PC. Nothing in them has been tried on real hardware yet. The expected results come from reading the code, so a difference is worth writing down even if it looks harmless.

## The checklist for the release candidate

The checks are sorted into three lists:

- **List A: you, before 1.0.** What can lose photos, or needs a real graphics card, monitor, drive, ear or your own account. **About 2 hours and 20 minutes** (137 minutes) with all the hardware, **about 1 hour and a half** (91 minutes) without a second monitor, a colour profile, a screen reader and OneDrive.
- **List B: an agent, before 1.0,** on the desktop of the Windows test machine, with the release candidate. Nothing for you to do except start that machine. The steps are in [BY-AGENT.md](BY-AGENT.md).
- **List C: good to have.** About 2 hours more, whenever you like.

The times are estimates for a person; nobody has run any of this yet. In each runbook a line under a heading says which list it is in.

Some numbers are missing in the runbooks, such as check 3 in one of them. Those checks are done by an automated test now.

### List A: you

**For the lead, before this list goes to the user:** the release candidate has text at 200% (pull request 193) and moving a zoomed photo with the keyboard (pull request 210). The list "proven by tests" in [BY-AGENT.md](BY-AGENT.md#proven-by-tests) has been checked against the release candidate's Windows log.

Do it top to bottom. Stop at any row; the next time go on there. A row that says "if you have it" is done at once when you don't: tick **I don't have that**. The ticks here are enough. Write something down only where a step asks for it, or where you saw something else than the runbook says.

Your build, the text beside **Commit** (**Ctrl+,**, **About**): ______________________

| # | Check | You need | Time | Pass | Fail | I don't have that |
| --- | --- | --- | --- | --- | --- | --- |
| A1 | "Prepare once" below, and "Clean up" at the very end | Any PC | 15 min | ☐ | ☐ | ☐ |
| A2 | One sitting with your graphics card: [photos and speed](photo-quality.md) checks 1 and 2, then [smoothness](frame-pacing.md) checks 1 and 2. Only if you have no second monitor, also [exact pixels](pixels-and-scaling.md) check 1 (3 minutes more) | Your graphics card | 16 min | ☐ | ☐ | ☐ |
| A3 | [Photos from your own camera](decoding.md) check 1, then [hold Next](frame-pacing.md#3-hold-next) with the same photos | Copies of about 30 | 7 min | ☐ | ☐ | ☐ |
| A4 | [Graphics driver restart, sleep and lock](graphics-driver.md), checks 1 and 3 (save your work first) | Your graphics card | 15 min | ☐ | ☐ | ☐ |
| A5 | One sitting with a stick: [storage](storage.md) checks 1, 2 and 6: pulled drive, delete, marks | A USB stick you can spare, with 1 GB free | 25 min | ☐ | ☐ | ☐ |
| A6 | [Second monitor](second-monitor.md), part A | Two monitors (if you have them) | 15 min | ☐ | ☐ | ☐ |
| A7 | [Colours of each monitor](monitor-colours.md), checks 1, 2, 3, 5 and 6 | A monitor with a colour profile (if you have one) | 18 min | ☐ | ☐ | ☐ |
| A8 | [Screen reader](screen-reader.md), check 1: what you hear | NVDA, free (if you have it) | 4 min | ☐ | ☐ | ☐ |
| A9 | [Final try-out](F7-UX-RETEST.md), your five tasks by keyboard | Any PC | 10 min | ☐ | ☐ | ☐ |
| A10 | [Photos that are only in OneDrive](ONEDRIVE.md) | OneDrive (if you have it) | 12 min | ☐ | ☐ | ☐ |

Together 137 minutes. Without the hardware of A6, A7, A8 and A10 it is 91 minutes, with the 3 minutes more in A2.

### List B: an agent on the test machine

| # | Check | Time |
| --- | --- | --- |
| B1 | [Install, upgrade and uninstall](INSTALL.md), on a clean Windows | 20 min |
| B2 | [Exact pixels](pixels-and-scaling.md) checks 2 to 4, [sharp or smooth pixels](photo-quality.md) check 4 | 12 min |
| B3 | [No helper program stays behind](decoding.md), check 2, a photo replaced while it's open, and a still photo that costs nothing | 7 min |
| B4 | [Explorer, clipboard and Recycle Bin](windows-integration.md), checks 1 to 8 and 10 | 28 min |
| B5 | [Opening photos from Explorer](opening-from-explorer.md) | 15 min |
| B6 | [Keyboard layouts, input method, held keys](keyboards.md) | 20 min |
| B7 | [Text size](text-size.md) | 10 min |
| B8 | [High contrast](../E6-HIGH-CONTRAST-RUNBOOK.md), Windows | 15 min |
| B9 | [Screen reader](screen-reader.md) checks 2 to 7: the names and messages that a screen reader would get | 12 min |
| B10 | [FAT32 and exFAT](storage.md), check 5, on a virtual disk | 20 min |
| B11 | [Sign out while marks are saved](windows-integration.md#9-sign-out-while-marks-are-being-saved), check 9 | 10 min |
| B12 | [Final try-out](F7-UX-RETEST.md), every task | 45 min |
| B13 | [Another colour profile](monitor-colours.md#4-another-profile-while-the-photo-is-shown), and a remote desktop session: [colours](monitor-colours.md#7-a-remote-desktop-session) and [graphics](graphics-driver.md#7-remote-desktop) | 20 min |

Together 234 minutes by a person's estimate. How long an agent takes isn't known.

### List C: good to have

| # | Check | You need | Time | Pass | Fail | I don't have that |
| --- | --- | --- | --- | --- | --- | --- |
| C1 | [Storage](storage.md), checks 3, 4 and 7 | A hard disk, a network share, a slow stick | 25 min | ☐ | ☐ | ☐ |
| C2 | [Second monitor](second-monitor.md), part B | Two monitors | 15 min | ☐ | ☐ | ☐ |
| C3 | [Graphics driver](graphics-driver.md), checks 4, 5, 6 and 8: the message, driver off, dock, HDR | As each says | 25 min | ☐ | ☐ | ☐ |
| C4 | [Trackpad](trackpad.md) | A laptop trackpad | 10 min | ☐ | ☐ | ☐ |
| C5 | [The map in your browser](windows-integration.md#11-the-map-in-your-browser) (check 11) | A photo with a location | 5 min | ☐ | ☐ | ☐ |
| C6 | [High contrast](../E6-HIGH-CONTRAST-RUNBOOK.md) and [screen reader](screen-reader.md), Linux parts | A Linux desktop | 20 min | ☐ | ☐ | ☐ |
| C7 | [Final try-out](F7-UX-RETEST.md#in-the-browser-extra-docker-only), in the browser | A Docker server | 15 min | ☐ | ☐ | ☐ |

Together 115 minutes.

Lists A and C also count towards SYS-05, which asks for checks on physical hardware. A virtual machine is not physical hardware, so list B doesn't count there. The requirements are in [REQUIREMENTS.md](../REQUIREMENTS.md).

**No such hardware?** Tick **I don't have that**, or write `not runnable without <hardware>` in the result column of the runbook, for example `not runnable without a second monitor`. That is a complete answer.

## Prepare once (10 minutes)

Do the three parts in this order. The copy of your settings comes first, because the installer offers to start the new Glancelot, and that one may already change them.

### 1. Keep your own settings safe

Some checks reset shortcuts and screen settings. With a copy you get yours back afterwards.

1. Close Glancelot, if it is open.
2. In Explorer's address bar type `%LOCALAPPDATA%` and press **Enter**.
3. Is there already a folder `Glancelot-before-checks`? Then the copy is made: go on with part 2, and change nothing here.
4. Is there a folder `Glancelot`? Select it and press **Ctrl+C**, then **Ctrl+V**. Explorer makes a copy in the same place.
5. Rename the copy, not the original, to `Glancelot-before-checks`.

If there is no folder `Glancelot`, you have no settings yet, and there is nothing to copy.

### 2. Install the release candidate

The lead gives you a folder with the installer `Glancelot-windows-x86_64-setup.exe` and a small file `SHA256SUMS`. With that file you check that the installer is the right one.

1. Open the folder in Explorer, right-click an empty area and select **Open in Terminal**.
2. Type `Get-FileHash *.exe | Format-List` and press **Enter**.
3. Open `SHA256SUMS` in Notepad. Find the line with the installer's name, and compare the long row of letters and digits with the one beside **Hash**. Capitals don't matter.

**You should see:** the same row twice. If they differ, stop, don't start the installer, and tell the lead.

4. Double-click `Glancelot-windows-x86_64-setup.exe`.
5. The installer isn't signed. If Windows shows "Windows protected your PC", select **More info** and then **Run anyway**.
6. Follow the installer. It doesn't ask for an administrator's password.

**If Windows offers no Run anyway, stop and tell the lead.** Change nothing in Windows Security, and don't switch any protection off.

From now on start Glancelot from the Start menu. No building is needed.

### 3. Make the test files

This makes the folder `C:\GlancelotTest` with everything that the checks need: numbered pictures, a few deliberately broken files, six very large pictures and a folder with 1,500 copies. It needs up to 2 GB. It changes nothing else, and it stops if the folder already exists. Nothing is downloaded.

1. Open the Start menu, type `PowerShell` and open **Windows PowerShell**.
2. Copy the whole block below, paste it into that window and press **Enter**. If Windows warns that the text has several lines, choose to paste anyway.
3. Wait for "Done." It can take a few minutes. Keep the window open for A2.

If it stops with a red message, tell the lead what it says. To begin again with fresh files, rename the folder `C:\GlancelotTest` and paste the block once more.

```powershell
$root = 'C:\GlancelotTest'
if (Test-Path $root) { Write-Host "$root already exists. Rename that folder first, then paste this again." } else {
    Add-Type -AssemblyName System.Drawing
    foreach ($name in 'photos', 'pixels', 'broken', 'set', 'rings', 'own', 'many-marks', 'reader-test', 'f7\day1', 'f7\day2', 'f7\export') { New-Item -ItemType Directory -Path "$root\$name" | Out-Null }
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
    Copy-Item "$root\photos\photo-0[1-3].jpg" "$root\reader-test"
    Copy-Item "$root\photos\photo-0*.jpg" "$root\f7\day1"
    Copy-Item "$root\photos\photo-1*.jpg" "$root\f7\day2"
    Copy-Item "$root\broken\3-text.jpg" "$root\f7\day2"
    Write-Host 'Now the 1,500 copies.'
    foreach ($n in 1..1500) { Copy-Item "$root\photos\photo-0$(1 + $n % 6).jpg" ('{0}\many-marks\mark-{1:0000}.jpg' -f $root, $n) }
    Write-Host 'Now the six large pictures.'
    Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System; using System.Drawing; using System.Drawing.Imaging; using System.Runtime.InteropServices;
public static class Rings { public static void Save(string file, int number) {
    const int w = 8192, h = 5464;
    using (var image = new Bitmap(w, h, PixelFormat.Format24bppRgb)) {
        var data = image.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.WriteOnly, image.PixelFormat);
        var row = new byte[data.Stride];
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                double dx = x - w / 2, dy = y - h / 2;
                byte v = (byte)(127.5 + 127.5 * Math.Cos(Math.PI * (dx * dx + dy * dy) / w + number));
                row[x * 3] = v; row[x * 3 + 1] = v; row[x * 3 + 2] = v;
            }
            Marshal.Copy(row, 0, new IntPtr(data.Scan0.ToInt64() + (long)y * data.Stride), data.Stride);
        }
        image.UnlockBits(data); image.Save(file, ImageFormat.Png);
    } } }
'@
    foreach ($n in 1..6) { [Rings]::Save("$root\rings\rings-$n.png", $n) }
    Write-Host "Done. The test files are in $root."
}
```

| Folder | What is in it |
| --- | --- |
| `photos` | 20 pictures. The large number in a picture is the number in its name |
| `pixels` | One picture of 800 × 600 pixels: black and white dots of one pixel, with a red edge |
| `broken` | Two good pictures with four files between them that can't be opened |
| `set` | A picture and an `.xmp` file with the same name, as photo editors make them |
| `rings` | Six pictures of 45 megapixels with fine rings, about 1 GB at most |
| `own` | Empty. Copies of your own photos go here |
| `many-marks` | 1,500 copies of the numbered pictures |
| `reader-test` | Three copies, for the screen reader |
| `f7` | Copies in `day1` and `day2` for the final try-out, and an empty folder `export` |

## Rules that protect your photos

- **Use only the test files or copies.** Never use your originals for a step that deletes, moves, renames or replaces a file.
- Such a step always names a folder that was made for it. If the name on the screen isn't the one in the step, press **Escape** and stop.
- **To copy in Explorer:** select the files, press **Ctrl+C**, open the other folder and press **Ctrl+V**. Don't drag files from one folder to another: on the same drive, dragging moves them.
- Where a runbook asks for photos of your own, it has you copy them into a test folder in this way, and then check that the originals are still in their place.
- Before you delete, cut, move or rename in Glancelot, check that exactly the named file is selected. If it isn't, stop there and note a fail.

## After you drag a file into Glancelot

After you drag a file from Explorer, Explorer still gets the keys. Click the picture in Glancelot once before you press a key. If a message shows instead of a picture, click the empty area beside it.

## How to run a command without a shortcut

Some commands have no key. Press **Ctrl+Shift+P**, type part of the name and click the command.

The keys in these runbooks are the defaults of the release candidate. If a key does something else, press **F1** for the current list.

## Write down the result

**List A and C:** tick the row in the checklist above, or tell the lead session. Use the table at the end of a runbook only for what differed, and for numbers and words that a step asks you to write down. **List B:** the agent fills in every table.

- **Result:** `pass`, `fail` or `not runnable without <hardware>`.
- **What you saw:** needed for a fail. Write the exact message, the step number and whether it happens again on a second try. A screenshot of the test files helps.
- **Finding ID:** the lead fills this in for each fail.
- This repository is public. Leave out names, folder names of your own, server names and serial numbers.

## Clean up

Do this when you've finished all runbooks.

1. If you copied photos of your own: open the folder that your photos came from and check that they're still there. If one is missing, stop: delete nothing, and move it back first.
2. Open `C:\GlancelotTest` and check that it holds nothing you want to keep.
3. Delete the folder `C:\GlancelotTest` in Explorer. Check the name first.
4. Put your settings back. Close Glancelot, open `%LOCALAPPDATA%`, rename the folder `Glancelot` to `Glancelot-from-checks`, and rename `Glancelot-before-checks` to `Glancelot`. Delete nothing here. If you used Glancelot for your own photos since the checks began, leave both folders as they are and tell the lead.

No folder `Glancelot-before-checks` there? Then leave the folder `Glancelot` as it is. Is there already a `Glancelot-from-checks` from an earlier time? Then put a 2 behind the new name.
