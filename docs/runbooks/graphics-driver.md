# Graphics driver restart, sleep, dock and remote desktop

**You need:** any Windows PC with its normal graphics card. **Time:** 25 minutes for checks 1 to 4, and 10 for check 5. Checks 6 to 9 are extra, 20 minutes.

**What this checks:** when Windows takes the graphics card away and gives it back, Glancelot shows the same photo again, at the same zoom and place, and says what is wrong if it can't.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md).

## Before you start

- **Save your work in every other program.** A driver restart can upset other programs, and several in a short time can make Windows stop the PC.
- **Wait two full minutes between checks.** Glancelot counts the losses of the last minute, also after a restart of the app.
- Restart the driver with **Ctrl+Windows+Shift+B**. The screen goes black for a moment, sometimes with a beep. Never press it more than four times in a row.
- Some PCs don't tell programs about the restart. If Glancelot simply keeps showing the photo, that is a pass; write "nothing happened in Glancelot".

## Set up

1. Drag `C:\GlancelotTest\photos\photo-01.jpg` onto Glancelot and click the picture.
2. Press **Ctrl+Shift+P**, type `200` and click **Zoom to 200%**. Drag the photo so that a corner of the number is near the middle.

## 1. One restart, zoomed in

1. Press **Ctrl+Windows+Shift+B** once. Don't touch mouse or keyboard for ten seconds.
2. Write down whether the photo came back by itself. Either answer is fine.
3. Move the mouse and drag the photo a little.

**You should see:** the same photo, the same zoom and the same place. A short line "The graphics card stopped. The photo comes back in a moment." may show. No black or empty window stays.

## 2. Three windows

1. With two monitors, press **F8**. The photo also shows on the second monitor.
2. Click the main window. Press **Ctrl+Shift+P**, type `reference` and click **Pin this photo in a reference window**.
3. Press the **Right** arrow key once, so that the windows differ.
4. Restart the driver once, wait ten seconds and move the mouse over each window.

**You should see:** every window shows its own photo again. With one monitor, do this with the main and the reference window only.

5. Close the reference window, and press **F8** again to close the second screen.

## 3. A comparison

1. Press **G**, then **Home**, then **Shift+Right** to select two photos, then **Alt+C**.
2. Restart the driver once and wait ten seconds.

**You should see:** both photos again, side by side. Press **Escape** to close.

## 4. The message, with large text and a screen reader

Wait two minutes first.

1. In **Settings > Appearance > Text size**, choose **200%**. If 150% is the largest choice, write the build down and use 150%.
2. If you have NVDA, start it. Narrator (**Ctrl+Windows+Enter**) will do; write which one you used.
3. Restart the driver four times, about ten seconds apart, all within one minute.

**You should see** one of these three. Write down which:

- A message **"The graphics card isn't responding"** with **Try again** and **Close Glancelot**.
- A line that the photo "was left out, because the graphics card stopped each time it was shown", with **Try again**. This is meant to happen. Press **Try again** and the photo comes back.
- Nothing: the photo stays. Your PC doesn't tell Glancelot.

If the message shows, go on:

4. Check that all its text and both buttons are on the screen.
5. Listen: the screen reader says the title and the text. Press **Tab**: it names each button.
6. Press **Try again**.

**You should see:** the photo again, or a button that counts down "Try again in … s" and then tries by itself. Nothing is lost.

7. Set **Text size** back to what you had.

## 5. Sleep, and lock

1. With a zoomed photo shown, choose **Start > Power > Sleep**. Wait a minute and wake the PC.
2. Then press **Windows+L**, wait ten seconds and sign in.

**You should see:** both times the same photo, zoom and place, no message, and the arrow keys work.

## 6. The driver switched off and on (extra)

Do this only if you can work on a screen with low resolution for a minute.

1. Right-click **Start**, choose **Device Manager**, open **Display adapters**.
2. Right-click your graphics card and choose **Disable device**, then **Yes**.
3. Look at Glancelot and move the photo.
4. Right-click the card again and choose **Enable device**.

**You should see:** the photo both times. While the driver is off it may move slowly; that is expected. A message is not expected. If a driver update is waiting anyway, install it with Glancelot open and expect the same.

## 7. Dock or external graphics card (extra)

1. With a photo shown, unplug the dock or the external card. Wait ten seconds, and plug it in again.

**You should see:** the same photo both times, in a window you can reach.

## 8. Remote desktop (extra)

Needs a second PC and Windows Pro on this one.

1. With a photo shown, connect from the other PC with **Remote Desktop**. Move the photo, then disconnect and sign in here again.

**You should see:** the photo both times, maybe slower while connected.

## 9. HDR switched on and off (extra)

1. With a photo shown, switch **HDR** on in **Settings > System > Display**, wait ten seconds, and switch it off.

**You should see:** the photo stays, at the same place. Colours are checked in [Colours of each monitor](monitor-colours.md), not here.

## Results

| Check | Date | Build | Pass | Fail | I don't have that | What you saw | Finding ID |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1. One restart, zoomed in | | | ☐ | ☐ | ☐ | | |
| 2. Three windows | | | ☐ | ☐ | ☐ | | |
| 3. A comparison | | | ☐ | ☐ | ☐ | | |
| 4. The message | | | ☐ | ☐ | ☐ | | |
| 5. Sleep and lock | | | ☐ | ☐ | ☐ | | |
| 6. Driver off and on | | | ☐ | ☐ | ☐ | | |
| 7. Dock or external card | | | ☐ | ☐ | ☐ | | |
| 8. Remote desktop | | | ☐ | ☐ | ☐ | | |
| 9. HDR | | | ☐ | ☐ | ☐ | | |
