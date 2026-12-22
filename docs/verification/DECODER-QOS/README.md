# Does Windows slow the photo decoder on a hybrid processor?

Status: measuring. The rule below was written before the timed runs.

**Rule.** With the app window in front, compare the median time from the decode request to the decoded image, per file, for the decoder as it is and with execution-speed throttling off. If throttling costs more than 10 percent, the viewer turns it off for the decoder of the photo on screen. Thumbnail decoding stays as it is; its figures are only reported.

## Method

`probe.patch` is applied to a local build only and is not part of the product. It adds a driver that opens planned files one after another in the real app window, sets the decoder's state right after it starts, and logs times, the decoder's own CPU time and the cores it read the file on. `generate.py` makes the images, `plan.py` the shuffled order, `run.ps1` runs one session with its own settings folder, and `summary.py` makes the tables.

A small photo is opened before each measured one, because a 64 MP image is refused while another large one is on screen (memory limit). Each open uses a new hard link, so no result comes from the cache.
