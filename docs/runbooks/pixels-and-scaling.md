# Exact pixels and display scaling

**You need:** any Windows PC. **Time:** 3 minutes for check 1, 12 for the others.

**What this checks:** at "actual size", one pixel of the photo is exactly one pixel of your screen, whatever scale Windows uses. Photographers judge sharpness this way, so a small error here matters.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md).

## Set up

1. Open Windows **Settings > System > Display**.
2. Write down the current **Scale**, so that you can set it back.
3. If **HDR** is on, turn it off for this check. It changes the colours in screenshots.

## 1. Actual size at your normal scale

**List A** (you). With a second monitor you do this once, in [Second monitor](second-monitor.md), check 3. Without one, do it in one sitting with photos and speed.

1. Drag `C:\GlancelotTest\pixels\grid-800x600.png` onto the Glancelot window.
2. Click the picture once.
3. Maximize the window.
4. Press **Ctrl+1** (Actual size). In builds before the rating keys it was **1**; **F1** shows the current one.
5. Look at the button with the percentage at the bottom. Move the mouse if the bar is hidden.

**You should see:** `100%`.

6. Wait three seconds without moving the mouse, so that the bars hide.
7. Press **Alt+Print Screen**. This copies a picture of the window.
8. Open Paint and press **Ctrl+V**.
9. In Paint, zoom to 800% at the top left corner of the red edge.

**You should see:** single dots that are pure black or pure white, all of the same size, and a red edge one dot wide. Grey dots, or rows that are wider than others, are a fail.

10. Hold the mouse over the red edge at the left. Write down the first number that Paint shows at the bottom.
11. Do the same at the red edge at the right.

**You should see:** a difference of exactly 799 between the two numbers.

**If it goes wrong, note:** the scale, the two numbers, and save the Paint picture. It shows only the test picture and the Glancelot window.

## 2. The same at other scales

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

Do this for 150%, 125%, 175%, 100% and 200%, in this order. Skip the one from check 1. Not every screen offers every scale; write `not runnable without a screen that offers this scale` for those.

1. Change **Scale** in Windows.
2. Leave Glancelot open and look at it.

**You should see:** text and buttons change size and stay sharp. No restart is needed.

3. Repeat the steps of check 1.

## 3. The window at 150%

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Set **Scale** to 150%.
2. If the window is maximized, restore it first with the button at the top right.
3. If the Glancelot window has Windows' own title bar, press **Ctrl+F11** to hide it.
4. Drag the top bar to move the window.
5. Drag a corner until the window doesn't get smaller.
6. Maximize the window with the button at the top right.
7. Restore it with the same button.
8. If you pressed **Ctrl+F11** in step 3, press it again.

**You should see:** the window moves and changes size normally. In the smallest window the minimize, maximize and close buttons are complete and work. When maximized, the window fills the screen without a gap and doesn't cover the taskbar.

## 4. Quick look at actual size

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Drag `C:\GlancelotTest\photos\photo-01.jpg` onto the window.
2. Click the picture once.
3. Hold the right mouse button on the edge of the number.
4. Release it.
5. Hold the **Z** key, then release it.

**You should see:** both times the picture at 100% while you hold, with the same spot under the pointer, and exactly the earlier view when you release.

## Clean up

Set **Scale** and **HDR** back to what you wrote down.

## Results

| Check | Date | Build | Result | What you saw (with the two numbers) | Finding ID |
| --- | --- | --- | --- | --- | --- |
| 1. Actual size at your normal scale: ____% | | | | | |
| 2a. 150% | | | | | |
| 2b. 125% | | | | | |
| 2c. 175% | | | | | |
| 2d. 100% | | | | | |
| 2e. 200% | | | | | |
| 3. The window at 150% | | | | | |
| 4. Quick look at actual size | | | | | |
