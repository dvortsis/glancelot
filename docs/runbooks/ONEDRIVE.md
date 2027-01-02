# Photos that are only in OneDrive

**You need:** a Windows PC that is signed in to OneDrive, with Files On-Demand on, as it is by default. **Time:** 10 minutes.

**No OneDrive?** Write `not runnable without OneDrive` for every step.

**What this checks:** browsing a folder downloads nothing, opening a photo downloads that one, and a failure says what helps. The automated tests do the same with a small sync program of their own, never with the real OneDrive.

**List A** (you): the whole runbook, because only you have your OneDrive.

Only copies of the test pictures are used. First do "Prepare once" in the [README](README.md).

| Step | Do this | You should see |
| --- | --- | --- |
| 1 | In Explorer, make the folder `GlancelotTest` in your OneDrive folder and copy `photo-01.jpg` to `photo-10.jpg` from `C:\GlancelotTest\photos` into it. Wait until each has a green mark. Right-click the folder and choose **Free up space**. | A cloud beside all ten pictures. |
| 2 | In Glancelot, open that folder from the folder tree, and show the grid (**G**). Scroll through it and look at the tiles. | All ten names. Each tile says "Online only", or shows a preview that Glancelot made before. None says "Preview unavailable". In Explorer, all ten still have the cloud. |
| 3 | Double-click `photo-03.jpg`. | "Downloading this photo", then the picture. In Explorer, only this one has lost its cloud. |
| 4 | In Explorer, free up `photo-03.jpg` again. In Glancelot, step to `photo-02.jpg` with the **left arrow key**, wait until it's there, show the grid (**G**) and wait half a minute. | In Explorer, `photo-03.jpg` has its cloud and keeps it. |
| 5 | Double-click `photo-04.jpg` and wait for it. Then hold the **right arrow key** until `photo-08.jpg` or so, and let go. | The photo where you stopped appears. In Explorer, the ones that you passed still have the cloud. |
| 6 | Turn on airplane mode. Step to a photo that still has the cloud and wait. | A message that names the cause and what helps. Write down its words, also if they don't fit the cause. |
| 7 | Turn airplane mode off, wait until OneDrive is connected, and press **F5**. | The picture. |
| 8 | Select a photo that still has the cloud, press **Delete** and confirm. Then do the same with the folder `GlancelotTest` itself, in the folder tree. | Both stay. The messages say what is only online and what helps; for the folder, the message names one photo in it. |
| 9 | Delete `photo-04.jpg`, which you opened in step 5. | It is in the Recycle Bin of this PC. |
| 10 | In the grid, select a photo that still has the cloud and press **Ctrl+X**. Open `C:\GlancelotTest` and press **Ctrl+V**. | The photo is there and opens. It is gone from the OneDrive folder. |

**If you stop a download** with **Esc** or the button, Glancelot stops waiting at once and opens nothing. OneDrive may still finish that download by itself, because Windows doesn't promise to tell it. So a stopped photo that loses its cloud a little later isn't a failure.

When you're done, delete the folder `GlancelotTest` in your OneDrive folder with Explorer.

## Result

Build:

| Step | Pass, fail or not runnable | What you saw |
| --- | --- | --- |
| 1 | | |
| 2 | | |
| 3 | | |
| 4 | | |
| 5 | | |
| 6 | | |
| 7 | | |
| 8 | | |
| 9 | | |
| 10 | | |
