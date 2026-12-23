# Opening photos

**You need:** any Windows PC. For check 4, copies of a few photos from your own camera or phone. **Time:** 10 minutes.

**What this checks:** Glancelot opens photos in a separate helper program, so that a damaged file can't stop the viewer. Here you see whether the right photo shows, whether bad files give a clear message, and whether the helper goes away.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md).

## 1. Broken files

1. Drag `1-good.jpg` from `C:\GlancelotTest\broken` onto the Glancelot window.
2. Press the **Right** arrow key once.
3. Read the message.
4. Repeat steps 2 and 3 until you reach `6-good.jpg`.

**You should see:**

| File | Message or picture |
| --- | --- |
| `1-good.jpg` | The number 1 |
| `2-empty.jpg` | "This file is empty (0 bytes). Copy or download it again." |
| `3-text.jpg` | "This file isn't a photo Glancelot can read. It may be damaged, or its name may have the wrong extension." |
| `4-cut-short.jpg` | Either a message that the photo is damaged or incomplete, or the picture with its lower part missing or grey. Note which |
| `5-too-large.png` | "This photo is too large. Glancelot opens photos of up to about 67 megapixels." |
| `6-good.jpg` | The number 6 |

The window stays usable all the time. An error never shows the previous picture under the new name.

## 2. Go fast

1. Drag `photo-01.jpg` from `C:\GlancelotTest\photos` onto the window.
2. Press the **Right** arrow key 15 times, as fast as you can.
3. Wait one second.
4. Compare the number in the picture with the count at the bottom, for example "7 of 20".
5. Do the same with the **Left** arrow key.
6. Repeat steps 2 to 5 three times.

**You should see:** the same number in the picture and in the count, every time. The pictures stop changing soon after the last key press.

Good to know: holding the key down moves only one photo in this version. That isn't a fail of this check.

## 3. A photo that changes while it's open

This replaces a test file, never a photo of yours.

1. Drag `current.jpg` from `C:\GlancelotTest\swap` onto the window. It shows the number 1.
2. In Explorer, copy `current.jpg` from `swap-good`.
3. Paste it into `swap`, and select **Replace the file in the destination**.

**You should see:** the number 5 in Glancelot within a few seconds, without a key press.

4. Copy `current.jpg` from `swap-bad`.
5. Paste it into `swap`, and replace the file again.

**You should see:** the number 5 stays, with a message that starts "This photo changed on disk, and the new version can't be shown."

## 4. Your own photos

1. Make the folder `C:\GlancelotTest\own`.
2. Copy a few photos into it: one taken upright with a phone, one from your camera, a RAW file if you have one.
3. Drag one of the copies onto the window.
4. Go through the others with the **Right** arrow key.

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

Delete the folder `C:\GlancelotTest\own`. It holds only copies.

## Results

| Check | Date | Build | Result | What you saw | Finding ID |
| --- | --- | --- | --- | --- | --- |
| 1. Broken files | | | | | |
| 2. Go fast | | | | | |
| 3. A photo that changes while it's open | | | | | |
| 4. Your own photos | | | | | |
| 5. Nothing stays behind | | | | | |
