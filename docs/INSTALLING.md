# Install Glancelot on Windows

Glancelot runs on 64-bit Windows 10 (version 1809 or later) and Windows 11. When a version is out, you find it under [Releases](https://github.com/dvortsis/glancelot/releases):

- `Glancelot-windows-x86_64-setup.exe`, the installer. It doesn't need an administrator.
- `Glancelot-windows-x86_64.zip`, the portable version. Extract it to a folder of its own and start `bin\glancelot.exe`.

## Check your download

Only download Glancelot from the page above. To make sure that the file arrived unchanged:

1. Download `SHA256SUMS` from the same release, into the same folder.
2. Right-click an empty area of that folder and select **Open in Terminal**. On Windows 10, hold **Shift** while you right-click, and select **Open PowerShell window here**.
3. Type `Get-FileHash Glancelot-* | Format-List` and press **Enter**.
4. Open `SHA256SUMS` in Notepad and compare the letters and digits for your file. Capitals don't matter.

If they differ, delete the file and download it again. If they still differ, don't start it, and [tell us](../SECURITY.md).

## When Windows warns you

Glancelot isn't signed yet, so Windows may show "Windows protected your PC". If your download passed the check, select **More info**, then **Run anyway**.

With Smart App Control on, Windows 11 may block Glancelot completely, the portable version too, and offers no way to allow it. Glancelot can't be used on that PC then.

## Update and uninstall

To update, run the new installer. Your settings stay. The installer replaces its own folders in `%LOCALAPPDATA%\Programs\Glancelot` whole, so a file that you put there yourself is deleted. Keep your own files elsewhere.

To uninstall, open **Settings**, **Apps**, **Installed apps** in Windows. You can keep your settings or delete them. Your photos stay as they are.
