# Keyboards and input methods

**You need:** any Windows PC with any keyboard. You switch the layout in Windows, so the letters printed on your keys don't matter. **Time:** 20 minutes.

**What this checks:** the tests imitate key presses. Only a real press shows what Windows itself sends for AltGr, for another layout and for an input method.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md).

## Set up

1. In Windows, open **Settings**, **Time & language**, **Language & region**.
2. Add the languages **German**, **Polish**, **French (France)**, **Russian** and **Japanese**, if you don't have them. Each brings its usual keyboard, and Japanese brings **Microsoft IME**. Windows downloads what it lacks.
3. Open the options of your **English (United States)** language and add two keyboards there, if they're missing: **US** and **United States-Dvorak**.
4. Write down what you added, so that you can remove it at the end.
5. Drag `C:\GlancelotTest\photos\photo-01.jpg` onto the Glancelot window and click the picture once.

**Win+Space** switches the layout. Keys below are named by the place they have on a US keyboard, so "the Q key" is the one to the right of Tab.

"Record a shortcut" means:

1. With **US** on, press **Ctrl+Shift+P** and type `background`.
2. Switch to the layout of the step.
3. Click the field beside **Cycle canvas background**, press the keys and then **Enter**.
4. Press **Escape** and try the shortcut on the photo. The background should change.

## 1. AltGr

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Switch to **German**. Press **Ctrl+Shift+P** and press **AltGr+Q**.
2. Press **Escape**. Record **AltGr+Q** as a shortcut and try it.
3. Record **left Ctrl+left Alt+Q** and try it. Then press **AltGr+Q** on the photo.
4. On the photo press **AltGr+C**, open another program and paste.
5. Copy some text in the other program. Switch to **Polish**, press **AltGr+C** on the photo, and paste in the other program.
6. In Glancelot press **Ctrl+Shift+P** and then **AltGr+C**.

**You should see:** step 1 types `@` and nothing else happens. Step 2 shows `@`, and it works. In step 3 the field shows `Ctrl+Alt+Q`, and AltGr+Q doesn't change the background. Step 4 copies the photo, because AltGr types nothing with C on a German keyboard. Step 5 pastes your text, not the photo. Step 6 types `ć`.

## 2. Other layouts

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Switch to **French**. Record the key **1** without Shift and try it. Then record the same key with **Shift** and try that.
2. Switch to **Russian**. Record the **K** key, and try it. Switch to **US** and press **K**.
3. Switch to **Dvorak**. Record the **K** key, which types `t` there, and try it.
4. Switch to **US** and record **Shift+/**.

When Glancelot asks because another command has the key, choose **Take it over**.

**You should see:** step 1 shows `&`, which works. The second time Glancelot asks about `1`, which "Rate 1 star" has. After **Take it over** the field shows `1`, and Shift with the key works. In step 2 the field shows `K`, and it works on both layouts. Step 3 asks about `T`, which the filmstrip has, and then shows `T`. Step 4 says that `?` opens the list of shortcuts, and saves nothing.

## 3. Actual size while the key is held

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Switch to **Russian** and click the photo.
2. Hold the **Z** key for two seconds, then let go.
3. Switch to **US**. Record **1** for **Cycle canvas background**.
4. Record **Shift+1** for another command: type `held` instead of `background`, and use the field beside **Show actual size while held**.
5. Press **F** on the photo. Hold **Shift+1**, let go of **Shift** first, wait two seconds, and then let go of **1**.

**You should see:** actual size while the key is down, and the earlier view at once when it goes up. In step 5 the background must not change: that would be the command of **1**.

## 4. An input method

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Switch to **Japanese** and turn on Hiragana.
2. Press **Ctrl+Shift+P** and type `nihon`. Press **Space**, then **Enter**.
3. Type `nihon` again and press **Escape** until the underlined text is gone.
4. Press **Escape** once more.

**You should see:** in step 2, Enter keeps the text, and no command runs. In step 3 the list stays open. Step 4 closes it.

## 5. What Windows keeps

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Switch to **US** and start recording a shortcut.
2. Press **Alt+Tab** and come back.
3. Start again and press **Win+D**. Press it again to come back.

**You should see:** nothing is saved, and the field shows the earlier shortcut. A message says that the system or Windows uses the combination. Windows still acts on it.

Leave out **Alt+F4**: Windows closes the app before it sees the key, and that is right. **Print Screen** gives no message either, because the app only hears that the key goes up.

## 6. A key that stays down after Ctrl or Shift

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

Use a copy of a photo that has no stars. Switch to **US**.

First press **Ctrl+,**, select **Controls** and restore the default shortcuts: checks 2 and 3 gave **1** to another command.

1. Open it, press **Ctrl+1** (Actual size), let **Ctrl** go first, keep **1** down for two seconds, then let go.

**You should see:** actual size. The photo gets no star, and no `.xmp` file appears beside it.

2. Hold the **Right** arrow key in a folder with many photos. While it runs, press **Shift**.

**You should see:** the stepping stops at once. Let go of both keys: nothing else happens.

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
| 6. A key that stays down after Ctrl or Shift | | | | | |
