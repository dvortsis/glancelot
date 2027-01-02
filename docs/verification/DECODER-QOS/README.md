# Does Windows slow the photo decoder on a hybrid processor?

**No, not on this PC on mains power. No product code is changed.** With the app window in front, turning throttling off made photos open at most 5 percent faster, below the 10 percent the rule asks for, and three of the four files were no faster.

**Rule, written before the timed runs.** With the app window in front, compare the median time from the decode request to the decoded image, per file, for the decoder as it is and with execution-speed throttling off. If throttling costs more than 10 percent, the viewer turns it off for the decoder of the photo on screen. Thumbnail decoding stays as it is; its figures are only reported.

## Figures with the window in front

December 22, 2026, Core i7-12700H, Windows 11 build 26200, mains power, High performance plan, under the gate lock. The window was in front for every run, and nobody had touched the PC for at least 5 minutes. Median (lowest to highest), valid runs in brackets after it. Raw rows are in the CSV files.

Request to decoded image, in ms:

| File | As it is | Throttling off | Cost of throttling | Performance cores only | Efficiency cores only |
| --- | --- | --- | --- | --- | --- |
| 24 MP JPEG | 288 (259-948) [13] | 294 (250-690) [13] | -2 % | 327 (272-351) [5] | 484 (442-785) [5] |
| 24 MP PNG | 506 (454-1281) [13] | 515 (455-706) [13] | -2 % | 532 (478-707) [5] | 742 (730-1112) [5] |
| 64 MP JPEG | 721 (624-856) [11] | 689 (619-1899) [12] | 5 % | 659 (633-1380) [4] | 1258 (1113-1637) [5] |
| 64 MP PNG | 1271 (1157-1586) [11] | 1305 (1161-2935) [11] | -3 % | 1746 (1159-2873) [4] | 2052 (1823-2355) [4] |

Decoder CPU time, in ms:

| File | As it is | Throttling off | Performance cores only | Efficiency cores only |
| --- | --- | --- | --- | --- |
| 24 MP JPEG | 281 (188-703) | 266 (188-609) | 297 (219-359) | 484 (375-594) |
| 24 MP PNG | 500 (359-1078) | 469 (406-734) | 531 (453-797) | 609 (594-1031) |
| 64 MP JPEG | 594 (547-812) | 609 (547-1516) | 562 (500-1281) | 938 (750-1359) |
| 64 MP PNG | 1219 (1047-1516) | 1156 (1047-2766) | 1648 (1094-2562) | 1828 (1578-2141) |

The decoder as it is did 97 to 100 percent of its file reads on performance cores. The efficiency-core column shows what slowing would cost: 47 to 74 percent.

**Two sessions are pooled.** In the first, of 5 runs, the app refused ten 64 MP photos with "Insufficient memory headroom for this image", which left 3 or 4 valid runs for as it is and throttling off. A second session of 8 runs for those two settings was added. In the first session alone, with throttling off the 24 MP PNG was 7 percent faster and the 64 MP JPEG 17 percent slower; the second session reversed both, so differences of that size are noise. In the second session alone, the 64 MP JPEG was 9.9 percent faster with throttling off, just under the 10 percent bar. The decoder did its file reads on performance cores there too, so the conclusion stands.

Thumbnail batches with two decoders, in ms:

| Batch | Runs | As it is | Throttling off |
| --- | --- | --- | --- |
| 24 of the 24 MP JPEG | 5 | 626 (581-1766) | 627 (543-1003) |
| 24 of the 24 MP PNG | 5 | 6195 (4607-8631) | 6245 (4917-7447) |
| 60 of the 24 MP PNG | 4 | 14030 (12248-16800) | 13567 (11694-15222) |

The long batch took 3 percent longer as it is. No change is recommended for thumbnails.

## Figures with the screen locked

The same PC and settings, earlier that morning.

### Opening a photo, 5 runs each

Request to decoded image, in ms:

| File | As it is | Throttling off | Performance cores only | Efficiency cores only |
| --- | --- | --- | --- | --- |
| 24 MP JPEG | 262 (249-289) | 269 (250-304) | 277 (262-467) | 424 (409-490) |
| 24 MP PNG | 521 (469-589) | 491 (447-559) | 495 (461-907) | 755 (669-765) |
| 64 MP JPEG | 625 (615-714) | 761 (616-1351) | 729 (636-833) | 1142 (992-1214) |
| 64 MP PNG | 1266 (1150-1680) | 1318 (1166-2166) | 1158 (1154-2040) | 1853 (1750-1989) |

Decoder CPU time, in ms:

| File | As it is | Throttling off | Performance cores only | Efficiency cores only |
| --- | --- | --- | --- | --- |
| 24 MP JPEG | 234 (203-234) | 250 (188-312) | 219 (203-406) | 344 (312-438) |
| 24 MP PNG | 469 (422-578) | 438 (375-562) | 484 (438-734) | 625 (484-781) |
| 64 MP JPEG | 609 (500-703) | 734 (578-1203) | 516 (500-797) | 906 (844-1109) |
| 64 MP PNG | 1188 (1062-1703) | 1188 (984-2000) | 1078 (1016-1922) | 1531 (1266-1641) |

The decoder as it is read every file entirely on performance cores. Throttling off gained 6 percent at most (24 MP PNG) and was slower for the other three files, which is run-to-run noise.

### Thumbnails, two decoders

Time for the whole batch, in ms:

| Batch | Runs | As it is | Throttling off |
| --- | --- | --- | --- |
| 12 of the 24 MP JPEG | 5 | 360 (280-374) | 305 (284-476) |
| 12 of the 24 MP PNG | 5 | 2920 (2357-3761) | 2482 (2221-3071) |
| 120 of the 24 MP PNG | 3 | 28128 (25873-29873) | 24757 (23484-25535) |

In the long batch, the decoders as they are did 92 percent of their reads on performance cores, against 100 percent with throttling off, and took 14 percent longer. The ranges of the two short batches overlap.

### Checks

- **A program without a window is slowed after about 5 s.** `spin.py`, started from a shell, did 77 percent of its work on performance cores in the first 5 s, then 0 to 4 percent, and its speed fell from 70 to about 50 million steps per 5 s.
- **The method detects throttling.** In the app without a window (`offscreen`), forcing efficiency mode on the decoder raised the 24 MP PNG from 462 to 708 ms and the 64 MP JPEG from 630 to 1038 ms. The decoder as it is matched throttling off there too.

## Fresh or reused

- **Photo:** a new process for each photo, finished within about 2 s in these runs, so it ends before the 5 s at which the test program was slowed. That this is the reason is an inference.
- **Thumbnails:** up to two processes, reused until 30 s without work, so they live long enough to be slowed.

## Not covered

- Battery and the Balanced plan, where Windows may slow programs more.
- Someone using the mouse or keyboard during the run: the driver stops then.
- The app started from Explorer; here it was started from a shell.
- Other hybrid processors.

## Repeat it

Apply `probe.patch`, build `glancelot` and `glancelot-decoder`, copy this folder outside the repository (it writes images and logs next to itself), and run:

```powershell
front.ps1 -Build <build directory> -QtBin <Qt>/bin -GateLock <main checkout>/scripts/gate-lock.ps1
```

It waits until the screen is unlocked and nobody has touched the PC for 210 s, takes the gate lock for each session, and closes the app if someone touches the mouse or keyboard.

## Method

`probe.patch` goes into a local build only. It adds a driver that opens planned files one after another in the app, sets the decoder's state right after it starts, and logs times, the decoder's own CPU time and the core of each file read. `generate.py` makes the images, `plan.py` the shuffled order, `run.ps1` runs one session with its own settings folder, and `summary.py` makes the tables.

- The timed span starts when the viewer starts the decoder and ends when it holds the pixels. It leaves out the wait of up to 100 ms before that and the drawing after it; `open_to_frame_ms` in the CSV files covers both.
- A 2 MP photo is opened before each measured one, because the memory limit can refuse a 64 MP image while another large one is on screen (from reading the code).
- Each open uses a new hard link, so no result comes from the cache.
- In `locked-thumbs`, two decoders wrote to one log and damaged some lines. Five of its 40 batches, all on efficiency cores, are missing, and its CPU times and core shares are incomplete. Later sessions use one log per process.
- One batch of 120 thumbnails with the window in front passed the driver's 40 s limit, so the long batch was cut to 60. That row is in `front-sustained.csv` and not in the table.
