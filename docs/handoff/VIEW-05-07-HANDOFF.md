# VIEW-05-07 handoff: clean photos at any size

| | |
| --- | --- |
| Branch | `claude/view-05-07`, not stacked. Draft PR 141 |
| Base | `d3abeefe07cc42a3851c252973946f5dd9123d32` (`main`) |
| Code tip | In progress. The experiment has not run yet, so the filter and its limits are open |

What the packet is for, not proven yet: photos shown smaller than they are do not shimmer or show moiré, and clear edges have no dark fringe. Enlarged photos are smooth (bicubic) or show exact pixels. **E** switches between the two, Settings > Viewing has the same switch, and the choice is saved.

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

