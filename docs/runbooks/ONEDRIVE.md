# Photos that are only in OneDrive

**You need:** a Windows PC that is signed in to OneDrive, with Files On-Demand on, as it is by default. **Time:** 12 minutes, most of it waiting for OneDrive.

**No OneDrive?** Write `not runnable without OneDrive` for every step.

**What this checks:** browsing a folder downloads nothing, opening a photo downloads that one, and a failure says what helps. The automated tests do the same with a small sync program of their own, never with the real OneDrive.

**List A** (you): the whole runbook, because only you have your OneDrive.

Only copies of the test pictures are used. Work only in the folder `GlancelotTest` that you make in step 1. First do "Prepare once" in the [README](README.md).

| Step | Do this | You should see |
| --- | --- | --- |
| 1 | In Explorer, look into your OneDrive folder. If there is a folder `GlancelotTest` already, stop and tell the lead. If not, make it and copy `photo-01.jpg` to `photo-10.jpg` from `C:\GlancelotTest\photos` into it. Wait until each has a green mark. Right-click the folder and choose **Free up space**. | A cloud beside all ten pictures. |
| 2 | In Glancelot, open that folder from the folder tree, and show the grid (**G**). Scroll through it and look at the tiles. | All ten names. Each tile says "Online only", or shows a preview that Glancelot made before. None says "Preview unavailable". In Explorer, all ten still have the cloud. |
| 3 | Double-click `photo-03.jpg`. | "Downloading this photo", then the picture. In Explorer, only this one has lost its cloud. |
| 4 | Turn on airplane mode. With the arrow keys, step to a photo that still has the cloud and wait. | A message that names the cause and what helps. Write down its words, also if they don't fit the cause. |
| 5 | Turn airplane mode off, wait until OneDrive is connected, and press **F5**. | The picture. |
| 6 | Press **G**. If the folder panel isn't visible, press **Ctrl+B**; the path field at its top shows the open folder. Click `photo-03.jpg`, which you opened in step 3. Check that only this photo is selected, and that the path ends in `GlancelotTest`. Press **Delete**. Check that the question names `photo-03.jpg` and nothing else. If anything is different, press **Escape** and stop. Otherwise select **Move to Recycle Bin**. | It is in the Recycle Bin of this PC. |

**If you stop a download** with **Esc** or the button, Glancelot stops waiting at once and opens nothing. OneDrive may still finish that download by itself, because Windows doesn't promise to tell it. So a stopped photo that loses its cloud a little later isn't a failure.

When you're done, open your OneDrive folder in Explorer. Check that the folder `GlancelotTest` holds only the numbered test pictures, and delete that folder. Read its name before you confirm.

Automated tests cover the rest with a sync program of their own: looking ahead, passing photos quickly, and deleting or moving what is only online.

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
