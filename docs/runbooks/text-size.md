# Text size

**You need:** any Windows PC. **Time:** 10 minutes.

**What this checks:** with large text, everything can still be read and reached, also in a small window.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md).

## Set up

1. Make the folder `C:\GlancelotTest\text-test`.
2. Copy `photo-01.jpg` and `photo-02.jpg` from `photos` into it.
3. Drag `photo-01.jpg` from `text-test` onto the Glancelot window.
4. Click the picture once.

In every check, look for text that is cut off, text on top of other text, and buttons you can't reach. A long name that ends in "…" is fine.

Text sizes 200% needs a build with it (packet E6-PART2). If the largest choice is 150%, do these checks with 150% and write that down.

## 1. The largest text in the smallest window

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Press **Ctrl+,** and select **Appearance**.
2. At **Text size**, select **200%**.

**You should see:** text and buttons grow at once.

3. Close Settings with **Escape**.
4. If the window is maximized, restore it first with the button at the top right.
5. Drag a corner of the window until it doesn't get smaller.
6. Press **G** for the grid, then **G** again.
7. Press **Ctrl+Shift+G** for grid and photo together. Without room for both, only one of them shows.
8. Press **G** twice to go back to the photo.
9. Press **Ctrl+B** twice. It shows and hides the folder panel.

**You should see:** in each view the main buttons are readable and reachable, and the window can be closed.

## 2. Settings and questions

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

Keep 200% and the smallest window.

1. Press **Ctrl+,** and go through **Appearance**, **Viewing**, **Browsing**, **Controls** and **About**. Scroll to the end of each.
2. Close Settings with **Escape**.
3. Press **G** and click `photo-02.jpg`.
4. Check that `photo-02.jpg` is selected, that no other file is, and that the grid holds only `photo-01.jpg` and `photo-02.jpg`. If not, stop here and note a fail.
5. Press **F2** (Rename). Look at the question for `photo-02.jpg`, and press **Escape**.
6. Check that only `photo-02.jpg` is still selected. If not, stop.
7. Press **Delete**. Look at the question for `photo-02.jpg`, and press **Escape**.
8. Press **F1**, look at the list of keys, and press **Escape**.

**You should see:** every page scrolls to its end. Each question shows all its buttons and its full text, if needed by scrolling. No file has changed.

## 3. A normal window, and a restart

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Press **G** to go back to the photo.
2. Maximize the window and look at each view again, as in check 1.
3. Close Glancelot and start it again.

**You should see:** a tidy layout at 200%, and still 200% after the restart.

4. Set **Text size** to **150%** and then **125%**, and look once more.

## 4. Together with Windows

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Write down **Scale** in Windows **Settings > System > Display**, then set it to 150%, or 175% if you use 150% already.
2. Drag `photo-01.jpg` from `text-test` onto the Glancelot window.
3. Click the picture once.
4. Repeat check 1.
5. Set **Scale** back.

**You should see:** the same as in check 1.

6. In Windows **Settings > Accessibility > Text size**, write down the size, move the slider to the right and select **Apply**.
7. Note whether Glancelot changes. It has its own setting, so no change is expected, and neither answer is a fail.
8. Set the slider back.

## Good to know

A problem here is useful: write which view and which button.

## Clean up

1. Set **Text size** in Glancelot to **100%**.
2. Delete the folder `C:\GlancelotTest\text-test`. Check the name first.

## Results

| Check | Date | Build | Windows scale | Result | What you saw (which view, which button) | Finding ID |
| --- | --- | --- | --- | --- | --- | --- |
| 1. The largest text in the smallest window | | | | | | |
| 2. Settings and questions | | | | | | |
| 3. A normal window, and a restart | | | | | | |
| 4. Together with Windows | | | | | | |
