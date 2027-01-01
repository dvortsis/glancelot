# Keyboards and input methods

**You need:** any Windows PC with any keyboard. You switch the layout in Windows, so the letters printed on your keys don't matter. **Time:** 20 minutes.

**What this checks:** the tests imitate key presses. Only a real press shows what Windows itself sends for AltGr, for another layout and for an input method.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md).

## Set up

1. In Windows, open **Settings**, **Time & language**, **Language & region**.
2. Add these keyboards: **German**, **Polish (Programmers)**, **French (Legacy, AZERTY)**, **Russian** and **United States-Dvorak**. Under **Japanese**, add **Microsoft IME**. Windows downloads what it lacks.
3. Write down which ones you added, so that you can remove them at the end.
4. Drag `C:\GlancelotTest\photos\photo-01.jpg` onto the Glancelot window and click the picture once.

**Win+Space** switches the layout. Keys below are named by the place they have on a US keyboard, so "the Q key" is the one to the right of Tab.

"Record a shortcut" means:

1. With **United States** on, press **Ctrl+Shift+P** and type `background`.
2. Switch to the layout of the step.
3. Click the field beside **Cycle canvas background**, press the keys and then **Enter**.
4. Press **Escape** and try the shortcut on the photo. The background should change.

## 1. AltGr

1. Switch to **German**. Press **Ctrl+Shift+P** and press **AltGr+Q**.
2. Press **Escape**. Record **AltGr+Q** as a shortcut and try it.
3. Record **left Ctrl+left Alt+Q** and try it. Then press **AltGr+Q** on the photo.
4. On the photo press **AltGr+C**, open another program and paste.
5. Switch to **Polish**. Press **Ctrl+Shift+P** and press **AltGr+C**.

**You should see:** step 1 types `@` and nothing else happens. Step 2 shows `@`, and it works. In step 3 the field shows `Ctrl+Alt+Q`, and AltGr+Q doesn't change the background. Step 4 copies the photo, because AltGr types nothing with C on a German keyboard. Step 5 types `ć`, and the photo isn't copied.

## 2. Other layouts

1. Switch to **French**. Record the key **1** without Shift, then the same key with **Shift**. Try each.
2. Switch to **Russian**. Record the **K** key, and try it. Switch to **United States** and press **K**.
3. Switch to **Dvorak**. Record the **K** key, which types `t` there, and try it.
4. Switch to **United States** and record **Shift+/**.

**You should see:** step 1 shows `&` and then `1`. In step 2 the field shows `K`, and it works on both layouts. Step 3 shows `T` and may ask first, because another command has it. Step 4 says that `?` opens the list of shortcuts, and saves nothing.

## 3. Actual size while the key is held

1. Switch to **Russian** and click the photo.
2. Hold the **Z** key for two seconds, then let go.
3. Switch to **United States**. Record **Shift+1** for **Show actual size while held**. On the photo hold both keys, let go of **Shift** first, then of **1**.

**You should see:** actual size while the key is down, and the earlier view at once when it goes up.

## 4. An input method

1. Switch to **Japanese** and turn on Hiragana.
2. Press **Ctrl+Shift+P** and type `nihon`. Press **Space**, then **Enter**.
3. Type `nihon` again and press **Escape** until the underlined text is gone.
4. Press **Escape** once more.

**You should see:** in step 2, Enter keeps the text, and no command runs. In step 3 the list stays open. Step 4 closes it.

## 5. What Windows keeps

1. Switch to **United States** and start recording a shortcut.
2. Press **Alt+Tab** and come back.
3. Start again and press **Print Screen**, then **Alt+F4**.
4. Start again and press **Win+D**. Press it again to come back.

**You should see:** nothing is saved. A message says that the system or Windows uses the combination. Windows may still act on it. If Glancelot closes, that's a fail.

## Clean up

1. Press **Ctrl+,**, select **Controls** and restore the default shortcuts.
2. Remove the keyboards that you added.

## Results

| Check | Date | Build | Result | What you saw | Finding ID |
| --- | --- | --- | --- | --- | --- |
| 1. AltGr | | | | | |
| 2. Other layouts | | | | | |
| 3. Actual size while the key is held | | | | | |
| 4. An input method | | | | | |
| 5. What Windows keeps | | | | | |
