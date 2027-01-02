# Install, upgrade and uninstall

**You need:** a Windows 11 virtual machine or PC that has never had Glancelot, and no developer tools. Take a snapshot first if you can. **Time:** 20 minutes.

**What this checks:** that Glancelot starts on a Windows that has nothing else installed, keeps your settings through an upgrade, and leaves nothing behind.

**Nothing here has been tried on a real PC yet.**

## Set up

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)). The whole runbook.

You need two installers, an older one and the one you test. No installer existed before this one, so the lead makes both, for example `0.1.0-dev.1` and `0.1.0-rc.1`. Each comes in a folder with these files:

- `Glancelot-windows-x86_64-setup.exe`, the installer
- `Glancelot-windows-x86_64.zip`, the portable version
- `SHA256SUMS`, the checksums

1. Copy both folders to the machine and name them `old` and `new`.
2. Copy a folder with a few photos to it.
3. Open **Windows Security**, then **App & browser control**, and look at **Smart App Control**. Write down whether it's **On**, **Evaluation** or **Off**.

## 1. Check the files

1. Open the folder `new` in Explorer, right-click an empty area and select **Open in Terminal**.
2. Type `Get-FileHash *.exe, *.zip | Format-List` and press **Enter**.
3. Open `SHA256SUMS` in Notepad and compare.

**You should see:** the same letters and digits for each file. Capitals don't matter.

## 2. Install

1. Disconnect the machine from the network.
2. Double-click the installer in `old`.
3. If Windows shows "Windows protected your PC", select **More info** and then **Run anyway**. Write down exactly what you saw.
4. Follow the installer.

**You should see:** no question for an administrator's password, and Glancelot opens at the end.

If Windows blocks the installer and offers no way to continue, Smart App Control is the reason. Write that down and stop: the same happens to everyone who has it on.

## 3. Open a photo

1. With the network still disconnected, open one of your photos in Glancelot.
2. Open Settings with **Ctrl+,** and change two things that you'll recognize, such as the theme and the text size.
3. Press **Ctrl+Shift+P**, type `favorites` and select **Add current folder to favorites**.

**You should see:** the photo, both changes at once, and the folder among your favorites.

## 4. Upgrade

1. Leave Glancelot open and double-click the installer in `new`.
2. When it asks you to close Glancelot, close it and continue.
3. Open Glancelot and look at **Settings**, **About**.

**You should see:** the new version in About. Your two changes, your favorite and your last photo are still there. **Settings**, **Apps**, **Installed apps** in Windows lists Glancelot once.

The installer replaces its own folders in `%LOCALAPPDATA%\Programs\Glancelot` whole. A file that you put there by hand is deleted by an update.

## 5. Uninstall and keep the settings

1. In Windows, open **Settings**, **Apps**, **Installed apps**, and uninstall Glancelot.
2. When it asks whether to keep your settings, select **Yes**.
3. Open `%LOCALAPPDATA%\Programs` in Explorer.
4. Right-click a photo and look under **Open with**.

**You should see:** no folder `Glancelot` in `Programs`, no Glancelot in the Start menu, and none under **Open with**.

5. Install again from `new` and open Glancelot.

**You should see:** your theme, text size and favorite.

## 6. Uninstall and delete the settings

1. Uninstall again, and select **No** this time.
2. Open `%LOCALAPPDATA%` in Explorer.
3. Look at the folder with your photos.

**You should see:** no folder `Glancelot`, and all your photos.

## 7. The portable version

1. Extract `Glancelot-windows-x86_64.zip` from `new` to a folder of its own.
2. Double-click `glancelot.exe` in its folder `bin` and open a photo.
3. Close Glancelot and delete the folder.

**You should see:** the photo, without anything to install. The portable version keeps its settings in `%LOCALAPPDATA%\Glancelot`, the same place as the installed one. Delete that folder too when you've finished.

## Results

| Check | Date | Version | Result | What you saw | Finding ID |
| --- | --- | --- | --- | --- | --- |
| Smart App Control is | | | | | |
| 1. Check the files | | | | | |
| 2. Install | | | | | |
| 3. Open a photo | | | | | |
| 4. Upgrade | | | | | |
| 5. Uninstall and keep the settings | | | | | |
| 6. Uninstall and delete the settings | | | | | |
| 7. The portable version | | | | | |
