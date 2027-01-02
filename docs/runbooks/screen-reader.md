# Screen reader

**You need:** a Windows PC with NVDA. NVDA is free; if it isn't on your PC, get it yourself from its maker, NV Access. For the Linux part, a Linux desktop with Orca and the Glancelot package. **Time:** 4 minutes for check 1. An agent does checks 2 to 7.

**Something missing?** Write `not runnable without NVDA` or `not runnable without a Linux desktop`. Narrator is part of Windows (**Ctrl+Windows+Enter** turns it on and off). You can use it instead, but write "Narrator" in the results. It doesn't count as a pass for NVDA.

**What this checks:** whether someone who doesn't see the screen can use Glancelot. The tests check that each button has a name, but not what is spoken.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md).

## Set up

1. Start NVDA. In its menu, under **Tools**, open the **Speech Viewer**. It shows as text what NVDA says.
2. Start Glancelot and drag `photo-01.jpg` from `C:\GlancelotTest\reader-test` onto the window.
3. Press **Alt+Tab** until NVDA says "Glancelot". Until then, Explorer still gets the keys, and **Delete** would act there.

The spoken words don't have to match exactly. They must contain the words below. **Tab** goes to the next button, **Shift+Tab** back.

## 1. Find a photo in the grid

**List A** (you).

1. Press **G**.
2. Press the arrow keys to go from photo to photo.
3. Press **Enter** on `photo-02.jpg`.

**You should hear:** the file name at each step, such as "photo-02.jpg", and "current photo" on the one that is open. After **Enter**, the photo view: "Photo canvas" with "photo-02.jpg, 3000 by 2000 pixels".

If you hear nothing in step 2, that's a fail and the most important one here.

## 2. Delete, and change your mind

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Press **G** and go to `photo-03.jpg` with the arrow keys.
2. Check that NVDA says "photo-03.jpg", and that the Glancelot window shows only this file as selected. If not, stop here and note a fail.
3. Press **Delete**. The question must name `photo-03.jpg`. You won't delete it.
4. Press **Tab** through the question.
5. Press **Escape**.

**You should hear:** the question "Move this file to the Recycle Bin?", then the buttons "Cancel" and "Move to Recycle Bin". The first one is "Cancel". After **Escape** the file is still there.

## 3. The buttons

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Press **G** to go back to the photo.
2. Press **Tab** until you have been through the top and bottom bars.

**You should hear:** a name for each button, among them "Open", "Folders", "Settings", "Previous", "Next", "Fit" and "Zoom … percent. Show actual size". No button is only "button". You always hear where you are.

The row of small pictures is one **Tab** stop; **Left** and **Right** move inside it. A build without that (packet E6-PART2) needs one **Tab** for each photo: note it.

## 4. Messages

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Press **Ctrl+Shift+C** (Copy file path).
2. Drag `C:\GlancelotTest\broken\2-empty.jpg` onto the window.

**You should hear:** "Copied path to clipboard.", and then that the file is empty, without pressing **Tab**.

## 5. Folders

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Drag `photo-01.jpg` from `reader-test` onto the window again.
2. Press **Alt+Tab** until NVDA says "Glancelot".
3. Press **Ctrl+B**. If that hides the folder panel, press it again.
4. Press the up and down arrow keys, then the right arrow key on a folder.

**You should hear:** the name of each folder, and "current folder" on the one that is open.

## 6. Settings

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Press **Ctrl+,**.
2. Press **Tab** to the list of sections and use the up and down arrow keys.
3. In **Appearance**, press **Tab** to **Text size** and to **High contrast**.
4. Press **Escape**.

**You should hear:** the section names; "100% text scale", "125% text scale", "150% text scale" and "200% text scale" (a build without 200% stops at 150%); "High contrast: follow system" and "High contrast: always on", with which one is selected.

## 7. A photo that is cut short

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Drag `C:\GlancelotTest\broken\4-cut-short.jpg` onto the window.

**You should hear:** without pressing **Tab**, "This photo is incomplete: part of its picture data is missing. Look for another copy of the file.", or that the photo is damaged or incomplete.

## Linux with Orca

**List C** (good to have).

Repeat checks 1 to 6 with Orca. Use the folder `glancelot-reader-test` in your home folder, with copies of three photos and an empty file named `empty.jpg`. Where a step says "Recycle Bin", Linux says "Trash".

## Good to know

A file that isn't a photo is announced with the formats that Glancelot opens: "Glancelot opens JPEG, PNG, GIF, WebP, TIFF, BMP, TGA, ICO and camera RAW files."

## Clean up

1. Close NVDA if you don't use it otherwise.
2. Delete the folder `C:\GlancelotTest\reader-test`. Check the name first.

## Results

| Check | Date | Build | Screen reader and version | Result | What you heard | Finding ID |
| --- | --- | --- | --- | --- | --- | --- |
| 1. Find a photo in the grid | | | | | | |
| 2. Delete, and change your mind | | | | | | |
| 3. The buttons | | | | | | |
| 4. Messages | | | | | | |
| 5. Folders | | | | | | |
| 6. Settings | | | | | | |
| 7. A photo that is cut short | | | | | | |
| Linux 1. Find a photo in the grid | | | | | | |
| Linux 2. Delete, and change your mind | | | | | | |
| Linux 3. The buttons | | | | | | |
| Linux 4. Messages | | | | | | |
| Linux 5. Folders | | | | | | |
| Linux 6. Settings | | | | | | |
