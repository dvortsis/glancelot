# Opening photos

**You need:** any Windows PC and copies of about 30 photos from your own camera or phone. **Time:** 2 minutes for check 1, 2 for check 2.

**What this checks:** Glancelot opens photos in a separate helper program, so that a damaged file can't stop the viewer. Here you see whether photos from your own camera show right, and whether the helper goes away. Bad files, fast stepping and a file that changes while it's open are left to the automated tests.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md).

## 1. Your own photos

**List A** (you).

The folder `C:\GlancelotTest\own` is there from "Prepare once", and empty.

1. In Explorer, open a folder with photos of your own. Select about 30 large ones, some upright and some wide. Among them one taken upright with a phone, one from your camera, and a RAW file if you have one.
2. Press **Ctrl+C**. Don't drag them: on the same drive, dragging moves them.
3. Open `C:\GlancelotTest\own` and press **Ctrl+V**.
4. Go back to the folder the photos came from and check that they're still there. If one is missing, move it back and start again.
5. Drag the first copy from `own` onto the window.
6. Click the picture once.
7. Go through the others with the **Right** arrow key, one press for each.

**You should see:** each photo upright and in natural colours. A RAW file shows the preview that the camera stored in it, so it can look different from your RAW editor.

**If it goes wrong, note:** the camera model and the file type, such as "Nikon Z6, .nef". Don't add the photo to the repository.

HEIC, AVIF and JPEG XL files don't open in this version. That isn't a fail. [Current supported capabilities](../SUPPORTED-CAPABILITIES.md#image-formats) lists the formats.

Go on with [Hold Next](frame-pacing.md#3-hold-next). It uses the same copies.

## 2. Nothing stays behind

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

Skip this while a build or test runs on this PC, because tests start the same helper.

1. Close every Glancelot window.
2. Wait ten seconds.
3. Press **Ctrl+Shift+Esc** to open the Task Manager.
4. Select **Details** and look for names that start with `glancelot`.

**You should see:** none.

## Clean up

Leave the folder `own` for now: [Colours of each monitor](monitor-colours.md) uses it too. When you've finished all checks:

1. Open the folder that your photos came from and check that they're still there. If one is missing, stop: delete nothing, and move it back first.
2. Open `C:\GlancelotTest\own` and check that it holds only the copies.
3. Delete the folder `C:\GlancelotTest\own`. Check the name first.

## Results

| Check | Date | Build | Result | What you saw | Finding ID |
| --- | --- | --- | --- | --- | --- |
| 1. Your own photos | | | | | |
| 2. Nothing stays behind | | | | | |
