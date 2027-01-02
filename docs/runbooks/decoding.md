# Opening photos

**You need:** any Windows PC. For check 4, copies of a few photos from your own camera or phone. **Time:** 10 minutes.

**What this checks:** Glancelot opens photos in a separate helper program, so that a damaged file can't stop the viewer. Here you see whether the right photo shows, whether bad files give a clear message, and whether the helper goes away.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md).

## 1. Broken files

1. Drag `1-good.jpg` from `C:\GlancelotTest\broken` onto the Glancelot window.
2. Click the picture once.
3. Press the **Right** arrow key once.
4. Read the message.
5. Repeat steps 3 and 4 until you reach `6-good.jpg`.

**You should see:**

| File | Message or picture |
| --- | --- |
| `1-good.jpg` | The number 1 |
| `2-empty.jpg` | "This file is empty (0 bytes). Copy or download it again." |
| `3-text.jpg` | "This file isn't a photo Glancelot can read. It may be damaged, or its name may have the wrong extension." |
| `4-cut-short.jpg` | The picture with its lower part missing or grey, and the line "This photo is incomplete: part of its picture data is missing. Look for another copy of the file." Or the message "This photo is damaged or incomplete. Try another copy of the file." Note which |
| `5-too-large.png` | "This photo is too large. Glancelot opens photos of up to about 67 megapixels." |
| `6-good.jpg` | The number 6 |

The window stays usable all the time. An error never shows the previous picture under the new name.

## 2. Go fast

1. Drag `photo-01.jpg` from `C:\GlancelotTest\photos` onto the window.
2. Click the picture once.
3. Press the **Right** arrow key 15 times, as fast as you can.
4. Wait one second.
5. Compare the number in the picture with the count at the bottom, for example "7 of 20".
6. Do the same with the **Left** arrow key.
7. Repeat steps 3 to 6 three times.

**You should see:** the same number in the picture and in the count, every time. The pictures stop changing soon after the last key press.

Good to know: you can also hold the key down. It goes on through the photos and stops as soon as you let go.

## 3. A photo that changes while it's open

This replaces a test file, never a photo of yours. On a second try, first copy `current.jpg` from `swap-good` back into `swap`; step 1 then shows the number 5.

1. Drag `current.jpg` from `C:\GlancelotTest\swap` onto the window. It shows the number 1.
2. In Explorer, open `swap-good`, select `current.jpg` and press **Ctrl+C**.
3. Open `C:\GlancelotTest\swap` and check that this is the folder Explorer shows. If it isn't, stop.
4. Press **Ctrl+V**, and select **Replace the file in the destination**.

**You should see:** the number 5 in Glancelot within a few seconds, without a key press.

5. Open `swap-bad`, select `current.jpg` and press **Ctrl+C**.
6. Open `C:\GlancelotTest\swap` again and check the folder.
7. Press **Ctrl+V**, and replace the file again.

**You should see:** the number 5 stays, with a message that starts "This photo changed on disk, and the new version can't be shown."

## 4. Your own photos

1. Make the folder `C:\GlancelotTest\own`.
2. In Explorer, open a folder with photos of your own. Select a few: one taken upright with a phone, one from your camera, a RAW file if you have one.
3. Press **Ctrl+C**. Don't drag them: on the same drive, dragging moves them.
4. Open `C:\GlancelotTest\own` and press **Ctrl+V**.
5. Go back to the folder the photos came from and check that they're still there. If one is missing, move it back and start again.
6. Drag one of the copies from `own` onto the window.
7. Click the picture once.
8. Go through the others with the **Right** arrow key.

**You should see:** each photo upright and in natural colours. A RAW file shows the preview that the camera stored in it, so it can look different from your RAW editor.

**If it goes wrong, note:** the camera model and the file type, such as "Nikon Z6, .nef". Don't add the photo to the repository.

HEIC, AVIF and JPEG XL files don't open in this version. That isn't a fail. [Current supported capabilities](../SUPPORTED-CAPABILITIES.md#image-formats) lists the formats.

## 5. Nothing stays behind

Skip this while a build or test runs on this PC, because tests start the same helper.

1. Close every Glancelot window.
2. Wait ten seconds.
3. Press **Ctrl+Shift+Esc** to open the Task Manager.
4. Select **Details** and look for names that start with `glancelot`.

**You should see:** none.

## Clean up

1. Open the folder that your photos came from and check that they're still there. If one is missing, stop: delete nothing, and move it back first.
2. Open `C:\GlancelotTest\own` and check that it holds only the copies.
3. Delete the folder `C:\GlancelotTest\own`. Check the name first.

## Results

| Check | Date | Build | Result | What you saw | Finding ID |
| --- | --- | --- | --- | --- | --- |
| 1. Broken files | | | | | |
| 2. Go fast | | | | | |
| 3. A photo that changes while it's open | | | | | |
| 4. Your own photos | | | | | |
| 5. Nothing stays behind | | | | | |
