# Colours of each monitor

Nothing here has been tried on real hardware yet.

**You need:** a Windows PC and a monitor with a colour profile of its own. Most useful is a wide-gamut monitor beside a normal one. **Time:** 15 minutes, and 5 more for check 7.

**No such monitor?** Write `not runnable without a monitor with a colour profile`. With one monitor, leave out check 3.

**What this checks:** photos get the colours of the monitor they are on, once and not twice. How exact the colours are can only be told with a measuring device.

First do "Prepare once" in the [README](README.md).

## Set up

1. Choose a photo with skin, grass and strong red, and copy it into `C:\GlancelotTest\photos`. Use the copy.
2. In Windows, open **Settings > System > Display > Advanced display** and note, for each monitor, whether HDR or automatic colour management is on.
3. Turn both off for the first three checks, if they are on. Note what they were.
4. In Windows **Color Management**, choose each monitor under **Device** and note the profile marked as default. Change nothing else.

## 1. What Glancelot says

**List A** (you).

1. Open the photo.
2. Press **Ctrl+,** and open **Capabilities**. Read "Colours matched to the monitor".
3. Press **Ctrl+Shift+P**, type `displays`, choose **Displays and workspaces** and then each monitor in the list.

**You should see:** the name of that monitor's profile, or that it has none. The same sentence in both places.

## 2. The colours

**List A** (you).

1. Show the photo beside the same file in a program that is known to use monitor profiles, on the same monitor.
2. Compare the red, the skin and the darkest parts.

**You should see:** the same colours. If Glancelot's are stronger or paler, note which.

## 3. From one monitor to the other

**List A** (you).

1. Drag the window slowly over the border. Stop in the middle, then go on.
2. Do it again, back and forth, without letting go.

**You should see:** the colours change once, shortly after the window stops with most of it on the other monitor. Nothing flickers while it moves, and the photo doesn't load again.

## 4. Another profile while the photo is shown

**List A** (you).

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

**List A** (you).

**You need:** a second computer, and Windows Pro on this one. Otherwise write `not runnable without a remote desktop session`.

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
