# Storage: USB stick, hard disk and network share

**You need:** a USB stick with nothing on it that you need, and 1 GB free. For check 3 a hard disk with spinning platters, inside the PC or external. For check 4 a shared folder on another PC or a NAS in which you may create files. **Time:** 25 minutes for list A (checks 1, 2 and 6). About 25 more for list C (checks 3, 4 and 7).

**Something missing?** Write `not runnable without a hard disk` or `not runnable without a network share` for that check.

**What this checks:** slow drives don't freeze the window, a drive that goes away gives a clear message, and no file is lost.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md).

## Set up

1. On the USB stick, make a new folder named `glancelot-usb`.
2. Copy `photo-01.jpg` to `photo-10.jpg` from `C:\GlancelotTest\photos` into it.
3. Copy the folder `many-marks` from `C:\GlancelotTest` onto the stick, beside `glancelot-usb`. It has 1,500 small photos, so this can take some minutes. Wait until Explorer has finished.

The rest is for checks 3 and 4 only. It uses copies of about 200 photos of your own.

4. Make the folder `C:\GlancelotTest\many`.
5. In Explorer, open a folder with photos of your own and select about 200.
6. Press **Ctrl+C**. Don't drag them: on the same drive, dragging moves them.
7. Open `C:\GlancelotTest\many` and press **Ctrl+V**.
8. Go back to the folder the photos came from and check that they're still there. If any are missing, move them back and start again.

## 1. A drive that goes away

**List A** (you). Checks 1, 2 and 6 are one sitting with the stick.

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

## 2. Delete on the stick

**List A** (you). An agent checks moving photos to another drive (check 5).

1. Drag `photo-10.jpg` from `glancelot-usb` on the stick onto the window.
2. Click the picture once. It shows the number 10.
3. Press **G** for the grid.
4. If the folder panel isn't visible, press **Ctrl+B**. The path field at its top shows the open folder.
5. Click `photo-10.jpg`.
6. Check that `photo-10.jpg` is selected, that no other file is, and that the path in the folder panel ends in `glancelot-usb`. If not, stop here and note a fail.
7. Press **Delete** to delete `photo-10.jpg`.
8. Check that the question names `photo-10.jpg` and nothing else. If not, press **Escape** and stop.
9. Select **Move to Recycle Bin**.

**You should see:** most USB sticks have no Recycle Bin. Then Glancelot says "This drive has no Recycle Bin that can take it, so it was left in place. Nothing was deleted.", and the file is still on the stick. If the stick has a Recycle Bin, the file is in it. A file that is gone for good is a fail.

## 3. Hard disk

**List C** (good to have).

1. Copy the folder `many` to the hard disk, into a new folder named `glancelot-hdd`.
2. Restart the PC, so that Windows has no photo in memory.
3. Open Glancelot from the Start menu.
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

**List C** (good to have).

1. Copy the folder `many` to the share, into a new folder named `glancelot-share`.
2. In Explorer, open `glancelot-share\many` on the share.
3. Drag a photo from it onto the Glancelot window.
4. Click the picture once.
5. Repeat steps 6 to 8 of check 3.

**You should see:** the photo you dragged, then the grid of its folder. The window reacts all the time, even if photos come slowly.

6. In Explorer, copy `C:\GlancelotTest\photos\photo-12.jpg` into `many` on the share.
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

## 5. FAT32 and exFAT: moving and comparing

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)). It uses a virtual disk in place of a stick.

Many cards and sticks use these. They keep less about a file than your PC's drive does, so this check matters. **Formatting erases the stick**, so use one with nothing on it that you need.

1. In Explorer, right-click the stick, choose **Format**, **File system** **FAT32**, **Start**. Check the drive letter twice before you confirm. If Windows doesn't offer FAT32 (large sticks), write that down and do exFAT only.
2. Make `glancelot-fat` on the stick, and copy `photo-10.jpg` from `photos` into it.
3. Make `C:\GlancelotTest\fat` and copy `photo-01.jpg` to `photo-05.jpg` into it.
4. Drag `photo-01.jpg` from `fat` onto Glancelot, click it and press **3** (3 stars). Wait two seconds.
5. Press **G**, **Ctrl+A**, then **Ctrl+X**.
6. Drag `photo-10.jpg` from `glancelot-fat` onto the window, click it, press **G** and then **Ctrl+V**. If the question offers **The selected files and the files that belong with them**, choose it. Select **Move here**.

**You should see:** all five photos on the stick, none left in `fat`, and `photo-01.jpg` still has three stars. If a message says that something wasn't moved, write its words: the original must then still be in `fat`.

Then, in Explorer, copy `photo-11.jpg` from `photos` into `fat`. You need it in step 9.

7. In the stick's folder, press **Home**, **Shift+Right** and **Alt+C**. Press **L**, then zoom with **+**.
8. While the comparison is open, rename the **right** photo (`photo-02.jpg`) in Explorer. Not the left one: its stars are in a file beside it.

**You should see:** two photos side by side. After the rename the pane shows that photo again under its new name, maybe after a short blank, or says that it is gone. It never shows the other photo under its name.

9. Press **Escape**, **Ctrl+A**, then **Ctrl+X**. Drag `photo-11.jpg` from `fat` onto the window, click it, press **G** and then **Ctrl+V**. Select **Move here**. Copy nothing in Explorer between **Ctrl+X** and **Ctrl+V**.

**You should see:** every photo back in `fat` and opening, with the stars.

10. Format the stick again with **exFAT** and do steps 2 to 9 again, with a new folder `fat2` in place of `fat`.

## 6. A stick pulled while marks are written

**List A** (you).

Use a stick with nothing that you need. Pulling it while it writes can damage the stick's file list.

1. Drag a photo from `many-marks` **on the stick** onto the window, not from the folder on your PC. Click the picture once.
2. Press **G**, **Ctrl+A**, then **3**. After two seconds, pull the stick out.

**You should see:** Glancelot stays responsive and says that marks weren't saved, with a photo name. Nothing crashes.

Don't close that message: Glancelot offers only those marks again whose message is still open.

3. Plug the stick in again. If Windows offers to scan it, that is fine.
4. Open several photos from it.

**You should see:** every photo opens. Some have three stars, some don't.

Did Windows give the stick another drive letter than before? Then Glancelot looks for the photos in the wrong place. Write that down and stop this check here.

5. Leave the stick in. Close Glancelot with the X of its window. If it stays open because of the message, close it with the same X once more.
6. Start Glancelot again from the Start menu.

**You should see:** a notice such as "The marks for 900 photos in “many-marks” weren't saved when Glancelot closed.", with **Save them now**. The command **Marks that weren't saved** (**Ctrl+Shift+P**) shows them again, if you have closed the notice.

7. Select **Save them now** and wait until Glancelot has finished.
8. Open the folder `many-marks` on the stick again, press **G**, and look at the first and the last photos (**Home**, **End**).

**You should see:** three stars on them. If a notice names photos that were left out, write down its words.

## 7. Signing out with a slow stick

**List C** (good to have). Automated tests and an agent cover closing the window while marks are saved.

Do check 9 of [Explorer, clipboard and Recycle Bin](windows-integration.md#9-sign-out-while-marks-are-being-saved), with the folder `many-marks` on the stick in place of `many`. Use a slow stick if you have one.

**You should see:** the same as there. Windows waits or signs out, and no photo is damaged.

## Clean up

1. If you did check 3, check that the storage profile is back to **Auto**.
2. If you did check 3 or 4: open the folder that your photos came from and check that they're still there. If one is missing, stop: delete nothing, and move it back first.
3. Check that the folders in the next step hold only the test pictures and the copies.
4. Delete the folders `glancelot-usb`, `glancelot-hdd`, `glancelot-share`, `glancelot-fat` and `many-marks` on the stick, and the folders `many`, `fat` and `fat2` in `C:\GlancelotTest`. Not each of them exists: that depends on the checks you did. Read each name before you delete it.

## Results

| Check | Date | Build | Drive (type only) | Result | What you saw | Finding ID |
| --- | --- | --- | --- | --- | --- | --- |
| 1. A drive that goes away | | | | | | |
| 2. Delete on the stick | | | | | | |
| 3. Hard disk | | | | | | |
| 4. Network share | | | | | | |
| 5. FAT32 and exFAT | | | | | | |
| 6. A stick pulled while marks are written | | | | | | |
| 7. Signing out with a slow stick | | | | | | |
