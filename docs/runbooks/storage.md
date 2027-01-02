# Storage: USB stick, hard disk and network share

**You need:** a USB stick with nothing on it that you need. For check 3 a hard disk with spinning platters, inside the PC or external. For check 4 a shared folder on another PC or a NAS in which you may create files. **Time:** 10 minutes for checks 1 and 2 with the stick. About 10 more for the hard disk and 10 more for the share, plus copying.

**Something missing?** Write `not runnable without a hard disk` or `not runnable without a network share` for that check.

**What this checks:** slow drives don't freeze the window, a drive that goes away gives a clear message, and no file is lost.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md).

## Set up

1. On the USB stick, make a new folder named `glancelot-usb`.
2. Copy `photo-01.jpg` to `photo-10.jpg` from `C:\GlancelotTest\photos` into it.
3. Make the folder `C:\GlancelotTest\storage`.
4. Copy `photo-11.jpg` to `photo-13.jpg` into `storage`.

The rest is for checks 3 and 4 only. It uses copies of about 200 photos of your own.

5. Make the folder `C:\GlancelotTest\many`.
6. In Explorer, open a folder with photos of your own and select about 200.
7. Press **Ctrl+C**. Don't drag them: on the same drive, dragging moves them.
8. Open `C:\GlancelotTest\many` and press **Ctrl+V**.
9. Go back to the folder the photos came from and check that they're still there. If any are missing, move them back and start again.

## 1. A drive that goes away

1. Drag `photo-01.jpg` from `glancelot-usb` on the stick onto the Glancelot window.
2. Click the picture once.
3. Press the **Right** arrow key twice.
4. Wait ten seconds, then pull the stick out.
5. Press the **Right** arrow key a few times.
6. Press **G** for the grid, then **G** again.

**You should see:** a clear message that the file or folder is missing or can't be reached. The exact words depend on the moment. A picture that was already loaded may still show. The window always reacts and never stays frozen.

7. Plug the stick in again. If Windows gives it another drive letter, note that and drag the photo in again.
8. Click the picture or the message once.
9. Press **F5**.

**You should see:** the photos again, without restarting Glancelot.

**If it goes wrong, note:** the exact message, and how many seconds the window didn't react.

## 2. Copy, move and delete on the stick

1. Drag `photo-11.jpg` from `C:\GlancelotTest\storage` onto the window.
2. Click the picture once.
3. Press **G** for the grid.
4. If the folder panel isn't visible, press **Ctrl+B**. The path field at its top shows the open folder.
5. Click `photo-11.jpg`.
6. Check that `photo-11.jpg` is selected, that no other file is, and that the path in the folder panel ends in `storage`. If not, stop here and note a fail.
7. Press **Ctrl+X** (Cut selected files). This marks `photo-11.jpg` for moving.
8. Drag `photo-01.jpg` from `glancelot-usb` on the stick onto the window.
9. Click the picture once.
10. Check that the picture shows the number 1. Press **G**, and check that the path in the folder panel ends in `glancelot-usb`. If not, stop here and note a fail.
11. Press **Ctrl+V**. A question appears, because you opened another folder since you cut the file. Check that it names `photo-11.jpg`, the folder `storage` and the folder on the stick, and select **Move here**.

**You should see:** `photo-11.jpg` on the stick, and no longer in `storage`.

12. Click `photo-11.jpg` in the grid.
13. Check that `photo-11.jpg` is selected, that no other file is, and that the path in the folder panel ends in `glancelot-usb`. If not, stop here and note a fail.
14. Press **Delete** to delete `photo-11.jpg`.
15. Check that the question names `photo-11.jpg` and nothing else. If not, press **Escape** and stop.
16. Select **Move to Recycle Bin**.

**You should see:** most USB sticks have no Recycle Bin. Then Glancelot says "This drive has no Recycle Bin that can take it, so it was left in place. Nothing was deleted.", and the file is still on the stick. If the stick has a Recycle Bin, the file is in it. A file that is gone for good is a fail.

## 3. Hard disk

1. Copy the folder `many` to the hard disk, into a new folder named `glancelot-hdd`.
2. Restart the PC, so that Windows has no photo in memory.
3. Open Glancelot with **Open Last Test Build.cmd**.
4. Drag a photo from `glancelot-hdd\many` onto the window.
5. Click the picture once.
6. Press **G**, and scroll through the grid while the small pictures appear.
7. Double-click a photo while others are still loading.
8. Go through 20 photos with the **Right** arrow key, about one per second.

**You should see:** the window reacts at once, also while pictures load. The photo you opened comes before the remaining small pictures. The disk may make pictures slower, but nothing freezes.

9. Press **Ctrl+Shift+P**, type `storage profile` and click **Set storage profile to SSD (Maximum concurrency)**.
10. Repeat steps 6 to 8 in a part of the folder you haven't seen yet.
11. Run **Set storage profile to Auto** in the same way.

**You should see:** Auto at least as smooth as SSD on this disk. Glancelot doesn't show which type it found, so judge by how it feels and by the noise of the disk.

## 4. Network share

1. Copy the folder `many` to the share, into a new folder named `glancelot-share`.
2. In Explorer, open `glancelot-share\many` on the share.
3. Drag a photo from it onto the Glancelot window.
4. Click the picture once.
5. Repeat steps 6 to 8 of check 3.

**You should see:** the photo you dragged, then the grid of its folder. The window reacts all the time, even if photos come slowly.

6. Copy `C:\GlancelotTest\storage\photo-12.jpg` into `many` on the share.
7. In Glancelot, press **G** for the grid. If `photo-12.jpg` isn't there, press **F5**.
8. If the folder panel isn't visible, press **Ctrl+B**. The path field at its top shows the open folder.
9. Click `photo-12.jpg`.
10. Check that `photo-12.jpg` is selected, that no other file is, and that the path in the folder panel ends in `many`. If not, stop here and note a fail.
11. Press **Delete** to delete `photo-12.jpg`.
12. Check that the question names `photo-12.jpg` and nothing else. If not, press **Escape** and stop.
13. Select **Move to Recycle Bin**.

**You should see:** the same as on the stick: the file is left in place, with a message. A file that is gone for good is a fail.

14. Double-click any photo to go back to the photo view.
15. Disconnect the network: pull the cable or turn Wi-Fi off.
16. Press the **Right** arrow key a few times. Wait up to a minute.

**You should see:** a message, such as "Opening this photo timed out. Its drive may be slow or disconnected." You can still open Settings and close the window meanwhile.

17. Connect the network again, wait until Explorer shows the share, and press **F5**.

**You should see:** the photos again.

## Clean up

1. Check that the storage profile is back to **Auto**.
2. If you did check 3 or 4: open the folder that your photos came from and check that they're still there. If one is missing, stop: delete nothing, and move it back first.
3. Check that the folders in the next step hold only the test pictures and the copies.
4. Delete the folders `glancelot-usb`, `glancelot-hdd` and `glancelot-share`, and the folders `storage` and `many` in `C:\GlancelotTest`. Read each name before you delete it.

## Results

| Check | Date | Build | Drive (type only) | Result | What you saw | Finding ID |
| --- | --- | --- | --- | --- | --- | --- |
| 1. A drive that goes away | | | | | | |
| 2. Copy, move and delete on the stick | | | | | | |
| 3. Hard disk | | | | | | |
| 4. Network share | | | | | | |
