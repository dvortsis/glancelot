# Graphics driver restart, sleep, dock and remote desktop

**You need:** any Windows PC with its normal graphics card. **Time:** 15 minutes for checks 1 and 3 (list A). Checks 4, 5, 6 and 8 are good to have (list C), 25 minutes. Check 7 is done by an agent (list B).

**What this checks:** when Windows takes the graphics card away and gives it back, Glancelot shows the same photo again, at the same zoom and place, and says what is wrong if it can't.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md).

## Before you start

- **Save your work in every other program.** A driver restart can upset other programs, and several in a short time can make Windows stop the PC.
- **Wait two full minutes before you restart the driver again,** unless a step says otherwise. Glancelot counts the losses of the last minute, also after a restart of the app.
- Restart the driver with **Ctrl+Windows+Shift+B**. The screen goes black for a moment, sometimes with a beep. Never press it more than four times in a row.
- Some PCs don't tell programs about the restart. If Glancelot simply keeps showing the photo, that is a pass; write "nothing happened in Glancelot".

## Set up

1. Drag `C:\GlancelotTest\photos\photo-01.jpg` onto Glancelot and click the picture.
2. Press **Ctrl+Shift+P**, type `200` and click **Zoom to 200%**. Drag the photo so that a corner of the number is near the middle.

## 1. One restart, zoomed in, with all windows

**List A** (you).

1. With two monitors, press **F8**. The photo also shows on the second monitor.
2. Click the main window. Press **Ctrl+Shift+P**, type `reference` and click **Pin this photo in a reference window**.
3. In the main window press the **Right** arrow key once, so that the windows differ. Zoom to 200% again as in "Set up", and drag the photo.
4. Press **Ctrl+Windows+Shift+B** once. Don't touch mouse or keyboard for ten seconds.
5. Write down whether the photos came back by themselves. Either answer is fine.
6. Move the mouse over each window, and drag the photo in the main window a little.

**You should see:** every window shows its own photo again, the main one at the same zoom and place. A short line "The graphics card stopped. The photo comes back in a moment." may show. No black or empty window stays. With one monitor, do this with the main and the reference window only.

7. Close the reference window, and press **F8** again to close the second screen.

There is no check 2: an automated test loses the graphics card with two photos side by side.

## 3. Sleep, and lock

**List A** (you).

1. With a zoomed photo shown, choose **Start > Power > Sleep**. Wait a minute and wake the PC.
2. Then press **Windows+L**, wait ten seconds and sign in. Do you have a monitor with a colour profile? Then leave this step out: you do it in [Colours of each monitor](monitor-colours.md), check 6.

**You should see:** each time the same photo, zoom and place, no message, and the arrow keys work.

## 4. The message, with large text and a screen reader

**List C** (good to have).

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

## 5. The driver switched off and on

**List C** (good to have).

Do this only if you can work on a screen with low resolution for a minute.

1. Right-click **Start**, choose **Device Manager**, open **Display adapters**.
2. Right-click your graphics card and choose **Disable device**, then **Yes**.
3. Look at Glancelot and move the photo.
4. Right-click the card again and choose **Enable device**.

**You should see:** the photo both times. While the driver is off it may move slowly; that is expected. A message is not expected. If a driver update is waiting anyway, install it with Glancelot open and expect the same.

## 6. Dock or external graphics card

**List C** (good to have).

1. With a photo shown, unplug the dock or the external card. Wait ten seconds, and plug it in again.

**You should see:** the same photo both times, in a window you can reach.

## 7. Remote desktop

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md), B13), in the same session as check 7 of [Colours of each monitor](monitor-colours.md).

Needs a second computer and Windows Pro on the one with Glancelot.

1. With a photo shown, connect from the other computer with **Remote Desktop**. Move the photo, then disconnect and sign in at the first computer again.

**You should see:** the photo both times, maybe slower while connected.

## 8. HDR switched on and off

**List C** (good to have).

1. With a photo shown, switch **HDR** on in **Settings > System > Display**, wait ten seconds, and switch it off.

**You should see:** the photo stays, at the same place. Colours are checked in [Colours of each monitor](monitor-colours.md), not here.

## Results

| Check | Date | Build | Pass | Fail | I don't have that | What you saw | Finding ID |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1. One restart, all windows | | | ☐ | ☐ | ☐ | | |
| 3. Sleep and lock | | | ☐ | ☐ | ☐ | | |
| 4. The message | | | ☐ | ☐ | ☐ | | |
| 5. Driver off and on | | | ☐ | ☐ | ☐ | | |
| 6. Dock or external card | | | ☐ | ☐ | ☐ | | |
| 7. Remote desktop | | | ☐ | ☐ | ☐ | | |
| 8. HDR | | | ☐ | ☐ | ☐ | | |
