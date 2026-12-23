# Trackpad and wheel

**You need:** a laptop with a trackpad for checks 1 to 5, and a mouse with a wheel for check 6. **Time:** 10 minutes.

**Something missing?** Write `not runnable without a trackpad` or `not runnable without a mouse wheel`.

**What this checks:** a trackpad sends many tiny movements where a wheel sends a few large ones. The tests imitate both; only a real trackpad shows how it feels.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md).

## Set up

1. Drag `C:\GlancelotTest\photos\photo-01.jpg` onto the Glancelot window.
2. Click the picture once.
3. Press **Ctrl+,**, select **Viewing**, and check that **Mouse wheel** is set to **Next / previous photo**. This is the default.
4. Close Settings with **Escape**.

A "swipe" below means: two fingers on the trackpad, moved together.

## 1. Pan with two fingers

1. Press **Ctrl+,**, select **Viewing** and set **Mouse wheel** to **Pan**.
2. Close Settings with **Escape**.
3. Run the command **Zoom to 200%** (press **Ctrl+Shift+P** and type `200`).
4. Swipe up and down over the photo.
5. Swipe left and right.

**You should see:** the photo moves along with the swipe: up and down for step 4, sideways for step 5. Whether it goes with your fingers or against them depends on your Windows setting. If a sideways swipe moves the photo up or down, that's a fail.

6. Set **Mouse wheel** back to **Next / previous photo**.

## 2. Next and previous photo

1. Press **F** to fit the photo.
2. Make one short, slow swipe down. Count how many photos go by.
3. Make one short swipe back.
4. Make one fast, long swipe. Count the photos that still go by after you lift your fingers.

**You should see:** a short swipe changes one photo or a few, and the other direction goes back. After a fast swipe the photos stop within about a second.

**Please note the counts, also for a pass.** They tell us whether the speed is right.

## 3. Zoom

1. Drag `photo-01.jpg` in again. After photo 20, Glancelot goes on to the next folder.
2. Click the picture once.
3. Put the pointer on the edge of the number in the photo.
4. Hold **Ctrl** and swipe up, then down.

**You should see:** a smooth zoom in and out. The spot under the pointer stays under the pointer.

5. Pinch with two fingers.

Note what happens. There is no own pinch gesture in this version. Windows often passes a pinch on as **Ctrl** and wheel, and then the photo zooms. Neither answer is a fail.

## 4. Sideways and drag

1. Run **Zoom to 200%** again.
2. Hold **Shift** and swipe up and down.
3. Press the trackpad down with one finger and drag.

**You should see:** step 2 moves the photo sideways, and the photo stays zoomed. Step 3 moves the photo with your finger.

## 5. The grid

1. Press **G**.
2. Make the window small enough that not all photos fit.
3. Swipe slowly, then fast.
4. While it's still moving, click a photo.

**You should see:** the grid follows your fingers without jumps. The click selects the photo you clicked and stops the movement.

## 6. A mouse wheel

1. Press **G** to go back to the photo.
2. Press **F**.
3. Turn the wheel by one notch, five times, with a pause between.
4. Hold **Ctrl** and turn the wheel.
5. Run **Zoom to 200%**, hold **Shift** and turn the wheel.

**You should see:** exactly one photo for each notch. **Ctrl** zooms at the pointer. **Shift** moves the photo sideways.

## Clean up

Check that **Mouse wheel** is back to **Next / previous photo**.

## Results

| Check | Date | Build | Result | What you saw (with the counts) | Finding ID |
| --- | --- | --- | --- | --- | --- |
| 1. Pan with two fingers | | | | | |
| 2. Next and previous photo | | | | | |
| 3. Zoom | | | | | |
| 4. Sideways and drag | | | | | |
| 5. The grid | | | | | |
| 6. A mouse wheel | | | | | |
