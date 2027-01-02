# Smoothness at 60 and 144 Hz

**You need:** any Windows PC with its normal graphics card. Best is a screen that can run at 120 Hz or more. **Time:** 5 minutes for checks 1 and 2, 5 for check 3.

**What this checks:** that moving a photo and stepping through photos keeps up with your screen. The test machines draw without a graphics card, so only your PC can show this.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md). Checks 1 and 2 go on right after checks 1 and 2 of [Clean photos and speed](photo-quality.md), in the same PowerShell window. Close programs that use the graphics card, such as a game or a video.

**What the printed line means:** "gaps" are the times between two pictures on the screen while the photo moves. At 60 Hz the screen shows one every 17 ms, at 144 Hz one every 7 ms. "Usual" is the middle value, "slow" is the value that 95 of 100 stay under.

## 1. At your highest rate

**List A** (you).

You have already done this run: it is the line `actual` of [Clean photos and speed](photo-quality.md), check 2. Nothing to start here, only read the line. Write the refresh rate beside it.

**You should see:** the usual gap fits your screen.

| Your screen | Usual gap | A fail |
| --- | --- | --- |
| 144 Hz | About 7 or 8 ms. An ordinary mouse reports its place about 125 times a second, which can make it 8 | 14 ms or more |
| 60 Hz | About 17 ms | About 33 ms: every second picture is missing |

For another rate, divide 1000 by it: 120 Hz gives about 8 ms. About twice as much is a fail. On a screen faster than 144 Hz, 8 ms is no fail: that is the mouse.

## 2. At 60 Hz

**List A** (you). Is 60 Hz your highest rate? Then check 1 was this one already: leave it out.

1. In **Settings > System > Display > Advanced display**, choose **60 Hz**.
2. In PowerShell, type `Test-Speed pan60` and press **Enter**.
3. Maximize the window and click the picture once.
4. Press **Ctrl+1** (Actual size).
5. Hold the left mouse button and move the picture in circles for ten seconds without stopping.

**You should see:** the picture follows the pointer evenly, without jumps or tearing. At the highest rate it was clearly smoother.

6. Close Glancelot.

**You should see:** a line with at least 200 gaps and a usual gap of about 17 ms. About 33 ms is a fail. Write the whole line down.

7. Set the refresh rate back to what you wrote down.

## 3. Hold Next

**List A** (you).

This uses the copies of your own photos in `C:\GlancelotTest\own`. [Opening photos](decoding.md), check 1, tells you how they get there; do that one first. This step only looks at them.

1. Open Glancelot from the Start menu, if it isn't open.
2. Drag the first photo of `own` onto it. Click the picture.
3. Hold the **Right** arrow key until you are near the end, then let go.
4. Go back with **Left** in the same way.

**You should see:** photos follow one another without a flash of an earlier photo, and without a black screen between them. It stops at once when you let go, and the last photo turns sharp.

## Clean up

Check that the refresh rate is back to what you wrote down. The test files and the copies in `own` go at the very end, with "Clean up" in the [README](README.md). It first has you look whether your originals are still there.

## Results

Write the graphics card and the screen size here: ______________________

| Check | Date | Build | Pass | Fail | I don't have that | What you saw (with the printed line) | Finding ID |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1. At the highest rate: ____ Hz | | | ☐ | ☐ | ☐ | | |
| 2. At 60 Hz | | | ☐ | ☐ | ☐ | | |
| 3. Hold Next | | | ☐ | ☐ | ☐ | | |
