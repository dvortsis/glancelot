# VIEW-05-07 handoff: clean photos at any size

| | |
| --- | --- |
| Branch | `claude/view-05-07`, not stacked. Draft PR 141 |
| Base | `d3abeefe07cc42a3851c252973946f5dd9123d32` (`main`) |
| Status | In progress. The filter below is the choice by the Linux numbers; the Windows numbers decide. Test results are still to come |

- Photos shown smaller than they are have no moiré, and clear edges have no dark fringe.
- Enlarged photos are smooth (bicubic) or show exact pixels. **E** switches, and so does Settings > Viewing. The choice is saved, and switching decodes nothing.
- **The mip chain is not the default at fit**, unlike the row says. The experiment showed a better way without one. See "The experiment".

## What the canvas did before

Found by reading, at the base.

- One linear tap for every physical pixel, and no smaller levels. Linear reads 2 x 2 texels, so above 2 texels to a pixel it skips some of them: that is the moiré.
- Colours were interpolated without their alpha, so clear black pixels darkened the edge beside them.
- "Nearest" also applied when a photo was shown smaller, where it made the moiré worse. It was never saved: Reset removed a setting that nothing wrote.
- How many texels meet one pixel:

| Photo | Texture at fit | Texels for one pixel |
| --- | --- | --- |
| JPEG, RAW preview | Decoded to the next of 512 to 8192 above the largest window, in physical pixels | 1.07 to 2; up to about 3.5 for a portrait photo and 6 in a small preview pane |
| PNG, TIFF, WebP, HEIF, and a whole photo from the cache | The whole photo | 45 MP in a 1620 pixel wide canvas: 5. In a smaller canvas 7 to 8 |

- Zoom counts physical pixels. So a display with a high scale has fewer texels for each pixel, not more: a 4K window takes the 4096 decode at 1.07 to 1.9.
- 256 MiB of textures holds a photo of 64 MP alone, or of 48 MP with a full chain.

## The experiment

Program and modes: commit `a78aa4aa`, Linux test machine, OpenGL in software (llvmpipe). A zone plate (rings that get finer outwards) is shown at 1/1.05 to 1/7 and compared with an exact CPU area filter. All numbers are per cent of the pattern's strength.

- **Alias:** what is left of detail too fine for the view. Lower is better.
- **Fine:** how much of the finest visible detail is kept. Higher is sharper.
- **Apart:** the difference from the exact filter.

Each cell holds alias, fine, apart.

| Way | 1/1.95 | 1/2.5 | 1/4.1 | 1/7 | Texture memory |
| --- | --- | --- | --- | --- | --- |
| Exact CPU area filter | 15.4, 70.7, 0 | 15.7, 73.6, 0 | 9.8, 74.8, 0 | 5.9, 75.0, 0 | |
| Linear, as on `main` but with alpha weighed in | 53.4, 87.0, 35.7 | 54.9, 90.1, 43.1 | 66.9, 97.0, 64.3 | 54.5, 98.4, 54.6 | 1 |
| Mips, trilinear | 13.6, 49.5, 27.2 | 14.0, 46.0, 22.8 | 7.9, 47.7, 17.3 | 4.6, 45.5, 9.9 | 1.34 |
| Mips, trilinear, bias -0.5 | 29.8, 67.8, 18.1 | 20.5, 66.6, 18.8 | 14.0, 64.6, 14.6 | 9.2, 65.3, 9.8 | 1.34 |
| Area on a level with 1 to 2 texels left | 15.4, 70.7, 0.3 | 16.7, 57.2, 21.5 | 7.9, 48.5, 17.2 | 5.6, 63.8, 7.6 | 1.34 |
| Area on a level with 2 to 4 left | 15.4, 70.7, 0.3 | 15.7, 73.6, 0.3 | 8.6, 68.2, 9.4 | 5.2, 72.7, 3.7 | 1.34 from 1/4 |
| **Area on the photo itself (chosen)** | 15.4, 70.7, 0.3 | 15.7, 73.6, 0.3 | 9.8, 74.8, 0.3 | 5.9, 75.0, 0.4 | **1** |

Times in software, median, 45 MP in a 1600 x 1000 view (1/5.5). They don't tell what a graphics card needs.

| Way | First frame | Same photo again | Textures |
| --- | --- | --- | --- |
| Linear | 34 ms | 19 ms | 171 MiB |
| Mips, trilinear | 90 ms | 21 ms | 228 MiB |
| Area, 1 to 2 left | 113 ms | 31 ms | 228 MiB |
| Area, 2 to 4 left | 114 ms | 44 ms | 228 MiB |
| **Area on the photo itself** | 102 ms | 67 ms | **171 MiB** |

Stepping between decoded 2048 x 1366 photos took 25 ms with the area filter and 19 ms with linear.

## How it works now

| Texels for one pixel | What is drawn |
| --- | --- |
| 1 (actual size) | The photo's own pixels |
| Below 1 (enlarged) | Bicubic (Catmull-Rom). With exact pixels: each pixel of the photo as a square, if the whole photo is loaded |
| Up to 7 | The mean of everything under the pixel, read from the photo itself. No extra memory |
| Above 7 | The first frame stops at 7 texels and asks for a second one at once. That reads the chain: half the photo's size and smaller, made on the graphics card |

- Texture admission counts the chain, four thirds in all. Without room for it the photo is drawn from its own texture, and there is no message.
- Alpha is weighed in before any filter. Filtering happens in encoded values, like the scaled decode in the worker, so the brightness doesn't change when the whole photo replaces the decoded one.

## Limits in the tests

In per cent, as above.

| | Limit | In the experiment | Linear |
| --- | --- | --- | --- |
| Alias above the exact filter | 2 | 0 | 35 to 57 from 1/1.95 on |
| Apart, up to 1/7 | 1.5 | 0.4 | 36 to 64 from 1/1.95 on |
| Apart, from a smaller decode or level | 10 | 7.3 for the 2048 decode at 1000 pixels | 16 |
| Shimmer when the view moves by a quarter pixel | 22 | 19 | 58 to 93 from 1/1.6 on |

## Decisions taken

- **No chain up to 7 texels.** It costs a third more memory and looks softer. A chain from 4 on would also make the photo slightly softer when it is moved for the first time. It saves time only when the same photo is drawn again. The runbook `docs/runbooks/photo-quality.md` measures that on a real graphics card. If one is too slow, `a78aa4aa` has the other way ready.
- **Area, not Mitchell or Lanczos.** On the CPU both leave less alias (about 2 against 16 at 1/2.5), and Mitchell is a little softer. They read many more texels. They are candidates for the other filters in 1.1.
- **Exact pixels only when enlarged.** `main` also used them for smaller views, where they make moiré. The pixels of a smaller decode are not the photo's, so they stay smooth until the whole photo is there.
- **Key E**, command `exact-pixels`. No other default uses it on `main` or on C2A's branch. A short message says what the key did, because nothing changes at actual size or smaller.
- **Saved as `nearest`**, the key that Reset viewing already removes. A restored settings copy carries it.
- **Presentation windows stay smooth.** The reference window follows the setting.
- **The Reset viewing question** still says "pixel sampling", because C2A changes the line beside it.

## Files

- In the grant: `src/render/*`, the command's block, the two test files, the include line, the catalog, this document, the runbook and its row in the README, the own queue row.
- For the setting and its control: `include/glancelot/viewer_controller.hpp`, `src/app/viewer_controller.cpp`, `src/app/settings_policy.cpp`, `ui/SettingsDialog.qml` and 4 lines in `ui/Main.qml`. The lead confirmed the header and `Main.qml`.

UI skills read: application-interface-design, component-geometry, layout-spacing and part of typography-ui.
