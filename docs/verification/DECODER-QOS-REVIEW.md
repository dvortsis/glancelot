# Review of PR 45: decoder speed on hybrid processors

- **Reviewed:** `claude/decoder-qos` at `a30fdf0f3cd0a48708a96cc43ef424c23a751652`, base `abf09e9`
- **Date:** December 22, 2026. The reviewer wrote none of it
- **Verdict: APPROVED.** The conclusion, no product change, follows from the data

## Does the conclusion follow?

Yes. All medians, ranges and run counts in the tables were recomputed from the CSV files, and all match. The rule was committed at 05:51, before the first figures at 06:42.

| File | As it is, ms | Throttling off, ms | Cost, pooled | First session | Second session |
| --- | --- | --- | --- | --- | --- |
| 24 MP JPEG | 287.9 [13] | 293.7 [13] | -1.9 % | -6.4 % | -2.6 % |
| 24 MP PNG | 506.0 [13] | 515.0 [13] | -1.8 % | +7.3 % | -2.9 % |
| 64 MP JPEG | 721.0 [11] | 688.8 [12] | +4.7 % | -14.3 % | **+9.9 %** |
| 64 MP PNG | 1271.0 [11] | 1304.9 [11] | -2.6 % | +3.3 % | -2.8 % |

**The stronger evidence is where the decoder ran.** For the 64 MP JPEG, the unchanged decoder did 99.9 percent of its file reads on performance cores. A decoder that isn't on the slow cores isn't being slowed in the way the row describes, so the 9.9 percent is noise and not throttling.

**Invalid runs were left out by their error, not by their time.** Eleven runs with the window in front have no time: ten that the app refused for lack of memory, across all four settings, and one thumbnail batch that passed the driver's 40 s limit. Every other run is in the tables, slow ones included.

## Notes, not blocking

1. **State the 9.9 percent.** The second session had no refused photos and eight runs for each setting, and alone it puts the 64 MP JPEG just under the 10 percent bar. The README says only that the second session "reversed" the first. Add the figure, and the share of reads on performance cores as the reason it doesn't change the result.
2. "Nobody had touched the PC for at least 5 minutes" is not true for the short thumbnail batches. Their lowest value is 275 s. The script asks for 210 s.
3. Define a valid run in one sentence: the app returned an image, or a finished batch, without an error.
4. `front-photo.csv` holds both sessions, but `front.ps1` writes them to two files. Give the `summary.py` command that joins them.
5. The handoff says at what time someone was using the PC. It names nobody, but the time isn't needed.
6. **The PR conflicts with `main`, so no checks have run.** It needs `main` merged in and a green `ci-ok`. The `fresh-review` status covers only the head above.

## Other checks

- **Limits:** battery, the Balanced plan, other processors and starting from Explorer are listed plainly as not covered. Run counts are shown.
- **Private data:** no user name, computer name, personal path or address in the files or commit messages.
- **Queue:** only the `DECODER-QOS` row changes (`state` and `state_note`).
- **Scripts:** `run.ps1` stops only the app it started, by its handle, after 290 s. `ready.ps1` and `spin.py` have time limits, and the driver has 40 s for each step and quits when someone touches the PC. Nothing is stopped by name.
- **Product code:** none changed. `probe.patch` is only stored.

## Not verified

- The measurements were not repeated, and the patch was not applied or built.
- The `spin.py` figures and the statement that Windows slows such a program after about 5 s have no data file.
- The power source and plan are the author's statement.
