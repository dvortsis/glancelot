# Smoothness at 60 and 144 Hz

**You need:** any Windows PC with its normal graphics card. For check 2 a screen that can run at 120 Hz or more. **Time:** 15 minutes.

**What this checks:** that moving a photo and stepping through photos keeps up with your screen. The test machines draw without a graphics card, so only your PC can show this.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md), then the "Set up" of [Clean photos and speed](photo-quality.md). It makes six large pictures and the command `Test-Speed`. Keep that PowerShell window open. Close programs that use the graphics card, such as a game or a video.

**What the printed line means:** "gaps" are the times between two pictures on the screen while the photo moves. At 60 Hz the screen shows one every 17 ms, at 144 Hz one every 7 ms. "Usual" is the middle value, "slow" is the value that 95 of 100 stay under.

## 1. At 60 Hz

**List A** (you).

1. Open Windows **Settings > System > Display > Advanced display**. Write down the refresh rate, then choose **60 Hz**.
2. In PowerShell, type `Test-Speed pan60` and press **Enter**.
3. Maximize the window and click the picture once.
4. Press **Ctrl+1** (Actual size).
5. Hold the left mouse button and move the picture in circles for ten seconds without stopping.

**You should see:** the picture follows the pointer evenly, without jumps or tearing.

6. Close Glancelot.

**You should see:** a line with at least 200 gaps and a usual gap of about 17 ms. A usual gap of about 33 ms is a fail: every second picture is missing. Write the whole line down.

## 2. At 120, 144 Hz or more

**List A** (you).

1. In **Advanced display**, choose your highest rate. Write it down.
2. Run `Test-Speed pan144` and do steps 3 to 6 of check 1.

**You should see:** clearly smoother than at 60 Hz. At 144 Hz a usual gap of about 7 or 8 ms (an ordinary mouse reports its place about 125 times a second, which can make it 8). A usual gap of 14 ms or more is a fail.

No such screen? Mark **I don't have that**.

## 3. Hold Next

**List A** (you).

Use copies of about 30 large photos of your own, some upright and some wide. This step only looks at them.

1. Copy them into a new folder `C:\GlancelotTest\pacing` (**Ctrl+C** and **Ctrl+V** in Explorer, never drag). Check that the originals are still in their place.
2. Open Glancelot from the Start menu and drag the first photo of `pacing` onto it. Click the picture.
3. Hold the **Right** arrow key until you are near the end, then let go.
4. Go back with **Left** in the same way.

**You should see:** photos follow one another without a flash of an earlier photo, and without a black screen between them. It stops at once when you let go, and the last photo turns sharp.

## 4. A photo that doesn't move costs nothing

**List A** (you).

1. Open one photo, press **F** (Fit image) and leave the mouse still.
2. Press **Ctrl+Shift+Esc**, select **Details** and find `glancelot.exe`. If there is no column **GPU**, right-click a column head, choose **Select columns** and tick **GPU**.
3. Wait ten seconds and watch the numbers.

**You should see:** **CPU** and **GPU** of Glancelot stay at or near 0.

## Clean up

Set the refresh rate back. Delete `C:\GlancelotTest\pacing`, `C:\GlancelotTest\rings`, `C:\GlancelotTest\speed-settings` and the `speed-….json` files. Check the names first.

## Results

Write the graphics card and the screen size here: ______________________

| Check | Date | Build | Pass | Fail | I don't have that | What you saw (with the printed line) | Finding ID |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1. At 60 Hz | | | ☐ | ☐ | ☐ | | |
| 2. At the highest rate | | | ☐ | ☐ | ☐ | | |
| 3. Hold Next | | | ☐ | ☐ | ☐ | | |
| 4. A still photo | | | ☐ | ☐ | ☐ | | |
