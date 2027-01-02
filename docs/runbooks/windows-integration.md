# Explorer, clipboard and Recycle Bin

**You need:** any Windows PC. **Time:** 35 minutes; the first four checks take 10. Check 11 needs a build with the map and a photo with a location, 5 minutes.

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

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Drag `photo-01.jpg` from `explorer-test` onto the Glancelot window.
2. Click the picture once.
3. Press **G** to show the folder grid.
4. If the folder panel isn't visible, press **Ctrl+B**. The path field at its top shows the open folder.
5. Click `photo-02.jpg` once.
6. Check that `photo-02.jpg` is selected, that no other file is, and that the path in the folder panel ends in `explorer-test`. If not, stop here and note a fail.
7. Press **Delete** to delete `photo-02.jpg`.
8. Check that the question names `photo-02.jpg` and nothing else. If not, press **Escape**, stop and note a fail.
9. Select **Cancel**.

**You should see:** the question "Move this file to the Recycle Bin?" and, after Cancel, the file still in Explorer.

10. Click `photo-02.jpg` once and check again that only this file is selected. If not, stop.
11. Press **Delete** to delete `photo-02.jpg`.
12. Check that the question names `photo-02.jpg` and nothing else. If not, press **Escape** and stop.
13. Select **Move to Recycle Bin**.
14. Open the Recycle Bin on your desktop.
15. Right-click `photo-02.jpg` there and select **Restore**.

**You should see:** the file leaves the grid and is in the Recycle Bin. After Restore it's back in `explorer-test`, and within a few seconds back in the grid. The other files never change.

**If it goes wrong, note:** whether the file is in the Recycle Bin, in the folder, in both or in neither.

## 2. Delete several files

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. In the grid, click `photo-03.jpg`.
2. Hold **Ctrl** and click `photo-04.jpg`.
3. Check that exactly `photo-03.jpg` and `photo-04.jpg` are selected. If not, stop here and note a fail.
4. Press **Delete** to delete these two files.
5. Check that the question names `photo-03.jpg` and `photo-04.jpg` and no others. If not, press **Escape** and stop.
6. Select **Move to Recycle Bin**.
7. Restore both files from the Recycle Bin.

**You should see:** "Move 2 items to the Recycle Bin?", then both files in the Recycle Bin, and both back after Restore.

## 3. Delete a photo with its companion file

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. In the grid, click `photo-21.jpg`.
2. Check that `photo-21.jpg` is selected and no other file is. If not, stop here and note a fail.
3. Press **Delete** to delete `photo-21.jpg`.
4. Check that the question names `photo-21.jpg`. If not, press **Escape** and stop.
5. Select **The selected files and the files that belong with them**.
6. Check that `photo-21.xmp` is now marked **Included**, and that only `photo-21.jpg` and `photo-21.xmp` are named. If not, press **Escape** and stop.
7. Select **Move to Recycle Bin**.
8. Restore both files from the Recycle Bin.

**You should see:** both files in the Recycle Bin, and both back after Restore. Before step 5 the choice is **Only the selected files**.

## 4. Drop from Explorer

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Drag `photo-05.jpg` from Explorer onto the Glancelot window.
2. Look at `explorer-test` in Explorer.
3. Drag the folder `pasted` onto the Glancelot window.

**You should see:** a coloured edge while you hold the file over the window, then the picture with the number 5. The file stays where it was. For the folder: "This is a folder, not a photo. Open a photo inside it."

Good to know: if you drop several files, only the first one opens.

## 5. Copy a file to Explorer

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Drag `photo-05.jpg` from `explorer-test` onto the Glancelot window.
2. Click the picture once.
3. Press **G** and click `photo-05.jpg` once.
4. Press **Ctrl+C** (Copy file).
5. In Explorer, open the folder `pasted`.
6. Press **Ctrl+V**.

**You should see:** a copy of `photo-05.jpg` in `pasted`. The original is still in `explorer-test`.

## 6. Copy the path and the picture

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. In Glancelot, still in the grid with `photo-05.jpg` selected, press **Ctrl+Shift+C** (Copy file path).
2. Open Notepad and press **Ctrl+V**.
3. In Glancelot, press **Ctrl+Alt+C** (Copy image).
4. Open Paint and press **Ctrl+V**.
5. Close Notepad and Paint without saving.

**You should see:** the full path, ending in `photo-05.jpg`, in Notepad. The picture with the number 5 in Paint.

## 7. Show in Explorer

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. In Glancelot, with `photo-05.jpg` still selected, press **Ctrl+Alt+R**.

**You should see:** an Explorer window with `photo-05.jpg` selected.

## 8. No traffic to the internet

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Open the Start menu, type `Resource Monitor` and open it.
2. Select the **Network** tab.
3. Use Glancelot for two minutes: open the test photos in `C:\GlancelotTest`, open Settings, switch between the test folders.
4. Look for `glancelot.exe` and `glancelot-decoder.exe` under **Processes with Network Activity**.

**You should see:** neither name in that list. The photos must be on a drive in this PC for this check.

## 9. Sign out while marks are being saved

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

This check signs you out of Windows. First save your work in all other programs and close them.

1. Inside `explorer-test`, make a folder named `many` and copy `photo-01.jpg` to `photo-06.jpg` from `photos` into it.
2. In `many`, press **Ctrl+A**, **Ctrl+C** and **Ctrl+V**. Repeat all three keys until the folder has about 1,500 photos (eight times).
3. Open a photo in `many` with Glancelot, press **G** for the grid, then **Ctrl+A**, then **3**.
4. At once, open the Start menu, select your name and then **Sign out**. On current Windows 11 it is behind the **…** button beside your name.

**You should see:** a full screen of Windows that names Glancelot with "Saving your marks…". You aren't signed out.

If you are signed out at once, Glancelot was done already. That is no fail: sign in, copy more photos into `many` as in step 2, and begin again at step 3 with another number. The same goes for step 6.

5. Select **Cancel**. In Glancelot, press an arrow key, then close the window with its X.

**You should see:** the arrow key works. After a second Glancelot asks whether to stay open.

6. Select **Keep Glancelot open**, and sign out once more at once.

**You should see:** the same screen of Windows again.

7. Don't select anything. Wait until the line about Glancelot goes or something else happens, and write down what it was: Windows signs you out by itself, or it waits for you. Both are fine. If it waits, sign out again.

If the line changes to "Some ratings couldn't be saved", select **Cancel**. Glancelot shows a notice with the photos and the reason; write it down, close the notice and sign out again.

8. Sign in, open `many` in Glancelot's grid and press **End**.

**You should see:** three stars on the last photos.

9. Press **Ctrl+A**, then **5**, sign out at once, and this time select **Sign out anyway**. Sign in and open `many` again.

**You should see:** five stars on the first photos and three on the last ones. Every photo opens. If all have five stars, the computer was faster than you: that is fine too.

## 10. Two windows and the clipboard

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Start Glancelot from the Start menu twice, so that you have two windows.
2. In the first, drag `photo-06.jpg` from `explorer-test` onto it, press **G**, click the photo and press **Ctrl+C**.
3. In the second, drag a photo from `C:\GlancelotTest\photos` onto it, then press **Ctrl+V**.

**You should see:** "Paste in the window where you cut or copied the files." and nothing is copied.

4. In Explorer, copy a file with **Ctrl+C**, then press **Ctrl+V** in either window.

**You should see:** "Glancelot can paste only what was cut or copied in Glancelot."

## 11. The map in your browser

**List C** (good to have).

The build must show **Show on map** in the details panel. If it doesn't, write "not in this build". Use a **copy** of a phone photo with a place that you don't mind sending to a map website.

1. Open the copy and press **I** for the details.
2. Select **Show on map**.

**You should see:** the question "Show this location on a map?", which names the website. **Cancel** opens nothing.

3. Do it again and select **Open in browser**.

**You should see:** your browser shows the right place, and Glancelot says "The map opens in your browser."

4. Select **Copy coordinates** and paste them into Notepad. Close Notepad without saving.

## Not built yet

Don't record these as a fail:

- Dragging a photo out of Glancelot into Explorer.
- Pasting into Glancelot what you copied in Explorer. Glancelot pastes only what was cut or copied inside Glancelot, and says so.

## Clean up

Delete the folder `C:\GlancelotTest\explorer-test` in Explorer. Check the name first, and that it holds only the test files.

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
| 9. Sign out while marks are being saved | | | | | |
| 10. Two windows and the clipboard | | | | | |
| 11. The map in your browser | | | | | |
