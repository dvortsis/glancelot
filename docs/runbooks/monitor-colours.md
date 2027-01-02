# Colours of each monitor

Nothing here has been tried on real hardware yet.

**You need:** a Windows PC and a monitor with a colour profile of its own. Most useful is a wide-gamut monitor beside a normal one. **Time:** 18 minutes for list A (checks 1, 2, 3, 5 and 6). An agent does checks 4 and 7 on the test machine.

**No such monitor?** Write `not runnable without a monitor with a colour profile`. With one monitor, leave out check 3.

**What this checks:** photos get the colours of the monitor they are on, once and not twice. How exact the colours are can only be told with a measuring device.

First do "Prepare once" in the [README](README.md).

## Set up

1. Among the copies of your photos in `C:\GlancelotTest\own`, choose one with skin, grass and strong red. If there is none, copy one more into that folder as in [Opening photos](decoding.md), check 1.
2. In Windows, open **Settings > System > Display > Advanced display** and note, for each monitor, whether HDR or automatic colour management is on.
3. Turn both off for checks 1 to 3, if they are on. Note what they were.
4. In Windows **Color Management**, choose each monitor under **Device** and note the profile marked as default. Change nothing else.

## 1. What Glancelot says

**List A** (you).

1. Open the photo.
2. Press **Ctrl+,** and open **Capabilities**. Read "Colours matched to the monitor".
3. Press **Ctrl+Shift+P**, type `displays`, choose **Displays and workspaces** and then each monitor in the list.

**You should see:** the name of that monitor's profile, or that it has none. The same sentence in both places.

## 2. The colours

**List A** (you).

1. Open the same file in a program that uses the profile of the monitor, and put it beside Glancelot on the same monitor. Adobe Photoshop or Lightroom Classic do, if you have one. Otherwise take Microsoft Edge, which is part of Windows: close it, open it again and drag the file into its window. With Edge, compare on your main monitor only, because it may be wrong on another one.
2. Compare the red, the skin and the darkest parts.

**You should see:** the same colours. If Glancelot's are stronger or paler, note which.

## 3. From one monitor to the other

**List A** (you).

1. Drag the window slowly over the border. Stop in the middle, then go on.
2. Do it again, back and forth, without letting go.

**You should see:** the colours change once, shortly after the window stops with most of it on the other monitor. Nothing flickers while it moves, and the photo doesn't load again.

## 4. Another profile while the photo is shown

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md), B13).

1. In **Color Management**, set another profile as default for the monitor. `sRGB IEC61966-2.1` is always there.
2. Go back to Glancelot and wait up to ten seconds.

**You should see:** the photo changes its colours by itself, and the sentence in Capabilities names the new profile.

3. Set the profile from your notes as default again.

## 5. HDR or automatic colour management

**List A** (you).

1. Turn on HDR, or automatic colour management, for a monitor that has it.
2. Go back to Glancelot and wait up to ten seconds. For up to five seconds the colours can be converted twice and look wrong, until Glancelot has noticed the change.
3. Compare the photo again with the other program.

**You should see:** after that, the same colours as in the other program. Capabilities says "Windows matches the colours to this monitor."

4. Put the setting back to what you noted.

## 6. Lock and unlock

**List A** (you).

1. With a photo on a monitor whose profile Glancelot names, press **Windows+L**. Wait ten seconds and sign in again.

**You should see:** the same colours at once. They don't change a few seconds later.

## 7. A remote desktop session

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md), B13), on the test machine. "This PC" below is that machine.

**You need:** a second computer, and a Windows that accepts remote sessions.

1. Leave a photo open on a monitor whose profile Glancelot names.
2. Connect to this PC from the other computer with **Remote Desktop Connection**. Wait ten seconds.

**You should see:** the photo in its plain colours. Capabilities says "The system doesn't tell Glancelot this monitor's colour profile, so photos are shown in sRGB."

3. End the session, sign in at this PC again and wait ten seconds.

**You should see:** the colours from before, and the name of the profile in Capabilities.

4. Close Glancelot. Connect from the other computer again, and start Glancelot in that session with the same photo.

**You should see:** the photo in its plain colours, and the same sentence as in step 2.

5. Leave Glancelot open. End the session, sign in at this PC and wait ten seconds.

**You should see:** the colours of this monitor, and the name of its profile in Capabilities.

## Results

| Check | Date | Build | Result | What you saw | Finding ID |
| --- | --- | --- | --- | --- | --- |
| 1. What Glancelot says | | | | | |
| 2. The colours | | | | | |
| 3. From one monitor to the other | | | | | |
| 4. Another profile while the photo is shown | | | | | |
| 5. HDR or automatic colour management | | | | | |
| 6. Lock and unlock | | | | | |
| 7. A remote desktop session | | | | | |
