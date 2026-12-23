# Explorer, clipboard and Recycle Bin

**You need:** any Windows PC. **Time:** 20 minutes; the first four checks take 10.

**What this checks:** deleting, dropping and copying with the real Windows. The automated tests use a stand-in for the Recycle Bin.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md).

## Set up

1. In Explorer, open `C:\GlancelotTest`.
2. Make a new folder there and name it `explorer-test`.
3. Copy `photo-01.jpg` to `photo-06.jpg` from `photos` into `explorer-test`.
4. Copy both files from `set` into `explorer-test`.
5. Make a new folder inside `explorer-test` and name it `pasted`.

Work only in `explorer-test`.

## 1. Delete and restore

1. Drag `photo-01.jpg` from `explorer-test` onto the Glancelot window.
2. Press **G** to show the folder grid.
3. Click `photo-02.jpg` once.
4. Press **Delete**.
5. Read the name in the question. It must be `photo-02.jpg`. If it isn't, press **Escape** and note a fail.
6. Select **Cancel**.

**You should see:** the question "Move this file to the Recycle Bin?" and, after Cancel, the file still in Explorer.

7. Click `photo-02.jpg` once and press **Delete** again.
8. Check the name again, then select **Move to Recycle Bin**.
9. Open the Recycle Bin on your desktop.
10. Right-click `photo-02.jpg` there and select **Restore**.

**You should see:** the file leaves the grid and is in the Recycle Bin. After Restore it's back in `explorer-test`, and within a few seconds back in the grid. The other files never change.

**If it goes wrong, note:** whether the file is in the Recycle Bin, in the folder, in both or in neither.

## 2. Delete several files

1. In the grid, click `photo-03.jpg`.
2. Hold **Ctrl** and click `photo-04.jpg`.
3. Press **Delete**.
4. Check that the question names these two files and no others.
5. Select **Move to Recycle Bin**.
6. Restore both files from the Recycle Bin.

**You should see:** "Move 2 items to the Recycle Bin?", then both files in the Recycle Bin, and both back after Restore.

## 3. Delete a photo with its companion file

1. In the grid, click `photo-21.jpg`.
2. Press **Delete**.
3. Check that the question names `photo-21.jpg`.
4. Select **The selected files and the files that belong with them**.
5. Check that `photo-21.xmp` is now marked **Included**, and that no other file is named.
6. Select **Move to Recycle Bin**.
7. Restore both files from the Recycle Bin.

**You should see:** both files in the Recycle Bin, and both back after Restore. Before step 4 the choice is **Only the selected files**.

## 4. Drop from Explorer

1. Drag `photo-05.jpg` from Explorer onto the Glancelot window.
2. Look at `explorer-test` in Explorer.
3. Drag the folder `pasted` onto the Glancelot window.

**You should see:** a blue edge while you hold the file over the window, then the picture with the number 5. The file stays where it was. For the folder: "This is a folder, not a photo. Open a photo inside it."

Good to know: if you drop several files, only the first one opens.

## 5. Copy a file to Explorer

On `main` today, **Ctrl+Shift+C** copies the file and **Ctrl+C** copies its path. It is decided that the two will swap. If you test a later build, use the key that **F1** shows for "Copy file" and "Copy file path".

1. Drag `photo-05.jpg` onto the Glancelot window.
2. Press **G** and click `photo-05.jpg` once.
3. Press **Ctrl+Shift+C** (Copy file).
4. In Explorer, open the folder `pasted`.
5. Press **Ctrl+V**.

**You should see:** a copy of `photo-05.jpg` in `pasted`. The original is still in `explorer-test`.

## 6. Copy the path and the picture

1. In Glancelot, still in the grid with `photo-05.jpg` selected, press **Ctrl+C** (Copy file path).
2. Open Notepad and press **Ctrl+V**.
3. In Glancelot, press **Ctrl+Alt+C** (Copy image).
4. Open Paint and press **Ctrl+V**.
5. Close Notepad and Paint without saving.

**You should see:** the full path, ending in `photo-05.jpg`, in Notepad. The picture with the number 5 in Paint.

## 7. Show in Explorer

1. In Glancelot, with `photo-05.jpg` still selected, press **Ctrl+Alt+R**.

**You should see:** an Explorer window with `photo-05.jpg` selected.

## 8. No traffic to the internet

1. Open the Start menu, type `Resource Monitor` and open it.
2. Select the **Network** tab.
3. Use Glancelot for two minutes: open photos, open Settings, switch folders.
4. Look for `glancelot.exe` and `glancelot-decoder.exe` under **Processes with Network Activity**.

**You should see:** neither name in that list. The photos must be on a drive in this PC for this check.

## Not built yet

Don't record these as a fail:

- Dragging a photo out of Glancelot into Explorer.
- Pasting into Glancelot what you copied in Explorer. Glancelot pastes only what was cut or copied inside Glancelot.

## Clean up

Delete the folder `C:\GlancelotTest\explorer-test` in Explorer.

## Results

| Check | Date | Build | Result | What you saw | Finding ID |
| --- | --- | --- | --- | --- | --- |
| 1. Delete and restore | | | | | |
| 2. Delete several files | | | | | |
| 3. Delete a photo with its companion file | | | | | |
| 4. Drop from Explorer | | | | | |
| 5. Copy a file to Explorer | | | | | |
| 6. Copy the path and the picture | | | | | |
| 7. Show in Explorer | | | | | |
| 8. No traffic to the internet | | | | | |
