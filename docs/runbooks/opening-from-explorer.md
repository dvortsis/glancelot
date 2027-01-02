# Opening photos from Explorer

**You need:** any Windows PC with Glancelot **installed** (see the [README](README.md)). **Time:** 15 minutes.

**What this checks:** a photo opened from Explorer goes to the window you used last, "Open with" offers Glancelot, and switching that off leaves nothing behind.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md).

**Start Glancelot from the Start menu for this runbook.** A window started with **Open Last Test Build.cmd** keeps its own settings, so Explorer would open a second window and the check would look like a fail.

## Set up

1. Make `C:\GlancelotTest\opening`, and inside it a folder `other`.
2. Copy `photo-01.jpg` to `photo-10.jpg` from `photos` into `opening`, and `photo-11.jpg` and `photo-12.jpg` into `other`.
3. Open Glancelot, press **Ctrl+,**, select **Browsing** and go to **Opening photos**.
4. Write down whether **Offer Glancelot in Explorer** is on (the installer may have switched it on). Leave **Open photos in a new window** off.

## 1. "Open with", behind another window

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Switch **Offer Glancelot in Explorer** on, if it isn't. Close Settings.
2. Open `opening` in Explorer, so that it covers Glancelot.
3. Right-click `photo-01.jpg`, choose **Open with** and then **Glancelot**.
4. Do the same for `photo-02.jpg` with Glancelot minimized, and for `photo-03.jpg` with it maximized.

**You should see:** Glancelot is listed with its icon, and each time the photo shows in the same Glancelot window, which comes to the front or flashes in the taskbar. Your default app for photos is unchanged. A right-click on a folder (on Windows 11 under **Show more options**) also offers Glancelot.

## 2. The default apps page

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. In Glancelot, under **Opening photos**, select **Choose default apps in Windows…**.

**You should see:** the page of Glancelot in Windows Settings (Windows 11), or the list of default apps (Windows 10).

2. Write down the current default for `.jpg`, then set it to **Glancelot**.

## 3. Several files at once

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. In Explorer, select `photo-01.jpg` to `photo-05.jpg` and press **Enter**.
2. In Explorer, open `opening`, type `photo-` in the search box, wait, select all results and press **Enter**.

**You should see:** step 1: one Glancelot window with one of the five; the arrow keys reach the others. Step 2: still one window, and a notice such as "2 photos from other folders weren't opened."

3. Set the default for `.jpg` back to what you wrote down.

## 4. An administrator window

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Close Glancelot. Right-click it in the Start menu, choose **More > Run as administrator**, and allow it.
2. Also start Glancelot the normal way.
3. Right-click `photo-04.jpg` and choose **Open with > Glancelot**.

**You should see:** the photo goes to the normal window, not to the administrator one. Close both.

## 5. A copy in a folder with a percent sign

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. In Explorer's address bar type `%LOCALAPPDATA%\Programs`. Copy the folder `Glancelot` (**Ctrl+C**, never drag), paste it into `C:\GlancelotTest` and rename the copy to `50%Done`.
2. Start `C:\GlancelotTest\50%Done\bin\glancelot.exe`.
3. In **Settings > Browsing > Opening photos** select **Use this copy**.
4. Close Glancelot, then right-click `photo-05.jpg` and choose **Open with > Glancelot**.

**You should see:** in step 3, "The entry belongs to another copy of Glancelot now." before you press the button. In step 4 the copy starts and shows the photo.

## 6. A moved copy

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Close Glancelot and rename the folder `50%Done` to `moved`.
2. Start `C:\GlancelotTest\moved\bin\glancelot.exe` and open **Opening photos**.
3. Select **Update entry** or **Use this copy**, close Glancelot and use **Open with** again.

**You should see:** a sentence that the entry is out of date or belongs to another copy, and after the button "Open with" works again.

## 7. Switch it off

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Start the installed Glancelot from the Start menu. In **Opening photos**, select **Use this copy** if it is offered, then switch **Offer Glancelot in Explorer** off.
2. Right-click a photo and look at **Open with**. Right-click a folder.

**You should see:** Glancelot is in neither.

3. Switch it back on if it was on when you started.

## 8. A single window per photo

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Switch **Open photos in a new window** on, and **Offer Glancelot in Explorer** on.
2. Use **Open with** on two photos, one after the other.

**You should see:** a new window each time. Switch both back to what you had.

## Clean up

Check that Settings is as before, then delete `C:\GlancelotTest\opening` and `C:\GlancelotTest\moved`. Check the names first.

## Results

| Check | Date | Build | Pass | Fail | I don't have that | What you saw | Finding ID |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1. "Open with", behind another window | | | ☐ | ☐ | ☐ | | |
| 2. The default apps page | | | ☐ | ☐ | ☐ | | |
| 3. Several files at once | | | ☐ | ☐ | ☐ | | |
| 4. An administrator window | | | ☐ | ☐ | ☐ | | |
| 5. A folder with a percent sign | | | ☐ | ☐ | ☐ | | |
| 6. A moved copy | | | ☐ | ☐ | ☐ | | |
| 7. Switch it off | | | ☐ | ☐ | ☐ | | |
| 8. A new window per photo | | | ☐ | ☐ | ☐ | | |
