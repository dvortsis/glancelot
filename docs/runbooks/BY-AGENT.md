# List B: the checks an agent does on the Windows test machine

This file is for an agent, not for the user. The steps themselves are in the runbooks; here is how to do them without a person, what to look at and how to prove it. The list and the order are in the [README](README.md).

## Before you start

- **Only on the Windows test machine, never on the user's PC.** The user starts it and says that it's ready. One run at a time; check that no job or build runs.
- You need the machine's **interactive desktop**. A remote shell without a desktop can't do these checks.
- The release candidate, installed as in [INSTALL.md](INSTALL.md). Write down the text beside **Commit** (**Ctrl+,**, **About**).
- Do "Prepare once" of the [README](README.md). Every step that writes, moves or deletes works inside `C:\GlancelotTest`.
- **Download nothing without the user's yes.** Some input methods and language packs are downloads.
- An agent may not be able to click the Windows permission question (UAC). Where a step needs an administrator, start from an elevated PowerShell. If you can't, write `not proven: needs an administrator`.
- Keys that a program sends are not a physical keyboard. Write "keys sent by software" beside every keyboard result.
- A virtual machine is not physical hardware. Never record a result from here as physical.

## How to prove a result

- **Files:** list them with their hashes before and after, and compare. This only reads:

```powershell
function Get-Snapshot([string]$Folder) { Get-ChildItem -LiteralPath $Folder -Recurse -File | Get-FileHash | ForEach-Object { '{0}  {1}' -f $_.Hash, $_.Path } }
Get-Snapshot 'C:\GlancelotTest'
```

- **Screen:** one screenshot for each "You should see".
- **Names and messages:** the text from Windows UI Automation, which is what a screen reader gets.
- A step that you couldn't do or see is `not proven`, never `pass`. Say why. The lead decides whether it goes to the user.

Keep the screenshots out of the repository. Commit a short summary under `docs/verification/F5B/` (F7: its own result table), with the commit, one line for each check and no machine, user or network names.

## B1. Install, upgrade and uninstall

- **Set up:** a Windows that never had Glancelot or developer tools, or a snapshot of one. Without it, write `not proven: no clean Windows`.
- **Do:** all of [INSTALL.md](INSTALL.md).
- **Look at:** the SmartScreen words, Installed apps, "Open with", `%LOCALAPPDATA%`.
- **Proof:** `Get-FileHash` beside `SHA256SUMS`; a snapshot of the photo folder before the install and after each uninstall, which must be the same.
- **Put back:** restore the snapshot, or uninstall.

## B2. Pixels at other scales

- **Set up:** [pixels-and-scaling.md](pixels-and-scaling.md). Write down the Scale.
- **Do:** checks 2 to 4 there. Then check 4 of [photo-quality.md](photo-quality.md), without `Test-Speed`: drag `photo-01.jpg` onto Glancelot instead, and close and start Glancelot normally where it says to run it again.
- **Look at:** in a screenshot of the screen, single black and white dots and a red edge.
- **Proof:** for each scale, the pixel columns of the left and right red edge, read from the screenshot (difference 799).
- **Put back:** the Scale.

## B3. No helper stays behind, and a replaced photo

- **Do:** check 2 of [decoding.md](decoding.md), after opening a few photos.
- **Proof:** `Get-Process glancelot*` lists nothing ten seconds after the last window closed.
- **Replaced photo:** make `C:\GlancelotTest\swap` with a copy of `photo-01.jpg` named `current.jpg`. Open it, then copy `photo-05.jpg` over it in Explorer (**Replace the file in the destination**). The number 5 must show within a few seconds, without a key. Then copy a text file named `current.jpg` over it: the number 5 stays, with a message that starts "This photo changed on disk, and the new version can't be shown." Delete `swap`.

## B4. Explorer, clipboard and Recycle Bin

- **Set up:** as in [windows-integration.md](windows-integration.md).
- **Do:** checks 1 to 8 and 10, with the real Explorer, Recycle Bin and clipboard.
- **Look at:** that each question names exactly the expected files before you confirm; if not, press **Escape**.
- **Proof:** snapshots of `explorer-test` before and after each check (a restored file has its old hash); the clipboard with `Get-Clipboard`; for check 8, `Get-NetTCPConnection` filtered by the process ids of `glancelot*` shows nothing.
- **Put back:** delete `explorer-test`.

## B5. Opening from Explorer

- **Do:** [opening-from-explorer.md](opening-from-explorer.md), all checks. Check 4 needs an administrator window.
- **Look at:** how many Glancelot windows exist, which photo each shows, the "Open with" list, the Windows default apps page.
- **Proof:** screenshots; `Get-Process glancelot` for the number of windows; for check 7, no key under `HKCU:\Software\Classes` names Glancelot (`reg query HKCU\Software\Classes /s /f glancelot` finds nothing).
- **Put back:** the default for `.jpg`, both switches, and delete `opening`, `50%Done` and `moved`.

## B6. Keyboards and input methods

- **Set up:** as in [keyboards.md](keyboards.md). Adding a keyboard layout changes the machine: write down what you add.
- **Do:** checks 1 to 6. Send keys by their scan code, so that Windows applies the layout; text injection skips the layout and proves nothing.
- **Look at:** what the shortcut field shows and what the key does.
- **Proof:** screenshots; for check 6, a snapshot showing that no `.xmp` file appeared.
- **Put back:** restore default shortcuts, remove the added layouts.

## B7. Text size

- **Do:** [text-size.md](text-size.md), checks 1 to 4.
- **Look at:** cut off or overlapping text, buttons outside the window.
- **Proof:** a screenshot of each view at 200%.
- **Put back:** 100% text size and the Windows Scale and text size.

## B8. High contrast

- **Do:** W1 to W8 in [the high-contrast runbook](../E6-HIGH-CONTRAST-RUNBOOK.md). For W8, read the two buttons' names and states with UI Automation.
- **Proof:** screenshots; the content of `settings.json` for W7.
- **Put back:** contrast theme off, **Follow system**.

## B9. Names for a screen reader

- **Do:** checks 3 to 6 of [screen-reader.md](screen-reader.md), without NVDA: walk with **Tab** and read the focused element with UI Automation.
- **Look at:** no element named only by its type, the words the runbook lists, and that a message raises an announcement.
- **Proof:** the list of names in order.

## B10. FAT32 and exFAT on a virtual disk

Check 5 of [storage.md](storage.md), with a virtual disk in place of the stick. **Skip its step 1** (Explorer's Format), and in step 10 use the second block below in place of formatting by hand. It needs an elevated PowerShell. The block makes the disk file in its own new folder and formats only that disk:

```powershell
$ErrorActionPreference = 'Stop'
$dir = 'C:\GlancelotTest\card'
$vhd = "$dir\card.vhd"
if (Test-Path $dir) { Write-Host "$dir already exists. Stop." } else {
    New-Item -ItemType Directory -Path $dir | Out-Null
    Set-Content "$dir\create.txt" "create vdisk file=`"$vhd`" maximum=512 type=expandable" -Encoding Ascii
    diskpart /s "$dir\create.txt"
    Mount-DiskImage -ImagePath $vhd | Out-Null
    $disk = Get-DiskImage -ImagePath $vhd | Get-Disk
    if (@($disk).Count -ne 1 -or $disk.Size -gt 600MB -or $disk.PartitionStyle -ne 'RAW') { throw 'This is not the new virtual disk. Nothing was formatted.' }
    Initialize-Disk -Number $disk.Number -PartitionStyle MBR
    $part = New-Partition -DiskNumber $disk.Number -UseMaximumSize -AssignDriveLetter
    Format-Volume -Partition $part -FileSystem FAT32 -NewFileSystemLabel GLTEST -Confirm:$false
}
```

The new drive has the label `GLTEST`. Use it where the check says "stick". In step 10 (exFAT):

```powershell
$ErrorActionPreference = 'Stop'
$part = @(Get-DiskImage -ImagePath 'C:\GlancelotTest\card\card.vhd' | Get-Disk | Get-Partition | Where-Object DriveLetter)
if ($part.Count -ne 1) { throw 'Expected one partition on the virtual disk. Nothing was formatted.' }
Format-Volume -Partition $part[0] -FileSystem exFAT -NewFileSystemLabel GLTEST -Confirm:$false
```

- **Proof:** snapshots of `fat` and of the drive before and after each move (same hashes, and the `.xmp` file goes with its photo); screenshots of the comparison.
- **Put back:** `Dismount-DiskImage -ImagePath 'C:\GlancelotTest\card\card.vhd'`, then delete the folder `card`.

## B11. Sign out while marks are saved

Signing out ends your desktop session. Arrange first how you get back in and how you look from outside.

- **Do:** check 9 of [windows-integration.md](windows-integration.md#9-sign-out-while-marks-are-being-saved).
- **Look at:** the Windows screen that names Glancelot, if you can still see it.
- **Proof:** after signing in, count the `.xmp` files in `many` and read the rating in them; every photo keeps its hash.
- **Put back:** delete `explorer-test`.

## B12. Final try-out

- **Do:** every task of [F7-UX-RETEST.md](F7-UX-RETEST.md), by keyboard, at 200% text. The browser part is list C.
- **Look at:** can the task be done, and can you see where the focus is?
- **Proof:** a screenshot after each task, and snapshots before and after C4, O2, O3, R3.
- **Put back:** the text size, delete `f7`.
- Fill in the runbook's table. Your severity is a proposal; the lead decides.

## At the end

"Clean up" in the [README](README.md): the test folder and the settings copy.
