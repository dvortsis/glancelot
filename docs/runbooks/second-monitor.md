# Second monitor

**You need:** two monitors on one Windows PC. Best are two with a different scale and refresh rate, for example 150% at 144 Hz and 100% at 60 Hz. **Time:** 15 minutes for part A, 15 more for part B (optional).

**No second monitor?** Write `not runnable without a second monitor` for every check. If both have the same refresh rate, run the checks and add "same refresh rate".

**What this checks:** moving the window between monitors, showing the photo alone on the second one, and what happens when a cable comes out.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md).

## Set up

1. Open Windows **Settings > System > Display**.
2. Under **Multiple displays**, choose **Extend these displays**.
3. Write down the **Scale** of each monitor.
4. Give the monitors a different scale, for example 150% and 100%.
5. Drag `C:\GlancelotTest\photos\photo-01.jpg` onto the Glancelot window.
6. Click the picture once.
7. Put the Glancelot window on your main display, the one Windows marks **Make this my main display**.

## Part A

**List A** (you): checks 1 to 5.

### 1. Unplug and plug in again

1. Press **F8**. The photo shows alone on the second monitor.
2. Click the main Glancelot window.
3. Unplug the second monitor's cable. Turning the monitor off is not the same on every model.

**You should see:** the photo's extra window closes. The main window still shows the photo and reacts to the arrow keys. No window is out of reach.

4. Plug the cable in again and wait until Windows shows both monitors.

**You should see:** the second monitor stays free. Glancelot doesn't open there by itself.

5. Press **F8** twice, to open and close it.

**You should see:** the photo on the second monitor again, then not.

### 2. Move the window between the scales

1. Drag the Glancelot window slowly to the second monitor.
2. Stop halfway for a moment, then go on.
3. Press **F11** for full screen, then **Escape**.
4. Drag the window back.

**You should see:** text and buttons adapt to each monitor and stay sharp. The window doesn't jump back, grow at each move or lose its buttons.

### 3. Exact pixels on both monitors

1. Drag `C:\GlancelotTest\pixels\grid-800x600.png` onto the window.
2. Do check 1 of [Exact pixels and display scaling](pixels-and-scaling.md).
3. Drag the window to the other monitor. Don't press **Ctrl+1** again.
4. Wait three seconds without moving the mouse.
5. Take the screenshot and count again.
6. Drag the window back to your main display.

**You should see:** `100%`, pure black and white dots and a difference of 799, on both monitors.

### 4. A clean picture for the audience

1. Drag `photo-01.jpg` onto the main window.
2. Click the picture once.
3. Press **F8**.
4. Click the main window.
5. Press the **Right** arrow key a few times.
6. Press **Ctrl+,** to open Settings.
7. Close Settings with **Escape**.
8. Click the photo on the second monitor and press **Escape**.

**You should see:** the second monitor shows only the photo and follows each step. Settings opens on the main monitor. The last **Escape** closes the extra window and nothing else.

Note which window reacts to the arrow keys directly after **F8**, before you click. There is no right answer; we want to know.

### 5. Close there, start with one monitor

1. Drag the Glancelot window to the second monitor and close it there.
2. Unplug the second monitor.
3. Start Glancelot again from the Start menu.

**You should see:** the window opens completely on the remaining monitor.

4. Plug the second monitor in again.
5. If the window isn't on your main display, drag it there.

## Part B (optional)

**List C** (good to have).

These checks use one page: press **Ctrl+,**, select **Browsing**, then **Displays and workspaces…**. Press the keys in the main Glancelot window: click it first if the photo on the second monitor was the last thing you used. Close the page with **Escape** when a step needs the main window.

Before you start, drag `photo-01.jpg` onto the main window and click the picture once.

### 6. The list of displays

1. On the **Displays** tab, open the list under **Presentation display** and select each monitor in turn.
2. Compare the scale and Hz below it with Windows. 150% is shown as 1.5×. The size is the Windows resolution divided by the scale: 2560 × 1440 at 150% is shown as 1707 × 960. Windows has the Hz under **Advanced display**.
3. Select **Identify**.

**You should see:** the right numbers, and for about three seconds a label on each monitor.

### 7. A panel on the second monitor

1. If the folder panel isn't visible in the main window, press **Ctrl+B**.
2. Open the page. On the **Panes** tab, choose the second monitor under **Pane destination**.
3. Under **Tree**, select **Detach to selected display**.
4. Drag the new window by its title **Tree**, and click a folder in it.
5. Unplug the second monitor.

**You should see:** the folder panel in its own window that you can use. After you unplug, it's on the remaining monitor.

6. Open **Displays and workspaces…** again and select **Recover all panes to controller**.
7. Plug the monitor in again.

**You should see:** the folder panel back in the main window. Move the mouse if the panel is hidden. "Controller" is the main Glancelot window.

### 8. Swap, scale and presets

1. Press **F8**, then click the main window.
2. Open the page. On the **Displays** tab, select **Swap with controller**.

**You should see:** the main window and the photo change places.

3. Select **Swap with controller** again.
4. On the **Presentation** tab, set **Image scale** to **Actual size (1:1)**.

**You should see:** the photo on the second monitor at actual size. The main window doesn't change.

5. On the **Presets** tab, type `runbook` under **Preset name** and select **Create preset**.
6. On the **Presentation** tab, set **Image scale** to **Shrink to fit**.
7. On the **Presets** tab, choose `runbook` and select **Apply**.

**You should see:** actual size again on the second monitor.

8. Close Glancelot and start it again.

**You should see:** the preset `runbook` is still in the list. The second monitor stays free until you press **F8**.

### 9. Memory

1. Drag `photo-01.jpg` onto the main window.
2. Press **Ctrl+Shift+Esc** and find Glancelot in the Task Manager.
3. Click the picture in Glancelot once.
4. Press **F8** 10 times and wait 10 seconds. Write down the memory.
5. Press **F8** 20 more times and wait 10 seconds. Write it down again.

**You should see:** about the same number both times. A number that keeps growing is a fail.

## Later, not now

Colours for each monitor have a [runbook of their own](monitor-colours.md), smoothness has [Smoothness at 60 and 144 Hz](frame-pacing.md), and sleep, wake and HDR are in [Graphics driver restart](graphics-driver.md). On Linux with Wayland, the desktop decides where windows go, so choosing a monitor in Glancelot isn't available there.

## Clean up

1. On the **Presets** tab, select **Reset monitor preferences…**, then **Reset preferences**.
2. Set the scale of both monitors back to what you wrote down.

## Results

Write the setup once: main monitor ____% at ____ Hz, second monitor ____% at ____ Hz.

| Check | Date | Build | Result | What you saw | Finding ID |
| --- | --- | --- | --- | --- | --- |
| 1. Unplug and plug in again | | | | | |
| 2. Move the window between the scales | | | | | |
| 3. Exact pixels on both monitors | | | | | |
| 4. A clean picture for the audience | | | | | |
| 5. Close there, start with one monitor | | | | | |
| 6. The list of displays | | | | | |
| 7. A panel on the second monitor | | | | | |
| 8. Swap, scale and presets | | | | | |
| 9. Memory | | | | | |
